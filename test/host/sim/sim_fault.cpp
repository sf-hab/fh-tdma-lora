// Failure-injection simulation of a whole net: every node runs its own copy of
// the time and net code (timebase, timesrc, hopseq, net: node_fault.inc) on its
// own crystal, with its own GPS, and the radio schedule of radio.cpp (slot
// timing from each node's own network time, hop channel per slot, sync slots,
// scouting on the acquisition channel). Packets go over a shared channel model:
// a receiver hears a packet only if it was tuned to that channel for the whole
// packet, was not sending itself, is in range, and no other packet overlapped
// on that channel. So clock errors, wrong GPS time and late transmissions show
// up as lost packets, exactly as on the air.
//
// Faults it injects (see the scenario list in main):
//   packet loss 1-50 %, burst interference, random reboots, GPS failure,
//   wrong GPS time (whole seconds and milliseconds), crystal drift, net split
//   and merge, duplicate call signs, full transmit queues, late (slow) radio
//   starts, node movement between two areas.
//
// Build and run:  ./run_fault.sh [scenario ...]     (no names = all, `list` lists)
// Environment: SIM_SEED=n, SIM_LOG=1 (print every node event), SIM_HOURS=h for
// the long run (`soak`), SIM_CSV=file (one row per scenario).
// Digging into one scenario: SIM_EVENTS=1 (node events, collisions by packet
// type, every board's final state), SIM_WHYNOT=1 (who is off the net, every
// 30 s), SIM_WATCH=<name> (time beacons that board hears), SIM_DEBUGCOLL=n
// (first n in-net collisions), SIM_GPS=n (n GPS boards instead of 3),
// SIM_PPSERR=us (PPS offset in gps3ms).
// Limits: no capture effect (two packets on one channel at once are both
// lost), one range for every link, no voice, texts only as queue load, no
// adaptive hop set, no LBT, no CW/RTTY ID.
#include "Arduino.h"
#include "simfault.h"
#include "../../../include/config.h"
#include "../../../src/packet.h"
#include "../../../src/radio.h"
#include "../../../src/settings.h"
#include <vector>
#include <map>
#include <set>
#include <string>
#include <cmath>
#include <algorithm>
#include <functional>
#include <sys/wait.h>
#include <unistd.h>

// ---------------------------------------------------------------------------
// Globals the node code reads (millis, esp_timer_get_time, random, terminal)

int64_t g_localUs = 0;  // the running node's own clock (esp_timer_get_time)
static int g_cur = -1;  // node whose code runs now
static uint64_t g_rng = 88172645463325252ULL;
static uint64_t rnd64() {
  g_rng ^= g_rng << 13;
  g_rng ^= g_rng >> 7;
  g_rng ^= g_rng << 17;
  return g_rng;
}
static double urand() { return (rnd64() >> 11) * (1.0 / 9007199254740992.0); }
static int irand(int a, int b) { return a + (int)(rnd64() % (uint64_t)(b - a)); }  // [a, b)
uint32_t millis() { return (uint32_t)(g_localUs / 1000); }
long random(long a, long b) { return b > a ? a + (long)(rnd64() % (uint64_t)(b - a)) : a; }

extern FaultApi* g_fapis[];
extern const int g_fapiCount;

static const int MAXN = 24;
static const int64_t T0 = 1798000000LL * 1000000LL;  // true time = UTC (Dec 2026)
static const int64_t SLOT = SLOT_US;
static const int64_t TICK = 1000;                    // 1 ms simulation step
static const int ACQ_CH = CH_DEFAULT;
enum { OFF, STATIC, LISTEN, JOINING, MEMBER, MANAGER };

struct Node {
  FaultApi* api = nullptr;
  char name[9] = "";
  uint64_t mac = 0;
  bool alive = false;
  int64_t bootT = 0;
  double ppm = 0;  // crystal error: local clock runs (1 + ppm/1e6) times true time
  // GPS
  bool gps = false;        // has a GPS with PPS wired
  bool gpsOk = true;       // has a fix and PPS now
  int64_t gpsFixAt = 0;    // true time the first fix comes (after a reboot too)
  int gpsErrSec = 0;       // whole seconds the GPS's UTC is ahead (no leap-second count yet)
  int64_t gpsErrClearAt = 0;  // true time it gets the leap-second count (0 = never)
  int64_t ppsErrUs = 0;    // PPS edge offset (cable, ISR latency, wrong setting)
  int64_t nextPps = 0;
  // place
  double x = 0, y = 0;
  int side = 0;            // net split: nodes on different sides don't hear each other
  // radio
  bool slotted = false;
  int64_t curSlot = -1;
  int ch = ACQ_CH, prevCh = ACQ_CH;
  int64_t since = 0, prevSince = 0;  // tuned to ch since (true time); prevCh before that
  bool scoutWanted = false;
  uint32_t scoutMs = 0;
  bool scouting = false;
  int64_t scoutUntilLocal = 0;
  int64_t lastOwnTxSlot = -1000000;
  bool skippedLast = false;
  int64_t nextLoopLocal = 0;
  int queue = 0;          // texts waiting in the radio TX queue (8 entries, radio.cpp)
  double textRate = 0;    // texts offered per second (full-queue test)
  uint16_t seq = 0, beaconSeq = 0;
  int64_t txLatencyUs = 0;  // extra delay from the slot start to TX start (slow radio)
  int64_t txJitterUs = 0;   // plus random 0..txJitterUs
  int64_t lastPlanned = -1;
  // counters
  uint32_t txLate = 0, txSent = 0, queueFull = 0, textsQueued = 0, reboots = 0;
  bool wasOnNet = false;   // member or manager at the last sample (for drop counts)
};
static Node nodes[MAXN];
static int NN = 0;
static int64_t g_t = T0;  // true time now

static int64_t localAt(const Node& n, int64_t t) {
  return (int64_t)((double)(t - n.bootT) * (1.0 + n.ppm * 1e-6));
}
static int64_t trueAt(const Node& n, int64_t local) {
  return n.bootT + (int64_t)((double)local / (1.0 + n.ppm * 1e-6));
}
static void use(int i) {
  g_cur = i;
  g_localUs = localAt(nodes[i], g_t);
}

// ---------------------------------------------------------------------------
// Event log (terminal::printAsync from the node code)

static bool g_log = false;
static std::map<std::string, int> g_events;  // first words of each line, counted
static std::vector<std::string> g_eventLines;
namespace terminal {
void printAsync(const char* fmt, ...) {
  char line[200];
  va_list a;
  va_start(a, fmt);
  vsnprintf(line, sizeof(line), fmt, a);
  va_end(a);
  const char* who = g_cur >= 0 ? nodes[g_cur].name : "-";
  if (g_log) printf("%9.2fs %-8s %s\n", (g_t - T0) / 1e6, who, line);
  std::string key(line);
  const char* keys[] = {"Time step", "Rejoin", "Manager", "manager", "takes over", "Joined", "joined",
                        "name", "Scout", "scout", "leaving", "Leaving", "GPS", "free-running"};
  for (const char* k : keys)
    if (key.find(k) != std::string::npos) { g_events[k]++; }
  if (g_eventLines.size() < 20000) {
    char b[240];
    snprintf(b, sizeof(b), "%9.2fs %-8s %s", (g_t - T0) / 1e6, who, line);
    g_eventLines.push_back(b);
  }
}
void printMessage(const char*, uint8_t, const char*) {}
}  // namespace terminal

