// Host test for Bluetooth firmware updates: the update file check (fwfile.cpp, real
// mbedtls) and the board's transfer state machine (update.cpp) driven by a simulated
// phone that loses packets. Run: test/host/test_update.sh
#include "Arduino.h"
#include <deque>
#include <map>
#include <string>
#include <vector>
#include <random>
#include "esp_ota_ops.h"
#include "freertos/message_buffer.h"
#include "../../src/fwfile.h"
#include "../../src/update.h"

// ---- fakes ----
static uint32_t g_ms = 1000;
uint32_t millis() { return g_ms; }
void delay(uint32_t ms) { g_ms += ms; }
static bool g_restarted = false;
void EspClass::restart() { g_restarted = true; }
EspClass ESP;
HardwareSerial Serial;

namespace radio {
static bool g_hold = false;
void hold(bool on) { g_hold = on; }
}
namespace terminal {
void printAsync(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  printf("  [term] ");
  vprintf(fmt, ap);
  printf("\n");
  va_end(ap);
}
}
static std::deque<std::vector<uint8_t>> g_toPhone;
namespace ble {
bool running() { return true; }
bool updateNotify(const uint8_t* d, size_t n) {
  g_toPhone.emplace_back(d, d + n);
  return true;
}
}

// message buffer: byte-limited queue like FreeRTOS's (4 bytes overhead per message)
struct MB { size_t cap, used = 0; std::deque<std::vector<uint8_t>> q; };
MessageBufferHandle_t xMessageBufferCreate(size_t n) { return new MB{n}; }
size_t xMessageBufferSend(MessageBufferHandle_t h, const void* p, size_t n, TickType_t) {
  MB* m = (MB*)h;
  if (m->used + n + 4 > m->cap) return 0;
  m->used += n + 4;
  m->q.emplace_back((const uint8_t*)p, (const uint8_t*)p + n);
  return n;
}
size_t xMessageBufferReceive(MessageBufferHandle_t h, void* p, size_t max, TickType_t) {
  MB* m = (MB*)h;
  if (m->q.empty()) return 0;
  auto v = m->q.front();
  m->q.pop_front();
  m->used -= v.size() + 4;
  if (v.size() > max) return 0;
  memcpy(p, v.data(), v.size());
  return v.size();
}
BaseType_t xMessageBufferReset(MessageBufferHandle_t h) {
  ((MB*)h)->q.clear();
  ((MB*)h)->used = 0;
  return 1;
}

static esp_partition_t g_app0 = {0x10000, 0x330000, "app0"}, g_app1 = {0x340000, 0x330000, "app1"};
static std::vector<uint8_t> g_flash;
static bool g_otaOpen = false, g_bootSet = false;
static esp_ota_img_states_t g_state = ESP_OTA_IMG_VALID;
static bool g_markedValid = false, g_rolledBack = false;
const esp_partition_t* esp_ota_get_running_partition() { return &g_app0; }
const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t*) { return &g_app1; }
esp_err_t esp_ota_get_state_partition(const esp_partition_t*, esp_ota_img_states_t* s) { *s = g_state; return ESP_OK; }
esp_err_t esp_ota_begin(const esp_partition_t*, size_t, esp_ota_handle_t* h) { g_flash.clear(); g_otaOpen = true; *h = 7; return ESP_OK; }
esp_err_t esp_ota_write(esp_ota_handle_t, const void* p, size_t n) {
  if (!g_otaOpen) return -1;
  g_flash.insert(g_flash.end(), (const uint8_t*)p, (const uint8_t*)p + n);
  g_ms += 1;  // flash is slow
  return ESP_OK;
}
esp_err_t esp_ota_end(esp_ota_handle_t) { g_otaOpen = false; return g_flash.size() && g_flash[0] == 0xE9 ? ESP_OK : 0x1503; }
esp_err_t esp_ota_abort(esp_ota_handle_t) { g_otaOpen = false; return ESP_OK; }
esp_err_t esp_ota_set_boot_partition(const esp_partition_t*) { g_bootSet = true; return ESP_OK; }
esp_err_t esp_ota_mark_app_valid_cancel_rollback() { g_markedValid = true; return ESP_OK; }
esp_err_t esp_ota_mark_app_invalid_rollback_and_reboot() { g_rolledBack = true; return ESP_OK; }
const char* esp_err_to_name(esp_err_t) { return "ERR"; }

// ---- helpers ----
static int fails = 0;
#define CHECK(c)                                              \
  do {                                                        \
    if (!(c)) {                                               \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);     \
      fails++;                                                \
    }                                                         \
  } while (0)

