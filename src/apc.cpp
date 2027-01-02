#include "apc.h"
#include "config.h"
#include "net.h"
#include "radio.h"
#include "settings.h"
#include <math.h>
#include "idtable.h"

namespace apc {

// Sensitivity at 125 kHz: SF7 -123 dBm (SX1262 -124, SX1276 -123); about 3 dB
// less per step down (SF6 -120, SF5 -117; SX1262 data sheet, rounded down).
// Half the bandwidth gains about 3 dB.
static float sensitivity(uint8_t sf) {
  return (sf >= 7 ? -123.0f : sf == 6 ? -120.0f : -117.0f) - (g_settings.narrowBw ? 3.0f : 0.0f);
}
static const uint32_t KEEP_MS = 10UL * 60 * 1000;  // forget nodes not heard for 10 minutes
static const uint32_t STEP_DOWN_MS = 30000;
// A node of the net not heard for this long may have moved out of reach (a car
// driving away): its last path loss is stale, so send at full power until it is
// heard again or forgotten. Idle members send a keepalive every 10 frames and
// managers a beacon every frame, so 60 s is several lost packets in a row.
static const uint32_t QUIET_MS = 60000;
static const int8_t MIN_DBM = LORA_POWER_MIN;      // lowest the radio can do

struct Link {
  float lossDb;     // path loss estimate, smoothed
  uint32_t ms;      // last heard (0 = never)
  int8_t txDbm;     // power it last said it sends with
};
static IdTable<Link> s_link;  // by node address (idtable.h)
static volatile int8_t s_now = 0;  // 0 = not set yet
static uint32_t s_lastDownMs = 0;
static uint8_t s_far = ADDR_NONE;
static uint8_t s_quiet = ADDR_NONE;  // a node gone quiet: full power for it
static int s_need = 0;

void onHeard(uint8_t src, uint8_t powerByte, float rssi, float snr) {
  int8_t tx;
  if (src == ADDR_NONE || !dec(powerByte, tx)) return;
  // With negative SNR the packet RSSI is mostly noise: the signal is RSSI + SNR.
  float sig = snr < 0 ? rssi + snr : rssi;
  float loss = tx - sig;
  Link& l = s_link.at(src);
  uint32_t now = millis();
  // More loss counts at once (the node may be moving away); less is smoothed
  // over a few reports, so a fade-up doesn't drop the power on one packet.
  if (!l.ms || now - l.ms > KEEP_MS || loss > l.lossDb) l.lossDb = loss;
  else l.lossDb += (loss - l.lossDb) / 4;
  l.ms = now ? now : 1;
  l.txDbm = tx;
}

static int8_t target() {
  int8_t cap = g_settings.powerDbm;
  if (!g_settings.apc) return cap;
  uint32_t now = millis();
  float worst = -1000;
  s_far = ADDR_NONE;
  s_quiet = ADDR_NONE;
  uint8_t me = net::myAddr();
  for (int a = 0; a < 256; a++) {
    const Link& l = s_link.get((uint8_t)a);
    if (!l.ms || now - l.ms > KEEP_MS || a == me) continue;
    if (now - l.ms > QUIET_MS) s_quiet = (uint8_t)a;
    if (l.lossDb > worst) {
      worst = l.lossDb;
      s_far = (uint8_t)a;
    }
  }
  if (s_far == ADDR_NONE) return cap;  // nobody to measure against: full power
  if (s_quiet != ADDR_NONE) return cap;  // someone may have moved out of reach
  float need = worst + sensitivity(g_settings.sf) + g_settings.apcMarginDb;
  s_need = (int)ceilf(need);
  if (need >= cap) return cap;
  if (need <= MIN_DBM) return MIN_DBM;
  return (int8_t)ceilf(need);
}

void loop() {
  static uint32_t last = 0;
  uint32_t now = millis();
  if (s_now && now - last < 1000) return;
  last = now;
  int8_t t = target();
  int8_t cur = s_now ? s_now : g_settings.powerDbm;
  int8_t next = cur;
  if (t > cur || cur > g_settings.powerDbm) {
    next = t;  // up at once (or down to a lowered `set power`)
    if (t > cur) s_lastDownMs = now;  // then hold it 30 s before stepping down again
  } else if (t < cur && now - s_lastDownMs >= STEP_DOWN_MS) {
    next = cur - 2 < t ? t : cur - 2;
    s_lastDownMs = now;
  }
  // `set power` writes the radio directly: apply ours again after a change.
  static int8_t lastCap = 0;
  bool capChanged = lastCap != g_settings.powerDbm;
  lastCap = g_settings.powerDbm;
  if (next != s_now || capChanged) {
    if (radio::setPower(next)) s_now = next;
  }
}

int8_t nowDbm() { return s_now ? s_now : g_settings.powerDbm; }

bool peerDbm(uint8_t src, int8_t& dbm) {
  const Link& l = s_link.get(src);
  if (!l.ms || millis() - l.ms > KEEP_MS) return false;
  dbm = l.txDbm;
  return true;
}

void printStatus(Print& out) {
  if (!g_settings.apc) {
    out.printf("Power:     %d dBm (adaptive off)\r\n", g_settings.powerDbm);
    return;
  }
  out.printf("Power:     %d dBm now, max %d (adaptive, margin %u dB", nowDbm(), g_settings.powerDbm, g_settings.apcMarginDb);
  if (s_quiet != ADDR_NONE)
    out.printf("; full power: %s not heard for %lu s)\r\n", net::nodeLabel(s_quiet),
               (unsigned long)((millis() - s_link.get(s_quiet).ms) / 1000));
  else if (s_far != ADDR_NONE)
    out.printf("; farthest %s, path loss %.0f dB, needs %d dBm)\r\n", net::nodeLabel(s_far), s_link.get(s_far).lossDb, s_need);
  else
    out.print("; no power reports heard yet)\r\n");
  // Could this net go faster? Margin at the farthest node with `set power`.
  if (s_far != ADDR_NONE) {
    float loss = s_link.get(s_far).lossDb;
    out.print("Speed:     margin at full power to the farthest node:");
    for (uint8_t sf = 7; sf >= 5; sf--)
      out.printf(" SF%u %+.0f dB%s", sf, g_settings.powerDbm - loss - sensitivity(sf), sf == g_settings.sf ? " (now)" : "");
    out.print(" (aim for 15+ before set sf 6 or 5 on every node)\r\n");
  }
}

}  // namespace apc