// Modules the node code calls that are not simulated.
uint8_t netTag() { return 0x5A; }
bool orthMode() { return false; }
const char* timeModeName(TimeMode) { return "auto"; }
namespace voice { bool activeRecently() { return false; } }
namespace pos { const char* distanceLabel(uint8_t) { return ""; } }
namespace apc { int8_t nowDbm() { return 14; } uint8_t enc(int8_t d) { return (uint8_t)(d + 10); } }
namespace rangelog { bool on() { return false; } void onFrame(char, int, uint32_t, const char*) {} }
namespace gps { void recountPps() {} }
namespace radio {
static ChanStat s_stats[127];
const ChanStat* channelStats() { return s_stats; }
void resetChannelStat(uint8_t) {}
void resetChannelStats() {}
float channelMHz(uint8_t c) { return 902.3f + 0.2f * c; }
bool rfIdWanted() { return false; }
void startScout(uint32_t ms) { nodes[g_cur].scoutWanted = true; nodes[g_cur].scoutMs = ms; }
bool scouting() { return nodes[g_cur].scoutWanted || nodes[g_cur].scouting; }
// SX127x/SX126x LoRa time on air, explicit header, CRC on.
uint32_t airtimeUs(size_t len) {
  const double sf = LORA_SF, bw = 125000.0, cr = LORA_CR - 4, pre = LORA_PREAMBLE;
  double tsym = std::pow(2.0, sf) / bw * 1e6;
  double de = 0;  // low data rate optimise off at SF7
  double n = 8 + std::max(std::ceil((8.0 * len - 4 * sf + 28 + 16) / (4 * (sf - 2 * de))) * (cr + 4), 0.0);
  return (uint32_t)((pre + 4.25) * tsym + n * tsym);
}
}  // namespace radio

// ---------------------------------------------------------------------------
// Channel model

struct Tx {
  int src;
  int64_t start, end;  // true time
  int ch;
  int64_t slot;        // sender's slot
  uint8_t buf[PKT_MAX_LEN];
  size_t len;
  bool delivered;
};
static std::vector<Tx> g_air;

struct Burst { int64_t from, to; int chLo, chHi; double x, y, r; };  // r = 0: everywhere
static std::vector<Burst> g_bursts;

static double g_range = 1000;  // metres: nodes closer than this hear each other
static double g_lossPct = 0;
static bool g_split = false;
// Links cut one way: {from, to} = `to` doesn't hear `from` (a board out of one
// other board's reach, everyone else still in range).
static std::set<std::pair<int, int>> g_deaf;
static bool linkUp(int a, int b) {
  const Node &A = nodes[a], &B = nodes[b];
  if (g_split && A.side != B.side) return false;
  if (!g_deaf.empty() && g_deaf.count({a, b})) return false;
  double dx = A.x - B.x, dy = A.y - B.y;
  return dx * dx + dy * dy <= g_range * g_range;
}
static bool burstHits(const Tx& p, int r) {
  for (const Burst& b : g_bursts) {
    if (b.to <= p.start || b.from >= p.end) continue;
    if (p.ch < b.chLo || p.ch > b.chHi) continue;
    if (b.r > 0) {
      double dx = nodes[r].x - b.x, dy = nodes[r].y - b.y;
      if (dx * dx + dy * dy > b.r * b.r) continue;
    }
    return true;
  }
  return false;
}
static bool tunedFor(const Node& n, int ch, int64_t s, int64_t e) {
  if (n.ch == ch && n.since <= s) return true;
  if (n.prevCh == ch && n.prevSince <= s && n.since >= e) return true;
  return false;
}

// Per-run statistics.
struct Stats {
  uint64_t sameNetSent = 0, sameNetHeard = 0, lostLoss = 0, lostBurst = 0, lostCollide = 0, lostTiming = 0,
           lostOther = 0;
  uint64_t textsSent = 0, textsHeard = 0;
  uint64_t samples = 0, oneNetSamples = 0;
  uint64_t afterSamples = 0, afterOne = 0;  // only once the net first came together
  int64_t maxSyncErr = 0;      // worst member-vs-manager network time difference seen
  int64_t maxUtcErr = 0;       // worst GPS-net member vs true UTC
  uint64_t hist[7] = {0};      // |sync error|: <20us <100us <500us <1.25ms <2.5ms <10ms >=10ms
  double firstOneNet = -1;     // seconds until all expected nodes were one net
  int splits = 0;              // times the net went from one to more than one
  int dupAddr = 0;             // samples with two nodes of one net on one address
  int drops = 0;               // a running board left the net (member or manager -> anything else)
  int maxNets = 0;
  uint32_t collTypes[16][16] = {{0}};  // in-net packets lost to a collision: [lost type][other type]
} S;
static const char* HIST_LABEL[7] = {"<20us", "<100us", "<0.5ms", "<1.25ms", "<2.5ms", "<10ms", ">=10ms"};

static void tune(Node& n, int ch, int64_t at) {
  if (ch == n.ch && n.since <= at) return;
  n.prevCh = n.ch;
  n.prevSince = n.since;
  n.ch = ch;
  n.since = at;
}

static void sendPacket(int i, int64_t start, int64_t slot, const uint8_t* buf, size_t len, int stampOff) {
  Node& n = nodes[i];
  Tx p;
  p.src = i;
  p.start = start;
  p.end = start + radio::airtimeUs(len);
  p.ch = n.ch;
  p.slot = slot;
  memcpy(p.buf, buf, len);
  p.len = len;
  p.delivered = false;
  if (stampOff >= 0) {  // radio.cpp: network time of the expected end of transmission
    int64_t endLocal = localAt(n, start) + radio::airtimeUs(len);
    putI64(p.buf + stampOff, n.api->toNet(endLocal));
  }
  g_air.push_back(p);
  n.txSent++;
}

static size_t buildPkt(int i, uint8_t type, uint16_t seq, uint8_t flags, const uint8_t* pl, size_t plen, uint8_t* out) {
  PktHeader h = {type, 0x5A, nodes[i].api->addr(), flags, seq};
  return pktEncode(h, pl, plen, out, PKT_MAX_LEN);
}