static std::vector<uint8_t> readFile(const std::string& p) {
  FILE* f = fopen(p.c_str(), "rb");
  if (!f) { printf("can't read %s\n", p.c_str()); exit(2); }
  std::vector<uint8_t> v;
  int c;
  while ((c = fgetc(f)) != EOF) v.push_back((uint8_t)c);
  fclose(f);
  return v;
}
static std::vector<uint8_t> hexKey(const char* h) {
  std::vector<uint8_t> k;
  for (size_t i = 0; h[i] && h[i + 1]; i += 2) { unsigned b; sscanf(h + i, "%2x", &b); k.push_back((uint8_t)b); }
  return k;
}

// The board's key: update.cpp reads UPDATE_PUBKEY, defined by the test build (-include).
extern const uint8_t* testKey();

static void fileChecks(const std::vector<uint8_t>& good, const std::vector<uint8_t>& key, const std::vector<uint8_t>& other) {
  fwfile::Header h;
  CHECK(fwfile::checkPrefix(good.data(), "heltec_v3", 0x330000, key.data(), h) == fwfile::Check::Ok);
  CHECK(!strcmp(h.board, "heltec_v3") && !strcmp(h.version, "9.9.9"));
  CHECK(h.imageLen == good.size() - fwfile::PREFIX_LEN);
  // image hash, in uneven pieces as it arrives
  fwfile::Sha256 sha;
  sha.start();
  for (size_t o = fwfile::PREFIX_LEN; o < good.size();) {
    size_t n = std::min<size_t>(good.size() - o, 1 + (o * 7919) % 300);
    sha.update(good.data() + o, n);
    o += n;
  }
  uint8_t d[32];
  sha.finish(d);
  CHECK(!memcmp(d, h.imageSha, 32));

  CHECK(fwfile::checkPrefix(good.data(), "tbeam", 0x330000, key.data(), h) == fwfile::Check::WrongBoard);
  CHECK(!strcmp(h.board, "heltec_v3"));
  CHECK(fwfile::checkPrefix(good.data(), "heltec_v3", 1000, key.data(), h) == fwfile::Check::TooBig);
  CHECK(fwfile::checkPrefix(good.data(), "heltec_v3", 0x330000, other.data(), h) == fwfile::Check::BadSignature);
  uint8_t zero[65] = {0};
  CHECK(fwfile::checkPrefix(good.data(), "heltec_v3", 0x330000, zero, h) == fwfile::Check::NoKey);
  auto t = good;
  t[40] ^= 1;  // version byte
  CHECK(fwfile::checkPrefix(t.data(), "heltec_v3", 0x330000, key.data(), h) == fwfile::Check::BadSignature);
  t = good;
  t[150] ^= 0x80;  // signature byte
  CHECK(fwfile::checkPrefix(t.data(), "heltec_v3", 0x330000, key.data(), h) == fwfile::Check::BadSignature);
  t = good;
  t[0] = 'X';
  CHECK(fwfile::checkPrefix(t.data(), "heltec_v3", 0x330000, key.data(), h) == fwfile::Check::BadMagic);
}

// ---- simulated phone (the same algorithm as web/phone.html's sender) ----
struct Result { bool ok; std::string text; int sent; int resends; };

static Result runTransfer(const std::vector<uint8_t>& file, double loss, unsigned seed, bool cutLink = false) {
  std::mt19937 rng(seed);
  std::uniform_real_distribution<double> u(0, 1);
  g_toPhone.clear();
  g_flash.clear();
  g_bootSet = g_restarted = false;
  const uint32_t CHUNK = 176, WINDOW = 8192;
  uint32_t len = file.size(), sent = 0, acked = 0;
  int packets = 0, resends = 0;
  auto write = [&](const std::vector<uint8_t>& p) {
    packets++;
    if (u(rng) >= loss) update::onBlePacket(p.data(), p.size());
  };
  auto begin = [&]() {
    std::vector<uint8_t> b = {'B', (uint8_t)len, (uint8_t)(len >> 8), (uint8_t)(len >> 16), (uint8_t)(len >> 24)};
    update::onBlePacket(b.data(), b.size());  // control packets are written with response: never lost
  };
  begin();
  bool started = false;
  uint32_t lastProgress = g_ms;
  for (int iter = 0; iter < 2000000; iter++) {
    update::loop();
    while (!g_toPhone.empty()) {
      auto m = g_toPhone.front();
      g_toPhone.pop_front();
      if (m[0] == 'R') {
        uint32_t off = m[1] | (m[2] << 8) | (m[3] << 16) | ((uint32_t)m[4] << 24);
        started = true;
        if (off >= acked) { acked = off; lastProgress = g_ms; }
        if (m[5]) { sent = off; resends++; }
      } else if (m[0] == 'K') {
        for (int i = 0; i < 100; i++) { g_ms += 20; update::loop(); }
        return {true, std::string(m.begin() + 1, m.end()), packets, resends};
      } else if (m[0] == 'E') {
        return {false, std::string(m.begin() + 1, m.end()), packets, resends};
      }
    }
    if (cutLink && sent > len / 2) {
      update::onBleDisconnect();
      cutLink = false;
    }
    if (!started) { g_ms++; continue; }
    if (sent < len && sent - acked < WINDOW) {
      uint32_t n = std::min(CHUNK, len - sent);
      std::vector<uint8_t> p = {'D', (uint8_t)sent, (uint8_t)(sent >> 8), (uint8_t)(sent >> 16), (uint8_t)(sent >> 24)};
      p.insert(p.end(), file.begin() + sent, file.begin() + sent + n);
      write(p);
      sent += n;
      if (packets % 3 == 0) g_ms++;
    } else {
      g_ms++;
      // Nothing heard for 2 s: resend from the last acknowledged byte (the phone's timeout).
      if (g_ms - lastProgress > 2000) { sent = acked; lastProgress = g_ms; resends++; }
    }
  }
  return {false, "timed out", packets, resends};
}

