#include "rangelog.h"
#include "apc.h"
#include "gps.h"
#include "net.h"
#include "terminal.h"

namespace rangelog {

static volatile bool s_on = false;

void set(bool v) { s_on = v; }
bool on() { return s_on; }

void onPacket(uint8_t src, uint8_t type, float rssi, float snr, uint8_t channel) {
  if (!s_on) return;
  int8_t tx;
  char txs[6] = "";
  if (apc::peerDbm(src, tx)) snprintf(txs, sizeof(txs), "%d", tx);
  terminal::printAsync("$RX,%s,%u,%.0f,%.1f,%s,%u", net::nodeLabel(src), type, rssi, snr, txs, channel);
}

void onHeardBy(uint8_t src, float rssi, float snr, uint8_t pct) {
  if (!s_on) return;
  char ps[5] = "";
  if (pct <= 100) snprintf(ps, sizeof(ps), "%u", pct);
  terminal::printAsync("$BY,%s,%.0f,%.1f,%s", net::nodeLabel(src), rssi, snr, ps);
}

void onFrame(char role, int beacon, uint32_t missed, const char* manager) {
  if (!s_on) return;
  gps::Fix f = gps::fix();
  char pos[48] = ",,,";
  if (f.valid) snprintf(pos, sizeof(pos), "%.6f,%.6f,%.0f,%u", f.lat, f.lon, f.speedMps * 3.6f, f.sats);
  terminal::printAsync("$FR,%c,%s,%lu,%d,%s,%s", role, beacon > 0 ? "1" : beacon == 0 ? "0" : "-",
                       (unsigned long)missed, apc::nowDbm(), pos, manager ? manager : "");
}

}  // namespace rangelog