// radio.cpp runSlotted(): a new slot begins for node i at true time tb.
static void slotStart(int i, int64_t slot, int64_t tb) {
  Node& n = nodes[i];
  FaultApi* a = n.api;
  if (getenv("SIM_DEBUGSLOT") && slot == n.lastPlanned)
    printf("  DOUBLE %.3fs %s slot %lld scouting %d\n", (g_t - T0) / 1e6, n.name, (long long)slot, n.scouting);
  n.lastPlanned = slot;
  uint8_t hop = a->hopCh(slot);
  bool acqSlot = hop == ACQ_CH && a->pos(slot) != 0;
  bool syncSlot = slot % SYNC_PERIOD == 0 || acqSlot;
  tune(n, hop, tb + 150);  // retune takes ~150 us
  uint8_t buf[PKT_MAX_LEN];
  size_t len = 0;
  int stamp = -1;
  bool have = false, own = false;
  if (!a->txAllowed(slot)) {
  } else if (syncSlot) {
    if (a->beaconing()) {
      bool skip = !n.skippedLast && irand(0, 8) == 0;
      n.skippedLast = skip;
      if (!skip) {
        uint8_t pl[32];
        size_t pn = a->beacon(pl, false);
        len = buildPkt(i, PKT_BEACON, n.beaconSeq++, 0, pl, pn, buf);
        stamp = PKT_HEADER_LEN;
        have = true;
      }
    }
  } else {
    int u = a->plan(slot, buf, len);  // net::SlotUse: 0 none 1 own 2 beacon 3 scheduled 4 borrowed
    if (u == 1) {
      if (n.queue > 0) {
        uint8_t txt[PKT_TEXT_MAX];
        memset(txt, 'a' + (i % 26), sizeof(txt));
        len = buildPkt(i, PKT_TEXT, n.seq++, 0x01, txt, sizeof(txt), buf);
        n.queue--;
        have = true;
      } else if (a->handoverDue()) {
        uint8_t pl[32];
        size_t pn = a->beacon(pl, true);
        len = buildPkt(i, PKT_BEACON, n.beaconSeq++, 0, pl, pn, buf);
        stamp = PKT_HEADER_LEN;
        have = true;
      } else if (a->role() == MANAGER && (len = a->ownBeacon(slot, buf)) > 0) {
        have = true;
      } else if (slot - n.lastOwnTxSlot >= (int64_t)10 * a->n()) {  // keepalive every 10 frames
        uint8_t pl[9] = {0};
        memcpy(pl, n.name, strnlen(n.name, 8));
        len = buildPkt(i, PKT_ALIVE, 0, 0, pl, sizeof(pl), buf);
        have = true;
      }
      own = have;
    } else if (u == 4) {
      if (n.queue > 0) {
        uint8_t txt[PKT_TEXT_MAX];
        memset(txt, 'a', sizeof(txt));
        len = buildPkt(i, PKT_TEXT, n.seq++, 0x01, txt, sizeof(txt), buf);
        n.queue--;
        have = true;
      }
    } else if (u == 2 || u == 3) {
      have = len > 0;
    }
  }
  if (!have) return;
  // TX G/2 into the slot (network time), plus the radio's start delay.
  int64_t delay = n.txLatencyUs + (n.txJitterUs ? irand(0, (int)n.txJitterUs + 1) : 0);
  int64_t txAtNet = GUARD_US / 2 + delay;
  int64_t latest = SLOT - GUARD_US / 2 - radio::airtimeUs(len);
  if (txAtNet > latest) {
    n.txLate++;
    if (buf[0] == PKT_TEXT) n.queue++;  // retried next own slot
    return;
  }
  int64_t start = tb + (int64_t)((double)txAtNet / (1.0 + n.ppm * 1e-6));
  sendPacket(i, start, slot, buf, len, stamp);
  if (own) n.lastOwnTxSlot = slot;
}

static void radioStep(int i) {
  Node& n = nodes[i];
  int64_t local = g_localUs;
  if (n.scoutWanted && !n.scouting) {  // radio.cpp runScout()
    n.scoutWanted = false;
    n.scouting = true;
    n.slotted = false;
    n.curSlot = -1;
    n.scoutUntilLocal = local + (int64_t)n.scoutMs * 1000;
    n.lastOwnTxSlot = -1000000;  // keepalive in the first own slot back
    tune(n, ACQ_CH, g_t);
  }
  if (n.scouting) {
    if (local < n.scoutUntilLocal) return;
    n.scouting = false;
  }
  if (!n.api->synced()) {
    if (n.slotted) {
      n.slotted = false;
      n.curSlot = -1;
    }
    tune(n, ACQ_CH, g_t);
    return;
  }
  int64_t net = n.api->toNet(local);
  int64_t slot = net / SLOT;
  if (n.slotted && slot < n.curSlot && n.curSlot - slot <= 2) return;  // small step back: stay
  if (n.slotted && slot == n.curSlot) return;
  n.slotted = true;
  n.curSlot = slot;
  int64_t tb = g_t - (int64_t)((double)(net - slot * SLOT) / (1.0 + n.ppm * 1e-6));
  slotStart(i, slot, tb);
}

static void deliver() {
  for (Tx& p : g_air) {
    if (p.delivered || p.end > g_t) continue;
    p.delivered = true;
    Node& snd = nodes[p.src];
    PktHeader h;
    const uint8_t* pl;
    size_t plen;
    if (!pktDecode(p.buf, p.len, h, pl, plen)) continue;
    uint32_t sMgr = snd.api->mgrId();
    int sRole = snd.api->role();
    for (int r = 0; r < NN; r++) {
      if (r == p.src || !nodes[r].alive) continue;
      Node& rn = nodes[r];
      if (!linkUp(p.src, r)) continue;
      bool sameNet = sMgr && rn.api->mgrId() == sMgr && (sRole == MEMBER || sRole == MANAGER) &&
                     (rn.api->role() == MEMBER || rn.api->role() == MANAGER) && !rn.scouting;
      if (sameNet) S.sameNetSent++;
      // half duplex
      bool txing = false;
      for (const Tx& q : g_air)
        if (q.src == r && q.start < p.end && q.end > p.start) txing = true;
      if (txing) { if (sameNet) S.lostOther++; continue; }
      if (!tunedFor(rn, p.ch, p.start, p.end)) { if (sameNet) S.lostTiming++; continue; }
      const Tx* coll = nullptr;
      for (const Tx& q : g_air)
        if (&q != &p && q.ch == p.ch && q.src != r && q.start < p.end && q.end > p.start && linkUp(q.src, r))
          coll = &q;
      if (coll) {
        if (sameNet) {
          S.lostCollide++;
          S.collTypes[std::min<int>(h.type, 15)][std::min<int>(coll->buf[0] & 0x3F, 15)]++;
          static int dbg = getenv("SIM_DEBUGCOLL") ? atoi(getenv("SIM_DEBUGCOLL")) : 0;
          if (dbg > 0) {
            dbg--;
            printf("  coll %.3fs rx %s: %s(type %d role %d slot %lld) vs %s(type %d role %d slot %lld) ch %d\n", (g_t - T0) / 1e6,
                   rn.name, snd.name, h.type, snd.api->role(), (long long)p.slot, nodes[coll->src].name, coll->buf[0] & 0x3F,
                   nodes[coll->src].api->role(), (long long)coll->slot, p.ch);
          }
        }
        continue;
      }
      if (burstHits(p, r)) { if (sameNet) S.lostBurst++; continue; }
      if (g_lossPct > 0 && urand() * 100 < g_lossPct) { if (sameNet) S.lostLoss++; continue; }
      if (sameNet) S.sameNetHeard++;
      int64_t saveT = g_t;
      g_t = p.end + 40;  // RX-done interrupt ~40 us after the packet
      use(r);
      int64_t rxLocal = g_localUs;
      if (rn.scouting) {
        if (h.type == PKT_BEACON) rn.api->onScout(h.src, pl, plen, rxLocal);
      } else if (h.type == PKT_BEACON) {
        rn.api->onBeacon(h.src, pl, plen, rxLocal);
        static const char* watch = getenv("SIM_WATCH");
        if (watch && !strcmp(watch, rn.name))
          printf("  %s heard beacon from %s slot %lld (its slot %lld) -> beaconing %d\n", rn.name, snd.name,
                 (long long)p.slot, (long long)rn.curSlot, rn.api->beaconing());
      } else {
        int64_t slot = rn.slotted ? rn.curSlot : -1;
        rn.api->rx(h.type, h.src, pl, plen, slot, -70);
        if (h.type == PKT_TEXT) {
          S.textsHeard++;
        }
      }
      g_t = saveT;
    }
    if (h.type == PKT_TEXT) S.textsSent++;
  }
  // forget packets that can no longer overlap anything new
  g_air.erase(std::remove_if(g_air.begin(), g_air.end(),
                             [](const Tx& p) { return p.delivered && p.end < g_t - 2 * SLOT; }),
              g_air.end());
}

