#ifndef ARDUINO_ARCH_NRF52  // ESP32 only; the nRF52840 version is in update_nrf52.cpp
#include "update.h"
#include <Preferences.h>
#include <esp_ota_ops.h>
#include "freertos/FreeRTOS.h"
#include "freertos/message_buffer.h"
#include "bleterm.h"
#include "boardid.h"
#include "config.h"
#include "fwfile.h"
#include "radio.h"
#include "terminal.h"
#include "update_key.h"

// The Arduino core marks a new firmware good as soon as it starts, unless this says
// we decide: the trial below does (update.h).
extern "C" bool verifyRollbackLater() { return true; }

// Bluetooth protocol (update characteristic, ble.cpp), little-endian:
//   phone -> board  'B' u32 file length     start (or restart) a transfer
//                   'D' u32 offset, bytes   file data
//                   'A'                     cancel
//   board -> phone  'R' u32 offset, u8 flag next byte wanted; flag 1 = resend from there
//                   'I' text                file accepted (board, version), writing
//                   'K' text                done and verified, restarting
//                   'E' text                refused or failed, transfer stopped
// The phone keeps at most a window of bytes beyond the last 'R' in flight.

namespace update {

enum class St : uint8_t { Idle, Prefix, Image, Done };

static const size_t MB_SIZE = 12 * 1024;   // packets queued between the NimBLE task and the loop
static const uint32_t ACK_EVERY = 4096;
static const uint32_t IDLE_TIMEOUT_MS = 30000;

static MessageBufferHandle_t s_mb = nullptr;
static volatile bool s_disconnected = false;
static St s_st = St::Idle;
static uint32_t s_fileLen = 0, s_got = 0, s_acked = 0;
static uint8_t s_prefix[fwfile::PREFIX_LEN];
static fwfile::Header s_hdr;
static fwfile::Sha256* s_sha = nullptr;
static const esp_partition_t* s_part = nullptr;
static esp_ota_handle_t s_ota = 0;
static bool s_otaOpen = false;
static uint32_t s_nakOff = UINT32_MAX;
static uint32_t s_lastData = 0, s_lastNak = 0, s_startMs = 0, s_restartAt = 0;

static bool s_trial = false, s_radioOk = false;
static char s_last[120] = "";  // last update's outcome, kept in flash

static Preferences s_prefs;

static void saveLast(const char* text) {
  snprintf(s_last, sizeof(s_last), "%s", text);
  s_prefs.begin("fhupd", false);
  s_prefs.putString("last", s_last);
  s_prefs.end();
}

// --- Messages to the phone ---

static void notifyText(char kind, const char* text) {
  uint8_t buf[128];
  size_t n = strlen(text);
  if (n > sizeof(buf) - 1) n = sizeof(buf) - 1;
  buf[0] = (uint8_t)kind;
  memcpy(buf + 1, text, n);
  ble::updateNotify(buf, n + 1);
}

static void notifyOffset(uint32_t off, bool resend) {
  uint8_t b[6] = {'R', (uint8_t)off, (uint8_t)(off >> 8), (uint8_t)(off >> 16), (uint8_t)(off >> 24), (uint8_t)resend};
  ble::updateNotify(b, sizeof(b));
}

// --- Transfer ---

static void closeOta() {
  if (s_otaOpen) esp_ota_abort(s_ota);
  s_otaOpen = false;
}

static void fail(const char* why) {
  closeOta();
  bool was = s_st != St::Idle;
  s_st = St::Idle;
  radio::hold(false);
  if (!was) return;
  char t[120];
  snprintf(t, sizeof(t), "update failed: %s", why);
  notifyText('E', why);
  terminal::printAsync("%s", t);
  saveLast(t);
}

void abort(const char* why) { fail(why); }

static void startTransfer(uint32_t len) {
  closeOta();
  if (len <= fwfile::PREFIX_LEN) {
    s_st = St::Prefix;  // so fail() reports it
    fail("file too short");
    return;
  }
  bool restarted = s_st != St::Idle;
  s_st = St::Prefix;
  s_fileLen = len;
  s_got = s_acked = 0;
  s_nakOff = UINT32_MAX;
  s_lastData = s_startMs = millis();
  if (!restarted) terminal::printAsync("update: receiving %lu bytes over Bluetooth", (unsigned long)len);
  notifyOffset(0, false);
}

static bool prefixDone() {
  s_part = esp_ota_get_next_update_partition(nullptr);
  if (!s_part) {
    fail("no spare flash slot (partition table without OTA)");
    return false;
  }
  fwfile::Check c = fwfile::checkPrefix(s_prefix, FH_BOARD_ENV, s_part->size, UPDATE_PUBKEY, s_hdr);
  if (c != fwfile::Check::Ok) {
    char t[100];
    if (c == fwfile::Check::WrongBoard)
      snprintf(t, sizeof(t), "file is for %.24s, this board is %s", s_hdr.board, FH_BOARD_ENV);
    else
      snprintf(t, sizeof(t), "%s", fwfile::checkText(c));
    fail(t);
    return false;
  }
  if (fwfile::PREFIX_LEN + s_hdr.imageLen != s_fileLen) {
    fail("file length doesn't match its header (damaged file)");
    return false;
  }
  if (s_trial) {  // the ESP32 won't write the other slot until this firmware is confirmed
    char t[100];
    snprintf(t, sizeof(t), "this firmware is still on trial after the last update: try again in %lu s",
             (unsigned long)(TRIAL_S - millis() / 1000 + 1));
    fail(t);
    return false;
  }
  // Radio off the air first: erasing and writing flash stalls both cores.
  radio::hold(true);
  esp_err_t e = esp_ota_begin(s_part, OTA_WITH_SEQUENTIAL_WRITES, &s_ota);
  if (e != ESP_OK) {
    char t[64];
    snprintf(t, sizeof(t), "can't open the spare flash slot (%s)", esp_err_to_name(e));
    fail(t);
    return false;
  }
  s_otaOpen = true;
  if (!s_sha) s_sha = new fwfile::Sha256();
  s_sha->start();
  s_st = St::Image;
  char t[100];
  snprintf(t, sizeof(t), "%s firmware %s, %lu bytes: writing to %s", s_hdr.board, s_hdr.version,
           (unsigned long)s_hdr.imageLen, s_part->label);
  notifyText('I', t);
  terminal::printAsync("update: %s (radio off the air until done)", t);
  return true;
}

static void imageDone() {
  uint8_t sha[32];
  s_sha->finish(sha);
  if (memcmp(sha, s_hdr.imageSha, 32) != 0) {
    fail("image checksum wrong (damaged in transfer): try again");
    return;
  }
  s_otaOpen = false;
  esp_err_t e = esp_ota_end(s_ota);  // checks the ESP32 image: chip type, its own checksum
  if (e == ESP_OK) e = esp_ota_set_boot_partition(s_part);
  if (e != ESP_OK) {
    char t[80];
    snprintf(t, sizeof(t), "new image not accepted by the ESP32 (%s)", esp_err_to_name(e));
    fail(t);
    return;
  }
  s_st = St::Done;
  char t[120];
  snprintf(t, sizeof(t), "firmware %s written and checked in %lu s, restarting", s_hdr.version,
           (unsigned long)((millis() - s_startMs) / 1000));
  notifyOffset(s_got, false);
  notifyText('K', t);
  terminal::printAsync("update: %s", t);
  // Remembered for the new firmware's trial and for a rollback.
  s_prefs.begin("fhupd", false);
  s_prefs.putString("from", FW_VERSION);
  s_prefs.putString("to", s_hdr.version);
  s_prefs.putString("last", "");
  s_prefs.end();
  s_restartAt = millis() + 1500;  // let the notifications go out
}

static void consume(const uint8_t* p, size_t n) {
  while (n && (s_st == St::Prefix || s_st == St::Image)) {
    if (s_st == St::Prefix) {
      size_t k = fwfile::PREFIX_LEN - s_got;
      if (k > n) k = n;
      memcpy(s_prefix + s_got, p, k);
      s_got += k;
      p += k;
      n -= k;
      if (s_got == fwfile::PREFIX_LEN && !prefixDone()) return;
    } else {
      size_t k = s_fileLen - s_got;
      if (n > k) {
        fail("more data than the file length");
        return;
      }
      esp_err_t e = esp_ota_write(s_ota, p, n);
      if (e != ESP_OK) {
        char t[64];
        snprintf(t, sizeof(t), "flash write failed (%s)", esp_err_to_name(e));
        fail(t);
        return;
      }
      s_sha->update(p, n);
      s_got += n;
      n = 0;
      if (s_got == s_fileLen) imageDone();
    }
  }
}

static void handle(const uint8_t* p, size_t len) {
  if (!len) return;
  uint32_t v = len >= 5 ? (p[1] | (p[2] << 8) | (p[3] << 16) | ((uint32_t)p[4] << 24)) : 0;
  switch (p[0]) {
    case 'B':
      if (len >= 5 && s_st != St::Done) startTransfer(v);
      break;
    case 'A':
      fail("cancelled on the phone");
      break;
    case 'D':
      if (len < 5 || (s_st != St::Prefix && s_st != St::Image)) break;
      s_lastData = millis();
      if (v != s_got) {
        // A gap (packets lost or dropped): ask for the rest again, not too often.
        // Data from before s_got is a resend we already have: ignore it.
        // Each new gap is reported at once, the same one again after 300 ms at most.
        if (v > s_got && (s_got != s_nakOff || millis() - s_lastNak > 300)) {
          s_lastNak = millis();
          s_nakOff = s_got;
          notifyOffset(s_got, true);
        }
        break;
      }
      consume(p + 5, len - 5);
      if ((s_st == St::Prefix || s_st == St::Image) && s_got - s_acked >= ACK_EVERY) {
        s_acked = s_got;
        notifyOffset(s_got, false);
      }
      break;
  }
}

void onBlePacket(const uint8_t* p, size_t len) {
  if (!s_mb) s_mb = xMessageBufferCreate(MB_SIZE);
  if (s_mb && len) xMessageBufferSend(s_mb, p, len, 0);  // full: dropped, the gap check asks again
}

void onBleDisconnect() { s_disconnected = true; }

bool active() { return s_st == St::Prefix || s_st == St::Image || s_st == St::Done; }

// --- Boot and trial ---

void begin(bool radioOk) {
  s_radioOk = radioOk;
  char from[17] = "", to[17] = "";
  s_prefs.begin("fhupd", false);
  s_prefs.getString("last", s_last, sizeof(s_last));
  s_prefs.getString("from", from, sizeof(from));
  s_prefs.getString("to", to, sizeof(to));
  const esp_partition_t* run = esp_ota_get_running_partition();
  esp_ota_img_states_t st;
  bool pending = run && esp_ota_get_state_partition(run, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;
  if (pending) {
    s_trial = true;
    Serial.printf("update: firmware %s on trial: kept after %lu s with the radio working, else back to %s\r\n",
                  FW_VERSION, (unsigned long)TRIAL_S, from[0] ? from : "the old firmware");
  } else if (to[0] && !strcmp(from, FW_VERSION) && strcmp(to, FW_VERSION)) {
    // We wrote an update and restarted into it, but here we are again: its trial failed.
    snprintf(s_last, sizeof(s_last), "update to %s did not start properly: back on %s", to, FW_VERSION);
    Serial.printf("update: %s\r\n", s_last);
    s_prefs.putString("last", s_last);
    s_prefs.remove("from");
    s_prefs.remove("to");
  }
  s_prefs.end();
  if (s_trial && !radioOk) {
    Serial.print("update: radio not found with the new firmware (wrong board type?): back to the old one\r\n");
    Serial.flush();
    esp_ota_mark_app_invalid_rollback_and_reboot();
  }
}

static void endTrial() {
  s_trial = false;
  if (esp_ota_mark_app_valid_cancel_rollback() != ESP_OK) return;
  char from[17] = "";
  s_prefs.begin("fhupd", false);
  s_prefs.getString("from", from, sizeof(from));
  if (from[0])
    snprintf(s_last, sizeof(s_last), "updated from %s to %s over Bluetooth, kept after its %lu s trial", from,
             FW_VERSION, (unsigned long)TRIAL_S);
  else
    snprintf(s_last, sizeof(s_last), "firmware %s kept after its %lu s trial", FW_VERSION, (unsigned long)TRIAL_S);
  s_prefs.remove("from");
  s_prefs.remove("to");
  s_prefs.putString("last", s_last);
  s_prefs.end();
  terminal::printAsync("update: %s", s_last);
}

void loop() {
  if (s_trial && millis() >= TRIAL_S * 1000UL) endTrial();
  if (s_restartAt && (int32_t)(millis() - s_restartAt) >= 0) {
    Serial.flush();
    ESP.restart();
    s_restartAt = 0;  // not reached on the board (the host test's restart returns)
    s_st = St::Idle;
  }
  if (s_disconnected) {
    s_disconnected = false;
    if (s_st == St::Prefix || s_st == St::Image) fail("Bluetooth disconnected");
    if (s_mb) xMessageBufferReset(s_mb);
  }
  if (s_mb) {
    // Up to ~4 KB per pass: one flash sector erase at most, the rest of the loop keeps running.
    static uint8_t pkt[256];
    size_t done = 0;
    while (done < 4096) {
      size_t n = xMessageBufferReceive(s_mb, pkt, sizeof(pkt), 0);
      if (!n) break;
      handle(pkt, n);
      done += n;
    }
  }
  if ((s_st == St::Prefix || s_st == St::Image) && millis() - s_lastData > IDLE_TIMEOUT_MS)
    fail("no data from the phone for 30 s");
}

// --- Terminal ---

void printStatus(Print& out) {
  const esp_partition_t* run = esp_ota_get_running_partition();
  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
  out.printf("Firmware:  %s for %s, running from %s\r\n", FW_VERSION, FH_BOARD_ENV, run ? run->label : "?");
  if (next) out.printf("Spare slot: %s, %lu KB\r\n", next->label, (unsigned long)(next->size / 1024));
  else out.print("Spare slot: none (partition table without OTA): update over USB\r\n");
  if (fwfile::keyIsSet(UPDATE_PUBKEY)) {
    fwfile::Sha256 sha;
    uint8_t h[32];
    sha.start();
    sha.update(UPDATE_PUBKEY, sizeof(UPDATE_PUBKEY));
    sha.finish(h);
    out.printf("Update key: %02x%02x%02x%02x (takes files signed with it)\r\n", h[0], h[1], h[2], h[3]);
  } else {
    out.print("Update key: none built in: Bluetooth updates are refused (update over USB)\r\n");
  }
  if (!ble::running()) out.print("Bluetooth: off. Updates come over Bluetooth: set ble on, then reboot\r\n");
  if (s_trial) {
    uint32_t s = millis() / 1000;
    out.printf("On trial:  kept in %lu s if it keeps running (a reset before then goes back to the old firmware)\r\n",
               (unsigned long)(s < TRIAL_S ? TRIAL_S - s : 0));
  }
  if (s_st == St::Prefix || s_st == St::Image) {
    out.printf("Receiving: %lu of %lu bytes (%lu%%), %lu s\r\n", (unsigned long)s_got, (unsigned long)s_fileLen,
               (unsigned long)(s_fileLen ? (uint64_t)s_got * 100 / s_fileLen : 0),
               (unsigned long)((millis() - s_startMs) / 1000));
  } else if (s_st == St::Done) {
    out.print("Update written: restarting\r\n");
  }
  if (s_last[0]) out.printf("Last update: %s\r\n", s_last);
}

}  // namespace update
#endif  // !ARDUINO_ARCH_NRF52
