#include "links.h"
#include "bridge.h"
#include "config.h"
#include "net.h"
#include "rangelog.h"
#include "radio.h"
#include "settings.h"
#include <string.h>
#include "idtable.h"

namespace links {

static const uint32_t REPORT_MS = 60000;      // one report a minute (plus 0-10 s)
static const uint32_t KEEP_MS = 5u * 60000u;  // neighbours and rows older than this are dropped
#ifdef LINKS_MAX_ROWS
static const int MAX_ROWS = LINKS_MAX_ROWS;   // reporters kept (small-RAM boards, platformio.ini)
#else
static const int MAX_ROWS = 64;               // reporters kept
#endif
static const int MAX_ENTRIES = 48;            // neighbours kept per reporter
static const uint8_t PCT_UNKNOWN = 255;

// What this node hears from each address.
struct Nb {
  float rssi, snr;    // smoothed
  uint32_t rx;        // packets heard
  uint32_t ms;        // last heard
  uint32_t rxAtRep;   // rx when its last report came
  uint16_t txAtRep;   // its sent count in that report
  bool haveRep;
  uint8_t pct;
};
static IdTable<Nb> s_nb;  // by node address (idtable.h)

// Reports heard (and our own), by reporter.
struct Entry { uint8_t addr, rssi; int8_t snr4; uint8_t pct; };
struct Row {
  uint8_t addr;
  uint32_t ms;
  uint8_t n;
  Entry e[MAX_ENTRIES];
};
static Row s_rows[MAX_ROWS];
static int s_rowCount = 0;

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static uint8_t s_ready[PKT_PAYLOAD_MAX];
static size_t s_readyLen = 0;
static uint32_t s_nextMs = 0;
static uint8_t s_parts = 0, s_part = 0;
static Entry s_mine[MAX_ENTRIES];
static uint8_t s_mineN = 0;

void clear() {
  s_nb.clear();
  s_rowCount = 0;
}

void onHeard(uint8_t src, float rssi, float snr) {
  if (src == ADDR_NONE) return;
  Nb& n = s_nb.at(src);
  uint32_t now = millis();
  if (!n.ms || now - n.ms > KEEP_MS) {  // new, or back after a long gap (maybe another node now)
    n = Nb{};
    n.rssi = rssi;
    n.snr = snr;
    n.pct = PCT_UNKNOWN;
  } else {
    n.rssi += (rssi - n.rssi) / 8;
    n.snr += (snr - n.snr) / 8;
  }
  n.rx++;
  n.ms = now ? now : 1;
}

static Row* rowFor(uint8_t addr, bool create) {
  for (int i = 0; i < s_rowCount; i++)
    if (s_rows[i].addr == addr) return &s_rows[i];
  if (!create) return nullptr;
  if (s_rowCount < MAX_ROWS) {
    Row* r = &s_rows[s_rowCount++];
    memset(r, 0, sizeof(*r));
    r->addr = addr;
    return r;
  }
  Row* old = &s_rows[0];
  for (int i = 1; i < s_rowCount; i++)
    if ((int32_t)(s_rows[i].ms - old->ms) < 0) old = &s_rows[i];
  memset(old, 0, sizeof(*old));
  old->addr = addr;
  return old;
}

static const char* label(uint8_t addr, char* buf, size_t n) {
  const char* nm = net::nameFor(addr);
  if (addr == net::myAddr() && g_settings.name[0]) nm = g_settings.name;
  if (nm && nm[0]) strlcpy(buf, nm, n);
  else snprintf(buf, n, "id %u", addr);
  return buf;
}

// Bridge: one line per report part, calls instead of addresses.
static void toBridge(uint8_t reporter, int part, int parts, const Entry* e, int n) {
  if (!bridge::enabled()) return;
  char who[12], call[12];
  label(reporter, who, sizeof(who));
  char items[bridge::LINKS_MAX_ITEMS][28];
  int k = 0;
  for (int i = 0; i < n && k < bridge::LINKS_MAX_ITEMS; i++) {
    label(e[i].addr, call, sizeof(call));
    snprintf(items[k++], sizeof(items[0]), "%s:%d:%.1f:%d", call, -(int)e[i].rssi, e[i].snr4 / 4.0f,
             e[i].pct == PCT_UNKNOWN ? -1 : e[i].pct);
  }
  bridge::onLinks(who, part, parts, items, k);
}

void onReport(uint8_t src, const uint8_t* p, size_t plen) {
  if (src == ADDR_NONE || plen < HEADER_LEN) return;
  uint16_t tx = (uint16_t)(p[0] | p[1] << 8);
  uint8_t part = p[2] >> 4, parts = p[2] & 0x0F;
  // Share of its packets we heard, between its last report and this one.
  Nb& nb = s_nb.at(src);
  if (nb.ms) {
    if (nb.haveRep) {
      uint16_t dTx = (uint16_t)(tx - nb.txAtRep);
      uint32_t dRx = nb.rx - nb.rxAtRep;
      if (dTx > 0 && dTx < 20000) nb.pct = (uint8_t)(dRx >= dTx ? 100 : dRx * 100 / dTx);
    }
    nb.txAtRep = tx;
    nb.rxAtRep = nb.rx;
    nb.haveRep = true;
  }
  Row* r = rowFor(src, true);
  if (part == 0) r->n = 0;
  r->ms = millis() ? millis() : 1;
  int n = (int)((plen - HEADER_LEN) / 4);
  const Entry* first = r->e + r->n;
  int added = 0;
  for (int i = 0; i < n && r->n < MAX_ENTRIES; i++) {
    const uint8_t* q = p + HEADER_LEN + 4 * i;
    r->e[r->n++] = Entry{q[0], q[1], (int8_t)q[2], q[3]};
    if (q[0] == net::myAddr() && q[0] != ADDR_NONE) rangelog::onHeardBy(src, -(float)q[1], (int8_t)q[2] / 4.0f, q[3]);
    added++;
  }
  toBridge(src, part, parts, first, added);
}

// Main loop: when a report is due and the last part went out, build the next part.
static void build() {
  uint32_t now = millis();
  if (s_part >= s_parts) {  // start a new report: snapshot our neighbours
    if (s_nextMs && (int32_t)(now - s_nextMs) < 0) return;
    s_nextMs = now + REPORT_MS + (uint32_t)random(0, 10000);
    s_mineN = 0;
    uint8_t me = net::myAddr();
    for (int a = 0; a < 255 && s_mineN < MAX_ENTRIES; a++) {
      const Nb& n = s_nb.get((uint8_t)a);
      if (!n.ms || now - n.ms > KEEP_MS || a == me) continue;
      float r = -n.rssi;
      int snr4 = (int)(n.snr * 4 + (n.snr >= 0 ? 0.5f : -0.5f));
      s_mine[s_mineN++] = Entry{(uint8_t)a, (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : (int)(r + 0.5f)),
                                (int8_t)(snr4 > 127 ? 127 : snr4 < -128 ? -128 : snr4), n.pct};
    }
    s_parts = (uint8_t)((s_mineN + ENTRIES_PER_PART - 1) / ENTRIES_PER_PART);
    if (s_parts == 0) s_parts = 1;  // nobody heard: an empty report still gives our sent count
    if (s_parts > 15) s_parts = 15;
    s_part = 0;
    // Our own row, for `links` and the Pi.
    if (me != ADDR_NONE) {
      Row* r = rowFor(me, true);
      r->ms = now ? now : 1;
      r->n = s_mineN;
      memcpy(r->e, s_mine, sizeof(Entry) * s_mineN);
    }
  }
  uint8_t pl[PKT_PAYLOAD_MAX];
  int from = s_part * (int)ENTRIES_PER_PART;
  int cnt = s_mineN - from;
  if (cnt > (int)ENTRIES_PER_PART) cnt = ENTRIES_PER_PART;
  if (cnt < 0) cnt = 0;
  pl[0] = pl[1] = 0;  // sent count goes in at take time
  pl[2] = (uint8_t)(s_part << 4 | s_parts);
  for (int i = 0; i < cnt; i++) {
    const Entry& e = s_mine[from + i];
    uint8_t* q = pl + HEADER_LEN + 4 * i;
    q[0] = e.addr;
    q[1] = e.rssi;
    q[2] = (uint8_t)e.snr4;
    q[3] = e.pct;
  }
  if (net::myAddr() != ADDR_NONE) toBridge(net::myAddr(), s_part, s_parts, s_mine + from, cnt);
  portENTER_CRITICAL(&s_mux);
  memcpy(s_ready, pl, HEADER_LEN + 4 * cnt);
  s_readyLen = HEADER_LEN + 4 * cnt;
  portEXIT_CRITICAL(&s_mux);
  s_part++;
}

size_t takeReport(uint8_t* pl, size_t max) {
  if (!s_readyLen) return 0;
  size_t n = 0;
  portENTER_CRITICAL(&s_mux);
  if (s_readyLen && s_readyLen <= max) {
    n = s_readyLen;
    memcpy(pl, s_ready, n);
    s_readyLen = 0;
  }
  portEXIT_CRITICAL(&s_mux);
  if (n) {
    uint16_t tx = (uint16_t)(radio::counters().txOk + 1);  // this packet included
    pl[0] = (uint8_t)tx;
    pl[1] = (uint8_t)(tx >> 8);
  }
  return n;
}

void loop() {
  net::Role r = net::role();
  bool on = g_settings.netMode == NetMode::Managed ? (r == net::Role::Member || r == net::Role::Manager)
                                                   : r == net::Role::Static;
  if (!on || s_readyLen) return;
  build();
}

// `links`: rows are the transmitters, columns the receivers (each column is one
// reporter's report). `links <call>`: both directions for one node.
void print(Print& out, const char* call) {
  uint32_t now = millis();
  uint8_t rep[MAX_ROWS];
  int nr = 0;
  for (int i = 0; i < s_rowCount; i++)
    if (s_rows[i].ms && now - s_rows[i].ms <= KEEP_MS) rep[nr++] = s_rows[i].addr;
  if (!nr) {
    out.print("No link reports yet (each node sends one about once a minute once it is on the net).\r\n");
    return;
  }
  // Every address that appears, as reporter or heard.
  bool any[256] = {};
  for (int i = 0; i < nr; i++) {
    any[rep[i]] = true;
    Row* r = rowFor(rep[i], false);
    for (int k = 0; k < r->n; k++) any[r->e[k].addr] = true;
  }
  for (int i = 1; i < nr; i++)  // reporters by address
    for (int j = i; j > 0 && rep[j - 1] > rep[j]; j--) { uint8_t t = rep[j]; rep[j] = rep[j - 1]; rep[j - 1] = t; }
  char a[12], b[12], cell[20];
  auto find = [](Row* r, uint8_t addr) -> const Entry* {
    for (int k = 0; k < r->n; k++) if (r->e[k].addr == addr) return &r->e[k];
    return nullptr;
  };
  auto fmt = [&](const Entry* e) {
    if (!e) { strlcpy(cell, ".", sizeof(cell)); return; }
    if (e->pct == PCT_UNKNOWN) snprintf(cell, sizeof(cell), "-%u/%d/?", e->rssi, e->snr4 / 4);
    else snprintf(cell, sizeof(cell), "-%u/%d/%u", e->rssi, e->snr4 / 4, e->pct);
  };

  if (call && call[0]) {
    int who = -1;
    for (int x = 0; x < 256; x++)
      if (any[x] && !strcasecmp(label((uint8_t)x, a, sizeof(a)), call)) who = x;
    if (who < 0) { out.printf("No link reports mention %s.\r\n", call); return; }
    Row* mine = rowFor((uint8_t)who, false);
    out.printf("%s: RSSI dBm / SNR dB / %% of packets heard", label((uint8_t)who, a, sizeof(a)));
    if (mine) out.printf("; its last report %lu s ago", (unsigned long)((now - mine->ms) / 1000));
    out.printf("\r\n  %-11s  %-15s  %-15s\r\n", "other node", "hears it", "it hears them");
    for (int x = 0; x < 256; x++) {
      if (!any[x] || x == who) continue;
      Row* theirs = rowFor((uint8_t)x, false);
      const Entry* in = mine ? find(mine, (uint8_t)x) : nullptr;      // `who` hears x
      const Entry* outE = theirs ? find(theirs, (uint8_t)who) : nullptr;  // x hears `who`
      if (!in && !outE) continue;
      char c1[20], c2[20];
      fmt(outE); strlcpy(c1, cell, sizeof(c1));
      fmt(in); strlcpy(c2, cell, sizeof(c2));
      out.printf("  %-11s  %-15s  %-15s\r\n", label((uint8_t)x, b, sizeof(b)), c1, c2);
    }
    return;
  }

  out.print("Links: rows send, columns hear. Cell: RSSI dBm / SNR dB / % of packets heard (? = not yet)\r\n");
  out.printf("%-10s", "");
  for (int i = 0; i < nr; i++) out.printf(" %-12.12s", label(rep[i], a, sizeof(a)));
  out.print("\r\n");
  for (int x = 0; x < 256; x++) {
    if (!any[x]) continue;
    out.printf("%-10.10s", label((uint8_t)x, a, sizeof(a)));
    for (int i = 0; i < nr; i++) {
      if (rep[i] == x) { out.printf(" %-12s", "--"); continue; }
      fmt(find(rowFor(rep[i], false), (uint8_t)x));
      out.printf(" %-12s", cell);
    }
    out.print("\r\n");
  }
  out.printf("Reports from %d node%s, each about once a minute; `links <call>` for one node.\r\n", nr, nr == 1 ? "" : "s");
}

}  // namespace links