// ---------------------------------------------------------------------------
// Node control

static void powerOn(int i, int64_t fixDelayUs = 30000000) {
  Node& n = nodes[i];
  n.alive = true;
  n.bootT = g_t;
  n.slotted = false;
  n.curSlot = -1;
  n.scouting = n.scoutWanted = false;
  n.ch = n.prevCh = ACQ_CH;
  n.since = n.prevSince = g_t;
  n.lastOwnTxSlot = -1000000;
  n.nextLoopLocal = 0;
  n.queue = 0;
  n.gpsFixAt = g_t + fixDelayUs;
  n.nextPps = (g_t / 1000000 + 1) * 1000000;
  use(i);
  n.api->init(n.mac, n.name, 8, 20);
}
static void powerOff(int i) { nodes[i].alive = false; }
static void reboot(int i, int64_t downUs) {
  powerOff(i);
  nodes[i].reboots++;
  // come back after downUs: scheduled by the caller through g_actions
  (void)downUs;
}

struct Action { int64_t at; std::function<void()> fn; };
static std::vector<Action> g_actions;
static void at(double sec, std::function<void()> fn) { g_actions.push_back({T0 + (int64_t)(sec * 1e6), fn}); }

static void sample();
static double g_sampleEvery = 1.0;
static int64_t g_nextSample = 0;
static std::vector<int> g_expect;  // nodes that should form one net (default: all alive)
static double g_measureFrom = 0;   // seconds: stats before this are not counted (start-up)
static double g_settle = 0;        // seconds after power-up before a board must be on the net

static void runUntil(double sec) {
  int64_t end = T0 + (int64_t)(sec * 1e6);
  while (g_t < end) {
    g_t += TICK;
    for (size_t k = 0; k < g_actions.size();) {
      if (g_actions[k].at <= g_t) {
        auto fn = g_actions[k].fn;
        g_actions.erase(g_actions.begin() + k);
        fn();
      } else {
        k++;
      }
    }
    for (int i = 0; i < NN; i++) {
      Node& n = nodes[i];
      if (!n.alive) continue;
      use(i);
      // GPS: one PPS edge per true UTC second, paired with NMEA time (gps.cpp)
      // (handled a little after the edge, as gps.cpp pairs it with the NMEA time)
      while (n.nextPps + std::max<int64_t>(n.ppsErrUs, 0) + 2000 <= g_t) {
        int64_t edge = n.nextPps;
        n.nextPps += 1000000;
        if (n.gpsErrClearAt && g_t >= n.gpsErrClearAt) n.gpsErrSec = 0;
        if (n.gps && n.gpsOk && g_t >= n.gpsFixAt) {
          int64_t saveLocal = g_localUs;
          n.api->pps(edge + (int64_t)n.gpsErrSec * 1000000, localAt(n, edge + n.ppsErrUs));
          g_localUs = saveLocal;
        }
      }
      if (n.textRate > 0 && urand() < n.textRate * TICK / 1e6) {
        if (n.queue < 8) { n.queue++; n.textsQueued++; } else n.queueFull++;
      }
      if (g_localUs >= n.nextLoopLocal) {
        n.api->loop();
        n.nextLoopLocal = g_localUs + 10000;
      }
      radioStep(i);
    }
    deliver();
    if (g_t >= g_nextSample) {
      sample();
      g_nextSample = g_t + (int64_t)(g_sampleEvery * 1e6);
    }
  }
}

// Every second: how many nets, sync error inside each net, duplicates.
static bool g_wasOneNet = false;
static void sample() {
  double now = (g_t - T0) / 1e6;
  std::vector<int> want = g_expect;
  if (want.empty())
    for (int i = 0; i < NN; i++)
      if (nodes[i].alive && g_t - nodes[i].bootT >= (int64_t)(g_settle * 1e6)) want.push_back(i);
  std::map<uint32_t, std::vector<int>> nets;
  int loose = 0;
  for (int i : want) {
    if (!nodes[i].alive) continue;
    int role = nodes[i].api->role();
    if (role == MEMBER || role == MANAGER) nets[nodes[i].api->mgrId()].push_back(i);
    else loose++;
  }
  int alive = 0;
  for (int i : want) alive += nodes[i].alive;
  bool one = loose == 0 && nets.size() == 1 && alive > 0;
  if (one && S.firstOneNet < 0) S.firstOneNet = now;
  for (int i = 0; i < NN; i++) {
    int role = nodes[i].api->role();
    bool on = nodes[i].alive && (role == MEMBER || role == MANAGER);
    if (nodes[i].wasOnNet && !on && nodes[i].alive && now >= g_measureFrom) {
      S.drops++;
      if (getenv("SIM_EVENTS")) printf("  %s left the net at %.0fs (role %d)\n", nodes[i].name, now, role);
    }
    nodes[i].wasOnNet = on;
  }
  if (now < g_measureFrom) { g_wasOneNet = one; return; }
  S.samples++;
  if (one) S.oneNetSamples++;
  if (S.firstOneNet >= 0) { S.afterSamples++; if (one) S.afterOne++; }
  if (g_wasOneNet && !one && nets.size() > 1) {
    S.splits++;
    if (getenv("SIM_EVENTS")) {
      printf("  split at %.0fs:", now);
      for (auto& kv : nets) printf(" [%08X: %zu boards]", kv.first, kv.second.size());
      printf("\n");
    }
  }
  if (getenv("SIM_WHYNOT") && !one && now >= g_measureFrom && ((int64_t)now) % 30 == 0) {
    printf("  not one net at %.0fs: %d nets, %d boards not on any net:", now, (int)nets.size(), loose);
    for (int i : want)
      if (nodes[i].alive && nodes[i].api->role() != MEMBER && nodes[i].api->role() != MANAGER)
        printf(" %s(role %d, up %.0fs)", nodes[i].name, nodes[i].api->role(), (g_t - nodes[i].bootT) / 1e6);
    printf("\n");
  }
  g_wasOneNet = one;
  S.maxNets = std::max(S.maxNets, (int)nets.size());
  // sync error vs the manager, for every net
  for (auto& kv : nets) {
    int mgr = -1;
    for (int i = 0; i < NN; i++)
      if (nodes[i].alive && nodes[i].api->role() == MANAGER && nodes[i].api->id() == kv.first) mgr = i;
    if (mgr < 0) continue;
    int64_t mnet = nodes[mgr].api->toNet(localAt(nodes[mgr], g_t));
    std::set<uint8_t> addrs;
    for (int i : kv.second) {
      uint8_t a = nodes[i].api->addr();
      if (a != 0xFF && !addrs.insert(a).second) S.dupAddr++;
      if (i == mgr || nodes[i].scouting) continue;
      if (!nodes[i].api->synced()) continue;
      int64_t e = nodes[i].api->toNet(localAt(nodes[i], g_t)) - mnet;
      int64_t ae = e < 0 ? -e : e;
      S.maxSyncErr = std::max(S.maxSyncErr, ae);
      const int64_t lim[6] = {20, 100, 500, 1250, 2500, 10000};
      int b = 6;
      for (int k = 0; k < 6; k++) if (ae < lim[k]) { b = k; break; }
      S.hist[b]++;
    }
    // GPS nets: how far from true UTC
    if (nodes[mgr].api->tbSrc() == 1 /* Pps */) {
      for (int i : kv.second) {
        if (!nodes[i].api->synced()) continue;
        int64_t e = nodes[i].api->toNet(localAt(nodes[i], g_t)) - g_t;
        S.maxUtcErr = std::max(S.maxUtcErr, e < 0 ? -e : e);
      }
    }
  }
}