int main(int argc, char** argv) {
  if (argc < 6) { printf("usage: test_update good.fhu other_board.fhu pubkey_hex other_key_hex bad_image.fhu\n"); return 2; }
  auto good = readFile(argv[1]), tbeam = readFile(argv[2]), badImg = readFile(argv[5]);
  auto key = hexKey(argv[3]), other = hexKey(argv[4]);
  CHECK(key.size() == 65 && other.size() == 65);
  CHECK(!memcmp(testKey(), key.data(), 65));

  printf("file checks\n");
  fileChecks(good, key, other);

  printf("clean transfer\n");
  update::begin(true);
  Result r = runTransfer(good, 0, 1);
  CHECK(r.ok);
  CHECK(g_bootSet && g_restarted);
  CHECK(g_flash.size() == good.size() - fwfile::PREFIX_LEN && !memcmp(g_flash.data(), good.data() + fwfile::PREFIX_LEN, g_flash.size()));
  printf("  %s (%d packets)\n", r.text.c_str(), r.sent);

  for (double loss : {0.01, 0.05, 0.2}) {
    printf("transfer with %.0f%% packets lost\n", loss * 100);
    r = runTransfer(good, loss, 42 + (unsigned)(loss * 100));
    CHECK(r.ok);
    CHECK(g_bootSet && g_flash.size() == good.size() - fwfile::PREFIX_LEN &&
          !memcmp(g_flash.data(), good.data() + fwfile::PREFIX_LEN, g_flash.size()));
    CHECK(!radio::g_hold || g_restarted);
    printf("  %s (%d packets, %d resends)\n", r.ok ? "ok" : r.text.c_str(), r.sent, r.resends);
  }

  printf("wrong board refused before any image byte is written\n");
  r = runTransfer(tbeam, 0, 3);
  CHECK(!r.ok && r.text.find("tbeam") != std::string::npos);
  CHECK(!g_bootSet && g_flash.empty() && !radio::g_hold);
  printf("  %s\n", r.text.c_str());

  printf("damaged image refused at the end\n");
  r = runTransfer(badImg, 0, 4);
  CHECK(!r.ok && r.text.find("checksum") != std::string::npos);
  CHECK(!g_bootSet && !radio::g_hold);
  printf("  %s\n", r.text.c_str());

  printf("Bluetooth lost halfway\n");
  r = runTransfer(good, 0, 5, true);
  CHECK(!r.ok && r.text.find("disconnected") != std::string::npos);
  CHECK(!g_bootSet && !radio::g_hold);
  printf("  %s\n", r.text.c_str());

  printf("after a failure, a new transfer works\n");
  r = runTransfer(good, 0.02, 6);
  CHECK(r.ok && g_bootSet);

  printf("trial: kept after %u s\n", (unsigned)update::TRIAL_S);
  g_state = ESP_OTA_IMG_PENDING_VERIFY;
  g_ms = 500;
  update::begin(true);
  update::loop();
  CHECK(!g_markedValid && !g_rolledBack);
  g_ms = update::TRIAL_S * 1000 + 10;
  update::loop();
  CHECK(g_markedValid && !g_rolledBack);

  printf("trial: radio not found rolls back at once\n");
  g_markedValid = false;
  update::begin(false);
  CHECK(g_rolledBack && !g_markedValid);

  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails ? 1 : 0;
}