// ---------------------------------------------------------------------------
// Scenarios

static const char* NAMES[MAXN] = {"W6MRR-2", "W6MRR-3", "W6MRR-8", "W6MRR-9", "W6MRR-14", "W6MRR-17",
                                  "W6MRR-19", "W6MRR-33", "W6MRR-44", "W6MRR-55", "W6MRR-69", "W6MRR-88",
                                  "W6MRR-99", "W6MRR-11", "W6MRR-12", "W6MRR-21", "W6MRR-22", "W6MRR-23",
                                  "W6MRR-24", "W6MRR-25", "W6MRR-26", "W6MRR-27", "W6MRR-28", "W6MRR-29"};

static void reset(int n) {
  NN = n;
  g_t = T0;
  g_air.clear();
  g_bursts.clear();
  g_actions.clear();
  g_events.clear();
  g_eventLines.clear();
  g_expect.clear();
  g_lossPct = 0;
  g_split = false;
  g_deaf.clear();
  g_range = 1000;
  g_measureFrom = 0;
  g_settle = 0;
  g_nextSample = T0;
  g_wasOneNet = false;
  S = Stats();
  for (int i = 0; i < MAXN; i++) {
    nodes[i] = Node();
    nodes[i].api = g_fapis[i];
    strlcpy(nodes[i].name, NAMES[i], sizeof(nodes[i].name));
    nodes[i].mac = 0x30AEA4000000ULL + 0x1000ULL * (i + 1) + (rnd64() & 0xFFF);
    nodes[i].ppm = (urand() * 2 - 1) * 20;  // typical ESP32 crystals: within +-20 ppm
    nodes[i].x = urand() * 300;
    nodes[i].y = urand() * 300;
  }
}
// Power everyone up over `stagger` seconds; the first `gpsCount` have GPS.
static void bench(int n, int gpsCount, double stagger) {
  reset(n);
  if (gpsCount == 3 && getenv("SIM_GPS")) gpsCount = atoi(getenv("SIM_GPS"));  // what-if: other GPS counts
  for (int i = 0; i < n; i++) {
    nodes[i].gps = i < gpsCount;
    double t = stagger > 0 ? urand() * stagger : 0;
    at(t, [i] { powerOn(i, (int64_t)(25e6 + urand() * 20e6)); });
  }
}

struct Result {
  std::string name;
  bool pass;
  std::string note;
};
static std::vector<Result> g_results;
static FILE* g_csv = nullptr;

static int netsNow(std::vector<int> who = {}) {
  if (who.empty()) for (int i = 0; i < NN; i++) if (nodes[i].alive) who.push_back(i);
  std::set<uint32_t> m;
  for (int i : who) {
    int r = nodes[i].api->role();
    if (r == MEMBER || r == MANAGER) m.insert(nodes[i].api->mgrId()); else m.insert(0xFFFFFFFF - i);
  }
  return (int)m.size();
}

static double held() { return S.afterSamples ? 100.0 * S.afterOne / S.afterSamples : 0; }
static void report(const char* name, bool pass, const char* fmt = "", ...) {
  char note[300];
  va_list a;
  va_start(a, fmt);
  vsnprintf(note, sizeof(note), fmt, a);
  va_end(a);
  uint64_t lost = S.sameNetSent - S.sameNetHeard;
  double oneNet = S.samples ? 100.0 * S.oneNetSamples / S.samples : 0;
  double heard = S.sameNetSent ? 100.0 * S.sameNetHeard / S.sameNetSent : 0;
  printf("%s %-22s first one net at %6.1fs; one net %5.1f%% of the time after that (%5.1f%% overall), splits %d, max nets %d\n",
         pass ? "PASS" : "FAIL", name, S.firstOneNet, held(), oneNet, S.splits, S.maxNets);
  printf("     in-net packets heard %5.1f%% (lost: loss %llu, burst %llu, collision %llu, timing/guard %llu, own TX %llu)\n",
         heard, (unsigned long long)S.lostLoss, (unsigned long long)S.lostBurst, (unsigned long long)S.lostCollide,
         (unsigned long long)S.lostTiming, (unsigned long long)S.lostOther);
  uint64_t tot = 0;
  for (auto h : S.hist) tot += h;
  printf("     sync error vs manager: max %lld us;", (long long)S.maxSyncErr);
  for (int k = 0; k < 7; k++)
    if (S.hist[k]) printf(" %s %.2f%%", HIST_LABEL[k], 100.0 * S.hist[k] / (tot ? tot : 1));
  printf("\n");
  uint32_t late = 0, qf = 0;
  for (int i = 0; i < NN; i++) { late += nodes[i].txLate; qf += nodes[i].queueFull; }
  int steps = g_events["Time step"];
  printf("     late TX %u, time steps %d, boards leaving the net %d, duplicate-address samples %d%s%s\n", late, steps, S.drops, S.dupAddr,
         S.maxUtcErr ? ", max error vs UTC " : "", S.maxUtcErr ? std::to_string(S.maxUtcErr).append(" us").c_str() : "");
  if (note[0]) printf("     %s\n", note);
  if (getenv("SIM_EVENTS")) {
    const char* tn[16] = {"?", "TEXT", "TEST", "BEACON", "NET", "JOIN", "DIR", "ALIVE", "VOICE", "POS", "ACK", "CHRPT", "LINKS", "13", "14", "15"};
    printf("     collisions (lost <- other):");
    for (int a = 0; a < 16; a++)
      for (int b = 0; b < 16; b++)
        if (S.collTypes[a][b]) printf(" %s<-%s %u", tn[a], tn[b], S.collTypes[a][b]);
    printf("\n");
    const char* rn[] = {"off", "static", "listen", "joining", "member", "MANAGER"};
    for (int i = 0; i < NN; i++) {
      Node& n = nodes[i];
      if (!n.alive) { printf("       %-8s off\n", n.name); continue; }
      use(i);
      printf("       %-8s id %08X %-7s addr %3u mgr %08X  time %-14s gps %d%s  ppm %+6.1f  up %.0fs\n", n.name, n.api->id(), rn[n.api->role()],
             n.api->addr(), n.api->mgrId(), n.api->tsState(), n.gps, n.gps && !n.gpsOk ? "(lost)" : "", n.ppm,
             (g_t - n.bootT) / 1e6);
    }
  }
  g_results.push_back({name, pass, note});
  if (g_csv) {
    fprintf(g_csv, "%s,%s,%.1f,%.1f,%d,%d,%.2f,%llu,%llu,%llu,%llu,%lld,%u,%d,%d,\"%s\"\n", name, pass ? "pass" : "FAIL",
            oneNet, S.firstOneNet, S.splits, S.maxNets, heard, (unsigned long long)S.lostLoss,
            (unsigned long long)S.lostBurst, (unsigned long long)S.lostCollide, (unsigned long long)S.lostTiming,
            (long long)S.maxSyncErr, late, steps, S.dupAddr, note);
    fflush(g_csv);
  }
  (void)lost;
}

// --- 1. Baseline: 12 boards, 3 with GPS, powered up over a minute.
static void scBaseline() {
  bench(12, 3, 60);
  g_measureFrom = 600;
  runUntil(1800);
  bool ok = S.oneNetSamples == S.samples && S.maxSyncErr < 1250 && S.lostTiming == 0;
  report("baseline", ok, "12 boards, 3 GPS, +-20 ppm, 30 min (measured from 10 min)");
}

// --- 2. Packet loss on every link.
static void scLoss(double pct) {
  bench(12, 3, 60);
  g_lossPct = pct;
  g_measureFrom = 900;
  runUntil(2700);
  char nm[32];
  snprintf(nm, sizeof(nm), "loss %g%%", pct);
  double one = S.samples ? 100.0 * S.oneNetSamples / S.samples : 0;
  // Up to 10 % loss the net must hold; at 25-50 % it should still come together.
  bool ok = pct <= 10 ? one >= 99.0 : (pct <= 25 ? one >= 90.0 : S.firstOneNet >= 0);
  report(nm, ok, "12 boards, 3 GPS, %g%% of packets lost on every link, 45 min (from 15 min)", pct);
}

// --- 3. Burst interference: wideband bursts (all channels) and a narrow one
// covering 20 channels, a few seconds every half minute.
static void scBurst(bool wide) {
  bench(12, 3, 60);
  g_measureFrom = 600;
  for (double t = 600; t < 2400; t += 20 + urand() * 20) {
    double len = 1 + urand() * (wide ? 4 : 10);
    int lo = wide ? 0 : irand(0, 107);
    g_bursts.push_back({T0 + (int64_t)(t * 1e6), T0 + (int64_t)((t + len) * 1e6), lo, wide ? 126 : lo + 19, 0, 0, 0});
  }
  runUntil(2400);
  double one = held();
  report(wide ? "burst wideband" : "burst 20 channels", one >= 99.0,
         wide ? "1-5 s bursts on every channel every 20-40 s, 30 min" : "1-11 s bursts on 20 channels every 20-40 s");
}

// --- 4. Random reboots (mean every 10 min per board, down 3-15 s), manager included.
static void scReboot() {
  bench(12, 3, 60);
  g_measureFrom = 600;
  for (int i = 0; i < 12; i++) {
    for (double t = 600 + urand() * 1200; t < 3600; t += 300 + urand() * 600) {
      double down = 3 + urand() * 12;
      at(t, [i] { powerOff(i); nodes[i].reboots++; });
      at(t + down, [i] { powerOn(i, (int64_t)(5e6 + urand() * 25e6)); });
    }
  }
  g_settle = 180;  // a board that just rebooted must be back on the net within 3 min
  runUntil(3600);
  uint32_t rb = 0;
  for (int i = 0; i < 12; i++) rb += nodes[i].reboots;
  double one = held();
  report("random reboot", one >= 99.0, "%u reboots in 50 min, boards must be back on the net 3 min after power-up", rb);
}

// --- 5. GPS failure: every GPS loses its fix at 15 min, back at 30 min.
static void scGpsFail() {
  bench(12, 3, 60);
  g_measureFrom = 600;
  at(900, [] { for (int i = 0; i < 3; i++) nodes[i].gpsOk = false; });
  at(1800, [] { for (int i = 0; i < 3; i++) nodes[i].gpsOk = true; });
  runUntil(2700);
  double one = held();
  report("GPS failure", one >= 99.0 && S.maxSyncErr < 1250, "all 3 GPS lose fix from 15 to 30 min");
}

// --- 5b. Short GPS dropouts and a time source out of reach (bench, 0.38.11 24 h run).
// GPS boards indoors lose PPS for a few minutes now and then; boards far from the
// net's time source miss its beacons for a minute or two while still hearing the
// rest of the net. Neither should take a board off the net.
static int g_steps0 = 0;  // time steps before the measurement started
static void countStepsFrom(double sec) { at(sec, [] { g_steps0 = g_events["Time step"]; }); }
static int stepsSince() { return g_events["Time step"] - g_steps0; }
static int gpsSource() {
  for (int i = 0; i < NN; i++)
    if (nodes[i].alive && nodes[i].gps && nodes[i].api->beaconing()) return i;
  return -1;
}
// which 0: the GPS boards that are not the source lose PPS 150 s, 4 times;
//       1: the source itself does.
static void scPpsDrop(int which) {
  bench(12, 3, 60);
  g_measureFrom = 880;  // after the start (a manager merge now and then, not what this tests)
  countStepsFrom(880);
  static std::vector<int> who;
  who.clear();
  at(850, [which] {
    int src = gpsSource();
    for (int i = 0; i < NN; i++)
      if (nodes[i].gps && (which == 1 ? i == src : i != src)) who.push_back(i);
  });
  for (int k = 0; k < 4; k++) {
    double t = 900 + k * 600;
    at(t, [] { for (int i : who) nodes[i].gpsOk = false; });
    at(t + 150, [] { for (int i : who) nodes[i].gpsOk = true; });
  }
  runUntil(3600);
  report(which ? "PPS drops, source" : "PPS drops, members", S.drops == 0 && held() >= 99.5 && stepsSince() == 0,
         "%zu GPS board(s) lose PPS for 150 s, 4 times", who.size());
}
// 4 boards without GPS can't hear the net's time source for 90 s, 4 times
// (everyone else they still hear).
static void scSrcFade() {
  bench(12, 3, 60);
  g_measureFrom = 880;
  countStepsFrom(880);
  static int src;
  static bool srcIsMgr;
  src = -1;
  at(850, [] {
    src = gpsSource();
    srcIsMgr = src >= 0 && nodes[src].api->role() == MANAGER;
    if (getenv("SIM_EVENTS"))
      for (int i = 0; i < NN; i++)
        if (nodes[i].alive) printf("  node %d %s role %d%s\n", i, nodes[i].name, (int)nodes[i].api->role(), i == src ? " (time source)" : "");
  });
  for (int k = 0; k < 4; k++) {
    double t = 900 + k * 600;
    at(t, [] { if (src >= 0) for (int i = 3; i < 7; i++) g_deaf.insert({src, i}); });
    at(t + 90, [] { g_deaf.clear(); });
  }
  runUntil(3600);
  // When the time source is also the manager, the 4 boards lose their manager
  // too and rejoin (net.cpp, the manager-loss scenarios test that): only check
  // that nobody's time steps.
  report("time source out of reach", stepsSince() == 0 && (srcIsMgr || (S.drops == 0 && held() >= 99.5)),
         "4 boards don't hear the time source for 90 s, 4 times%s", srcIsMgr ? " (the source is the manager too)" : "");
}

// --- 6. Wrong GPS time.
// (a) one GPS board powers up with UTC 1 s ahead (no leap-second count yet)
//     and gets it right 12.5 min later; (b) the same, but it powers up first;
// (c) one GPS board's PPS edge is 3 ms late (wrong cable / setting).
static void scGpsWrong(int which) {
  bench(12, 3, 60);
  g_measureFrom = 900;
  const char* nm = "";
  if (which == 0) {
    nm = "GPS 1 s ahead";
    nodes[2].gpsErrSec = 1;
    at(0, [] { nodes[2].gpsErrClearAt = T0 + (int64_t)(750e6); });
  } else if (which == 1) {
    nm = "GPS 1 s ahead, first up";
    g_actions.clear();
    nodes[0].gpsErrSec = 1;
    nodes[0].gpsErrClearAt = T0 + (int64_t)750e6;
    at(0, [] { powerOn(0, 25000000); });
    for (int i = 1; i < 12; i++) { double t = 90 + urand() * 60; at(t, [i] { powerOn(i, (int64_t)(25e6 + urand() * 20e6)); }); }
  } else if (which == 2) {
    nm = "GPS PPS 3 ms late";
    nodes[1].ppsErrUs = getenv("SIM_PPSERR") ? atoi(getenv("SIM_PPSERR")) : 3000;
  } else {
    nm = "GPS 2 s ahead forever";
    nodes[2].gpsErrSec = 2;
  }
  runUntil(2700);
  double one = held();
  report(nm, one >= 99.0 && S.lostTiming * 100 <= S.sameNetSent, "");
}

// --- 7. Crystal drift: no GPS, crystals out to +-50 ppm and one at +95 ppm.
static void scDrift() {
  bench(12, 0, 60);
  for (int i = 0; i < 12; i++) nodes[i].ppm = (urand() * 2 - 1) * 50;
  nodes[5].ppm = 95;
  g_measureFrom = 600;
  runUntil(2400);
  double one = held();
  report("clock drift", one >= 99.0 && S.maxSyncErr < 1250, "no GPS, crystals +-50 ppm, one at +95 ppm");
}

// --- 8. Net split and merge: two halves out of hearing for 15 min, then back.
static void scSplit(int gpsCount) {
  bench(12, gpsCount, 60);
  for (int i = 0; i < 12; i++) nodes[i].side = i % 2;
  at(600, [] { g_split = true; });
  double mergedAt = -1;
  runUntil(600);
  g_split = true;
  runUntil(1500);
  int netsSplit = netsNow();
  g_split = false;
  for (double t = 1500; t < 3300; t += 5) {
    runUntil(t + 5);
    if (mergedAt < 0 && netsNow() == 1) mergedAt = t + 5 - 1500;
  }
  char nm[40];
  snprintf(nm, sizeof(nm), "split+merge %s", gpsCount ? "GPS" : "no GPS");
  report(nm, mergedAt >= 0 && mergedAt < 600, "%d nets while split; one net %s%.0f s after the halves met",
         netsSplit, mergedAt < 0 ? "NOT within 30 min, " : "", mergedAt);
}

// --- 9. Duplicate call signs: two boards both named W6MRR-9.
static void scDupCall() {
  bench(12, 3, 60);
  strlcpy(nodes[7].name, "W6MRR-9", sizeof(nodes[7].name));
  g_measureFrom = 600;
  runUntil(1800);
  int r3 = nodes[3].api->role(), r7 = nodes[7].api->role();
  std::vector<int> others;
  for (int i = 0; i < 12; i++) if (i != 3 && i != 7) others.push_back(i);
  int nets = netsNow(others);
  bool bothIn = (r3 == MEMBER || r3 == MANAGER) && (r7 == MEMBER || r7 == MANAGER);
  int names = g_events["name"];
  report("duplicate call", nets == 1 && S.dupAddr == 0,
         "the two W6MRR-9 boards: roles %d and %d (%s), %d 'name' messages, other 10 boards in %d net(s)", r3, r7,
         bothIn ? "both on the net" : "one kept out", names, nets);
}

// --- 10. Full queues: every board offers 2 texts a second (TX queue of 8 fills).
static void scFullQueue() {
  bench(12, 3, 60);
  g_measureFrom = 600;
  at(600, [] { for (int i = 0; i < 12; i++) nodes[i].textRate = 2; });
  runUntil(1800);
  uint32_t qf = 0, q = 0;
  for (int i = 0; i < 12; i++) { qf += nodes[i].queueFull; q += nodes[i].textsQueued; }
  double one = held();
  report("full queues", one >= 99.0, "%u texts queued, %u refused (queue full); texts sent %llu, receptions %llu", q, qf,
         (unsigned long long)S.textsSent, (unsigned long long)S.textsHeard);
}

// --- 11. Slow radio: TX starts late (busy CPU, slow SPI). 1.5 ms fixed plus
// up to 1 ms jitter on every board; then one board 4 ms late.
static void scSlowRadio(int which) {
  bench(12, 3, 60);
  g_measureFrom = 600;
  if (which == 0) for (int i = 0; i < 12; i++) { nodes[i].txLatencyUs = 1500; nodes[i].txJitterUs = 1000; }
  else nodes[4].txLatencyUs = 4000;
  runUntil(1800);
  double one = held();
  report(which == 0 ? "slow radio all" : "slow radio one 4 ms", one >= 99.0,
         which == 0 ? "every TX 1.5-2.5 ms late (guard is %d us, TX at %d us)" : "one board's TX 4 ms late (guard %d us, TX at %d us)",
         GUARD_US, GUARD_US / 2);
}

// --- 12. Movement: area A (6 boards, 2 GPS) and area B (6 boards, none),
// 5 km apart. One A board drives to B over 10 minutes and back.
static void scMove(bool bGps) {
  reset(12);
  g_range = 1500;
  for (int i = 0; i < 12; i++) {
    nodes[i].x = (i < 6 ? 0 : 5000) + urand() * 300;
    nodes[i].gps = (i < 6 ? i < 2 : (bGps && i < 8));
    double t = urand() * 60;
    at(t, [i] { powerOn(i, (int64_t)(25e6 + urand() * 20e6)); });
  }
  const int mover = 5;
  runUntil(900);
  int netsA = netsNow({0, 1, 2, 3, 4, 5}), netsB = netsNow({6, 7, 8, 9, 10, 11});
  double x0 = nodes[mover].x;
  double joinedB = -1, backA = -1;
  uint32_t mgrB = nodes[6].api->mgrId(), mgrA = nodes[0].api->mgrId();
  for (double t = 900; t < 1500; t += 1) {  // drive out
    nodes[mover].x = x0 + (5000 - x0) * (t - 900) / 600;
    runUntil(t + 1);
  }
  for (double t = 1500; t < 2700; t += 5) {
    runUntil(t + 5);
    mgrB = nodes[6].api->mgrId();
    if (joinedB < 0 && nodes[mover].api->role() >= MEMBER && nodes[mover].api->mgrId() == mgrB) joinedB = t + 5 - 1500;
  }
  for (double t = 2700; t < 3300; t += 1) {  // drive back
    nodes[mover].x = 5000 + (x0 - 5000) * (t - 2700) / 600;
    runUntil(t + 1);
  }
  for (double t = 3300; t < 4500; t += 5) {
    runUntil(t + 5);
    mgrA = nodes[0].api->mgrId();
    if (backA < 0 && nodes[mover].api->role() >= MEMBER && nodes[mover].api->mgrId() == mgrA) backA = t + 5 - 3300;
  }
  report(bGps ? "move, both GPS" : "move, B no GPS", joinedB >= 0 && joinedB < 600 && backA >= 0 && backA < 600,
         "area nets %d+%d; mover on B's net %s%.0f s after arriving, back on A's %s%.0f s after returning", netsA, netsB,
         joinedB < 0 ? "NEVER (20 min), " : "", joinedB, backA < 0 ? "NEVER (20 min), " : "", backA);
}

// --- 13. Long run: everything at once at a gentle rate, for SIM_HOURS (default 24).
static void scSoak() {
  double hours = getenv("SIM_HOURS") ? atof(getenv("SIM_HOURS")) : 24;
  bench(12, 3, 60);
  g_lossPct = 5;
  g_measureFrom = 900;
  g_settle = 180;
  double end = hours * 3600;
  for (int i = 0; i < 12; i++)
    for (double t = 1800 + urand() * 7200; t < end; t += 3600 + urand() * 7200) {
      double down = 3 + urand() * 12;
      at(t, [i] { powerOff(i); nodes[i].reboots++; });
      at(t + down, [i] { powerOn(i, (int64_t)(5e6 + urand() * 25e6)); });
    }
  for (double t = 900; t < end; t += 60 + urand() * 240) {
    double len = 1 + urand() * 3;
    g_bursts.push_back({T0 + (int64_t)(t * 1e6), T0 + (int64_t)((t + len) * 1e6), 0, 126, 0, 0, 0});
  }
  for (double t = 3600; t < end; t += 4 * 3600) {  // GPS outage for 20 min every 4 h
    at(t, [] { for (int i = 0; i < 3; i++) nodes[i].gpsOk = false; });
    at(t + 1200, [] { for (int i = 0; i < 3; i++) nodes[i].gpsOk = true; });
  }
  runUntil(end);
  double one = held();
  uint32_t rb = 0;
  for (int i = 0; i < 12; i++) rb += nodes[i].reboots;
  char nm[24];
  snprintf(nm, sizeof(nm), "soak %gh", hours);
  report(nm, S.maxNets <= 2 && one >= 90, "5%% loss, wideband bursts every 1-5 min, %u reboots, GPS out 20 min every 4 h", rb);
}

struct Scenario { const char* name; std::function<void()> fn; };

int main(int argc, char** argv) {
  g_log = getenv("SIM_LOG") != nullptr;
  if (getenv("SIM_SEED")) g_rng ^= (uint64_t)atoll(getenv("SIM_SEED")) * 0x9E3779B97F4A7C15ULL;
  if (getenv("SIM_CSV")) {
    g_csv = fopen(getenv("SIM_CSV"), "w");
    if (g_csv) fprintf(g_csv, "scenario,result,one_net_pct,first_one_net_s,splits,max_nets,in_net_heard_pct,lost_loss,"
                              "lost_burst,lost_collision,lost_timing,max_sync_err_us,late_tx,time_steps,dup_addr,note\n");
  }
  std::vector<Scenario> all = {
      {"baseline", scBaseline},
      {"loss1", [] { scLoss(1); }},     {"loss5", [] { scLoss(5); }},
      {"loss10", [] { scLoss(10); }},   {"loss25", [] { scLoss(25); }},
      {"loss50", [] { scLoss(50); }},   {"burstwide", [] { scBurst(true); }},
      {"burstnarrow", [] { scBurst(false); }},
      {"reboot", scReboot},             {"gpsfail", scGpsFail},
      {"ppsdrop", [] { scPpsDrop(0); }}, {"ppsdropsrc", [] { scPpsDrop(1); }},
      {"srcfade", scSrcFade},
      {"gps1s", [] { scGpsWrong(0); }}, {"gps1sfirst", [] { scGpsWrong(1); }},
      {"gps3ms", [] { scGpsWrong(2); }}, {"gps2s", [] { scGpsWrong(3); }},
      {"drift", scDrift},
      {"split", [] { scSplit(3); }},    {"splitnogps", [] { scSplit(0); }},
      {"dupcall", scDupCall},           {"fullqueue", scFullQueue},
      {"slowradio", [] { scSlowRadio(0); }}, {"slowone", [] { scSlowRadio(1); }},
      {"move", [] { scMove(true); }},   {"movenogps", [] { scMove(false); }},
      {"soak", scSoak},
  };
  std::vector<std::string> want(argv + 1, argv + argc);
  if (want.size() == 1 && want[0] == "list") {
    for (auto& s : all) printf("%s\n", s.name);
    return 0;
  }
  // Each scenario runs in its own process: the node code keeps state in
  // statics that begin() doesn't all clear, as on a board that never reboots.
  int fails = 0, runs = 0;
  std::vector<std::string> failed;
  for (auto& s : all) {
    bool run = want.empty() ? strcmp(s.name, "soak") != 0 : std::find(want.begin(), want.end(), s.name) != want.end();
    if (!run) continue;
    printf("== %s\n", s.name);
    fflush(stdout);
    if (g_csv) fflush(g_csv);
    pid_t pid = fork();
    if (pid == 0) {
      s.fn();
      if (getenv("SIM_EVENTS"))
        for (auto& l : g_eventLines) printf("  %s\n", l.c_str());
      fflush(stdout);
      if (g_csv) fflush(g_csv);
      _exit(g_results.size() == 1 && g_results[0].pass ? 0 : 1);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    runs++;
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) { fails++; failed.push_back(s.name); }
  }
  printf("\n%d of %d scenarios failed", fails, runs);
  for (auto& f : failed) printf(" %s", f.c_str());
  printf("\n");
  if (g_csv) fclose(g_csv);
  return fails ? 1 : 0;
}
