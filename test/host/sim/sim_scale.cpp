// Scale simulation of the managed net: up to 100 nodes running their own copy of
// net.cpp (node_scale.inc), on one shared clock, with the radio and app traffic
// modelled closely enough to see how forming, holding and recovering a net
// changes with its size. Build and run with run_scale.sh.
//
//   ./sim_scale <nodes> <seed> [scenario]   scenario: all (default), cold, coldsame, mgr, leave, mgraway, churn, startup
//   startup: SIM_CASE=cold|cold1s|partial|preflate SIM_PREF=<preferred boards> SIM_MEET=0|1|2 (see startupStudy)
//
// Modelled:
//  - one transmitter per slot is heard by every other node in range (same group),
//    each link losing its own share of packets (SIM_LOSS base % + up to SIM_SPREAD %
//    more per link); two or more senders in a slot collide (no capture); half duplex
//  - time sync slots (every 32nd slot, and one slot per 127-slot epoch on the
//    acquisition channel unless it is the net beacon): no net traffic, as radio.cpp
//  - app.cpp own-slot traffic: manager beacon copy every 2nd frame, link report
//    about once a minute (one 12-neighbour part per own slot), keepalive every 10 frames
//  - timesrc scouting: members away 16.74 s every 2-5 min for the first 25 min
//    after GPS time, then every 10-20 min; a manager alone for a minute scouts too.
//    First own slot after a scout sends a keepalive (radio.cpp).
// Not modelled: timesrc itself (every node has the same, perfect time), hop
// channels and the adaptive hop set, capture effect, RSSI, voice and texts.
#include "Arduino.h"
#include "simapi.h"
#include "simscale.h"
#include "../../../src/packet.h"
#include "../../../src/settings.h"
#include "../../../src/timebase.h"
#include <vector>
#include <set>
#include <map>
#include <string>
#include <algorithm>

int64_t g_simTimeUs = 0;
bool g_simVerbose = false;
uint32_t millis() { return (uint32_t)(g_simTimeUs / 1000); }
static uint64_t rng = 88172645463325252ULL;
static uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 11); }
long random(long a, long b) { return b > a ? a + (long)(rnd() % (uint32_t)(b - a)) : a; }
static double urand() { return rnd() / 4294967296.0; }  // 0..1

uint8_t netTag() { return 0x5A; }
const char* timeModeName(TimeMode) { return "auto"; }
namespace timebase {
int64_t localUs() { return g_simTimeUs; }
int64_t nowUs() { return g_simTimeUs; }
int64_t toNetwork(int64_t l) { return l; }
bool synced() { return true; }
}  // namespace timebase

extern NodeApi* g_apis[];
extern ScaleApi* g_xapis[];
extern const int g_apiCount;

static const int MAXN = 100;
static const int64_t T = SLOT_US;
static const int64_t SCOUT_US = 127LL * SLOT_US + 1500000;
enum { OFF, STATIC, LISTEN, JOINING, MEMBER, MANAGER };

static int NN = 8;
static bool alive[MAXN];
static int64_t powerAt[MAXN];      // when it gets GPS time (it is off before)
static int group[MAXN];            // nodes hear only others in their group
static uint8_t loss[MAXN][MAXN];   // % lost on link tx -> rx
static int64_t awayUntil[MAXN];
static int64_t nextScoutUs[MAXN];
static int64_t lastTxSlot[MAXN];
static int64_t linkNextUs[MAXN];
static int linkParts[MAXN];
static int64_t loneSinceUs[MAXN];
static int g_cur = 0;
// Startup study (scenario "startup"): time class per node. Boards on another
// class (say 1 s off) are on other hop channels in every slot: they hear each
// other only in scouts (timesrc) and, with the wide meeting window, there.
static int tclass[MAXN];
static int g_meet = 0;          // 0 none, 1 meeting slot (same time only), 2 wide meeting window (heals 1 s)
static int g_moves = 0;         // boards that left their net for a better one (scout or meeting)
static bool g_scoutHeal = false;  // scouts act on what they hear (startup study)
static void heal(int i, bool otherClassOnly, bool anyClass);
static bool noSync = false;  // SIM_NOSYNC=1: no time sync slots (to see what they cost)
static char names[MAXN][9];

// Counters (reset per phase).
struct Count {
  int slotTaken = 0, lostMgr = 0, follow = 0, deputy = 0, stepDown = 0, started = 0, freed = 0, full = 0, handBack = 0;
  uint32_t collisions = 0, joinTx = 0, scouts = 0;
};
static Count cnt;
static bool logEvents = false;

void simEvent(const char* line) {
  std::string s(line);
  if (s.find("My slot was taken back") != std::string::npos) cnt.slotTaken++;
  else if (s.find("Lost the net manager") != std::string::npos) cnt.lostMgr++;
  else if (s.find("rejoining") != std::string::npos && s.find("Following") != std::string::npos) cnt.follow++;
  else if (s.find("deputy") != std::string::npos && s.find("taking over") != std::string::npos) cnt.deputy++;
  else if (s.find("stepping down") != std::string::npos && s.find("once") == std::string::npos) cnt.stepDown++;
  else if (s.find("starting the net") != std::string::npos) cnt.started++;
  else if (s.find("slot freed") != std::string::npos) cnt.freed++;
  else if (s.find("Net full") != std::string::npos) cnt.full++;
  else if (s.find("returning to member") != std::string::npos) cnt.handBack++;
  if (logEvents && s.find("Net:") == std::string::npos)
    printf("%9.2fs %-5s %s\n", g_simTimeUs / 1e6, names[g_cur], line);
}

static uint64_t macOf(int i, int seed) { return 0x2C0000000000ULL + ((uint64_t)(i * 2654435761u ^ (seed * 40503u)) & 0xFFFFFFFFFFULL); }

static bool scoutingNow() { return g_simTimeUs < awayUntil[g_cur]; }

// One slot per 127-slot epoch lands on the acquisition channel (hopseq): its place moves each epoch.
static bool acqSlot(int64_t s) {
  uint64_t e = (uint64_t)(s / 127);
  uint64_t h = e * 0x9E3779B97F4A7C15ULL;
  h ^= h >> 29;
  return (int64_t)(h % 127) == s % 127;
}

static void step(int64_t s) {
  g_simTimeUs = s * T + 1000;
  for (int i = 0; i < NN; i++) if (alive[i]) { g_cur = i; g_apis[i]->loop(); }
  static uint8_t buf[MAXN][PKT_MAX_LEN];
  size_t len[MAXN];
  int tx[MAXN], ntx = 0;
  bool syncA = !noSync && s % 32 == 0, syncB = !noSync && acqSlot(s);
  for (int i = 0; i < NN; i++) {
    if (!alive[i] || g_simTimeUs < awayUntil[i]) continue;
    g_cur = i;
    if (syncA || (syncB && g_apis[i]->pos(s) != 0)) continue;  // time sync slot: no net traffic
    len[i] = 0;
    int use = g_apis[i]->plan(s, buf[i], len[i]);
    int role = g_apis[i]->role();
    if (use == 4) use = 0;  // granted free position: no long texts in this sim
    if (use == 1) {  // own slot: what app.cpp's slot filler would send
      len[i] = 0;
      uint16_t n = g_apis[i]->n();
      bool keep = s - lastTxSlot[i] >= (int64_t)10 * n;
      if (role == MANAGER) len[i] = g_apis[i]->ownBeacon(s, buf[i]);
      if (!len[i] && (role == MEMBER || role == MANAGER) && (linkParts[i] > 0 || g_simTimeUs >= linkNextUs[i])) {
        if (linkParts[i] <= 0) {
          int heard = 0;
          for (int j = 0; j < NN; j++) if (j != i && alive[j] && group[j] == group[i]) heard++;
          if (heard > 48) heard = 48;
          linkParts[i] = heard ? (heard + 11) / 12 : 1;
          linkNextUs[i] = g_simTimeUs + 60000000LL + (int64_t)random(0, 10000) * 1000;
        }
        linkParts[i]--;
        PktHeader h = {PKT_LINKS, 0x5A, g_apis[i]->addr(), 0, 0};
        uint8_t pl[40] = {};
        len[i] = pktEncode(h, pl, sizeof(pl), buf[i], PKT_MAX_LEN);
      }
      if (!len[i] && keep) {
        PktHeader h = {PKT_ALIVE, 0x5A, g_apis[i]->addr(), 0, 0};
        len[i] = pktEncode(h, nullptr, 0, buf[i], PKT_MAX_LEN);
      }
      if (!len[i]) use = 0;
    }
    if (use == 3) {
      PktHeader h; const uint8_t* p; size_t pl;
      if (pktDecode(buf[i], len[i], h, p, pl) && h.type == PKT_JOIN) cnt.joinTx++;
    }
    if (use != 0 && len[i] > 0) { tx[ntx++] = i; lastTxSlot[i] = s; }
  }
  g_simTimeUs = s * T + 100000;
  if (ntx) {
    for (int r = 0; r < NN; r++) {
      if (!alive[r] || g_simTimeUs < awayUntil[r]) continue;
      int heard = -1, c = 0;
      bool txing = false;
      for (int k = 0; k < ntx; k++) {
        int t = tx[k];
        if (t == r) txing = true;
        else if (group[t] == group[r] && tclass[t] == tclass[r]) { heard = t; c++; }
      }
      if (txing || !c) continue;
      if (c > 1) { cnt.collisions++; continue; }
      if ((int)(rnd() % 100) < loss[heard][r]) continue;
      PktHeader h; const uint8_t* p; size_t pl;
      if (pktDecode(buf[heard], len[heard], h, p, pl)) { g_cur = r; g_apis[r]->rx(h.type, h.src, p, pl, s); }
    }
  }
  for (int i = 0; i < NN; i++) if (alive[i]) { g_cur = i; g_apis[i]->loop(); }
  g_simTimeUs = (s + 1) * T;
}

// Once a simulated second: power-ups and scouting.
static void perSecond() {
  int64_t now = g_simTimeUs;
  for (int i = 0; i < NN; i++) {
    if (!alive[i] && powerAt[i] >= 0 && now >= powerAt[i]) {
      alive[i] = true;
      awayUntil[i] = 0;
      lastTxSlot[i] = -1000000;
      linkNextUs[i] = now + 60000000LL;
      linkParts[i] = 0;
      nextScoutUs[i] = 0;
      loneSinceUs[i] = 0;
    }
    if (!alive[i] || now < awayUntil[i]) continue;
    if (awayUntil[i]) {  // back from a scout: keepalive at once; timesrc leaves for a better net it heard
      awayUntil[i] = 0;
      lastTxSlot[i] = -1000000;
      g_cur = i;
      if (g_scoutHeal) heal(i, false, true);
    }
    g_cur = i;
    int r = g_apis[i]->role();
    int others = g_apis[i]->members();
    if (r == MANAGER && others == 0) { if (!loneSinceUs[i]) loneSinceUs[i] = now; }
    else loneSinceUs[i] = 0;
    bool lone = loneSinceUs[i] && now - loneSinceUs[i] > 60000000LL;
    if (r != MEMBER && !lone) continue;
    bool fast = lone || now - powerAt[i] < 25LL * 60 * 1000000 || (others > 0 && others <= 2);
    if (!nextScoutUs[i]) { nextScoutUs[i] = now + 30000000LL + (int64_t)random(0, 90000) * 1000; continue; }
    if (now < nextScoutUs[i]) continue;
    nextScoutUs[i] = now + (fast ? 120000000LL + (int64_t)random(0, 180000) * 1000
                                 : 600000000LL + (int64_t)random(0, 600000) * 1000);
    awayUntil[i] = now + SCOUT_US;
    cnt.scouts++;
  }
}


// Size of the net manager m runs (itself and the members following it).
static int netSize(int m) {
  if (m < 0 || !alive[m] || g_apis[m]->role() != MANAGER) return 0;
  uint32_t id = g_apis[m]->id();
  int n = 1;
  for (int j = 0; j < NN; j++)
    if (j != m && alive[j] && group[j] == group[m] && tclass[j] == tclass[m] && g_apis[j]->role() == MEMBER &&
        g_xapis[j]->mgrId() == id)
      n++;
  return n;
}
static int managerOf(int i) {
  if (g_apis[i]->role() == MANAGER) return i;
  if (g_apis[i]->role() != MEMBER) return -1;
  uint32_t id = g_xapis[i]->mgrId();
  for (int j = 0; j < NN; j++)
    if (alive[j] && group[j] == group[i] && tclass[j] == tclass[i] && g_apis[j]->role() == MANAGER && g_apis[j]->id() == id) return j;
  return -1;
}
// PR 10's rule between nets: bigger (in 4-node map chunks), then lower ID.
static bool betterNet(int a, int b) {
  if (b < 0) return a >= 0;
  int ca = (netSize(a) + 3) / 4, cb = (netSize(b) + 3) / 4;
  if (ca != cb) return ca > cb;
  return g_apis[a]->id() < g_apis[b]->id();
}
static void moveTo(int i, int m) {
  g_cur = i;
  if (!g_apis[i]->leave()) return;
  tclass[i] = tclass[m];
  g_moves++;
  if (logEvents) printf("%9.2fs %-5s * moves to %s's net (time class %d)\n", g_simTimeUs / 1e6, names[i], names[m], tclass[m]);
}
// Node i heard manager candidates (scout or meeting): leave for the best if it beats its own net.
static void heal(int i, bool otherClassOnly, bool anyClass) {
  int mine = managerOf(i);
  int best = -1;
  for (int m = 0; m < NN; m++) {
    if (m == i || m == mine || !alive[m] || group[m] != group[i] || g_apis[m]->role() != MANAGER) continue;
    if (g_simTimeUs < awayUntil[m]) continue;
    bool other = tclass[m] != tclass[i];
    if (otherClassOnly && !other) continue;
    if (!anyClass && other) continue;
    if ((int)(rnd() % 100) < loss[m][i]) continue;
    if (best < 0 || betterNet(m, best)) best = m;
  }
  if (best >= 0 && (mine < 0 ? g_apis[i]->role() == MANAGER : betterNet(best, mine))) moveTo(i, best);
}
// Meeting slot every 10 s (or the wide window every 60 s): managers send a
// short beacon there with probability 1/2, everyone listens; a node that hears
// exactly one manager of a better net leaves for it.
static void meeting() {
  std::vector<int> tx;
  for (int m = 0; m < NN; m++)
    if (alive[m] && g_simTimeUs >= awayUntil[m] && g_apis[m]->role() == MANAGER && rnd() % 2) tx.push_back(m);
  for (int r = 0; r < NN; r++) {
    if (!alive[r] || g_simTimeUs < awayUntil[r]) continue;
    int heard = -1, c = 0;
    bool txing = false;
    for (int m : tx) {
      if (m == r) { txing = true; continue; }
      if (group[m] != group[r]) continue;
      if (g_meet == 1 && tclass[m] != tclass[r]) continue;  // one slot: 1 s off is a different slot
      heard = m; c++;
    }
    if (txing || c != 1 || (int)(rnd() % 100) < loss[heard][r]) continue;
    int mine = managerOf(r);
    if (heard == mine) continue;
    int role = g_apis[r]->role();
    if (role != MEMBER && role != MANAGER) continue;
    if (betterNet(heard, mine)) moveTo(r, heard);
  }
}

static void runFor(double sec) {
  int64_t end = g_simTimeUs + (int64_t)(sec * 1e6);
  int64_t s = g_simTimeUs / T;
  while (g_simTimeUs < end) {
    if ((s * T) % 1000000 < T) {
      perSecond();
      int64_t sec = s * T / 1000000;
      if (g_meet && sec % (g_meet == 2 ? 60 : 10) == 0) meeting();
    }
    step(s++);
  }
}

// Net state among the nodes of one group that are on.
struct State {
  int mgrs = 0, members = 0, other = 0, dupAddr = 0, wrongMgr = 0, alive = 0, noSlot = 0, noMap = 0;
  int mgr = -1;
  uint16_t n = 0;
  bool one() const { return mgrs == 1 && other == 0 && dupAddr == 0 && wrongMgr == 0; }
};
static State look(int grp) {
  State st;
  std::map<uint8_t, int> addrs;
  for (int i = 0; i < NN; i++) {
    if (!alive[i] || group[i] != grp) continue;
    st.alive++;
    int r = g_apis[i]->role();
    if (r == MANAGER) { st.mgrs++; if (st.mgr < 0 || g_apis[i]->id() < g_apis[st.mgr]->id()) st.mgr = i; }
    else if (r == MEMBER) { st.members++; if (!g_xapis[i]->ownSlot()) st.noSlot++; }
    else { st.other++; if (r == JOINING && !g_xapis[i]->haveMap()) st.noMap++; }
    if (r == MANAGER || r == MEMBER) addrs[g_apis[i]->addr()]++;
  }
  for (auto& a : addrs) if (a.second > 1) {
    st.dupAddr += a.second - 1;
    if (getenv("SIM_DUP")) {
      static std::set<std::pair<int,int>> seen;
      for (int i = 0; i < NN; i++) if (alive[i] && group[i] == grp && g_apis[i]->addr() == a.first && (g_apis[i]->role() == MEMBER || g_apis[i]->role() == MANAGER))
        if (seen.insert({a.first, i}).second) printf("DUP t=%.0f addr %u held by %s role %d ownslot %d\n", g_simTimeUs / 1e6, a.first, names[i], g_apis[i]->role(), g_xapis[i]->ownSlot());
    }
  }
  if (st.mgr >= 0) {
    st.n = g_apis[st.mgr]->n();
    uint32_t id = g_apis[st.mgr]->id();
    for (int i = 0; i < NN; i++)
      if (alive[i] && group[i] == grp && g_apis[i]->role() == MEMBER && g_xapis[i]->mgrId() != id) st.wrongMgr++;
  }
  return st;
}

// Run until the group is one net and stays so for holdSec, at most maxSec.
// Returns seconds to settle (from now), or -1.
struct Settle { double t = -1; int maxMgrs = 0; double splitSec = 0; State last; };
static Settle settle(int grp, double holdSec, double maxSec, bool quietLog = true) {
  Settle r;
  double start = g_simTimeUs / 1e6, okSince = -1;
  while (g_simTimeUs / 1e6 - start < maxSec) {
    runFor(1);
    State st = look(grp);
    r.maxMgrs = std::max(r.maxMgrs, st.mgrs);
    if (getenv("SIM_TRACE")) printf("  t=%.0f mgrs=%d mem=%d other=%d (nomap %d) dup=%d wrong=%d noslot=%d N=%u\n", g_simTimeUs / 1e6, st.mgrs, st.members, st.other, st.noMap, st.dupAddr, st.wrongMgr, st.noSlot, st.n);
    if (st.mgrs > 1) r.splitSec += 1;
    double now = g_simTimeUs / 1e6;
    if (st.one()) {
      if (okSince < 0) okSince = now;
      if (now - okSince >= holdSec) { r.t = okSince - start; r.last = st; return r; }
    } else okSince = -1;
    r.last = st;
  }
  (void)quietLog;
  return r;
}

static void printState(const char* lbl, const State& st) {
  printf("    %-22s mgrs=%d members=%d (%d without a slot in their map) not-in=%d dup-addr=%d wrong-mgr=%d N=%u\n", lbl,
         st.mgrs, st.members, st.noSlot, st.other, st.dupAddr, st.wrongMgr, st.n);
}
static void printCount(const char* lbl) {
  printf("    %-22s slot-taken=%d lost-mgr=%d follow-new=%d deputy-took=%d stepped-down=%d started=%d freed=%d "
         "net-full=%d joins-sent=%u collisions=%u scouts=%u\n",
         lbl, cnt.slotTaken, cnt.lostMgr, cnt.follow, cnt.deputy, cnt.stepDown, cnt.started, cnt.freed, cnt.full,
         cnt.joinTx, cnt.collisions, cnt.scouts);
}

static int g_seed = 1;
static void initNodes(int baseLoss, int spread) {
  for (int i = 0; i < NN; i++) {
    snprintf(names[i], sizeof(names[i]), "N%03d", i);
    g_cur = i;
    g_apis[i]->init(macOf(i, g_seed), names[i], 8);
    alive[i] = false;
    powerAt[i] = -1;
    group[i] = 0;
    awayUntil[i] = 0;
    for (int j = 0; j < NN; j++) loss[i][j] = (uint8_t)(baseLoss + (spread ? random(0, spread + 1) : 0));
  }
}

// Per-node time to join after power-up.
static void joinTimes(std::vector<double>& out, double horizon) {
  std::vector<double> first(NN, -1);
  double start = g_simTimeUs / 1e6;
  while (g_simTimeUs / 1e6 - start < horizon) {
    runFor(1);
    if (getenv("SIM_TRACE") && (int)(g_simTimeUs / 1000000) % 30 == 0) {
      State st = look(0);
      printf("  t=%.0f mgrs=%d mem=%d other=%d (nomap %d) N=%u\n", g_simTimeUs / 1e6, st.mgrs, st.members, st.other, st.noMap, st.n);
    }
    bool all = true;
    for (int i = 0; i < NN; i++) {
      if (first[i] >= 0) continue;
      int r = alive[i] ? g_apis[i]->role() : OFF;
      if (r == MEMBER || r == MANAGER) first[i] = g_simTimeUs / 1e6 - powerAt[i] / 1e6;
      else all = false;
    }
    if (all) break;
  }
  out = first;
}

static void pct(const char* lbl, std::vector<double> v) {
  std::sort(v.begin(), v.end());
  int miss = 0;
  std::vector<double> ok;
  for (double x : v) { if (x < 0) miss++; else ok.push_back(x); }
  if (ok.empty()) { printf("    %-22s none joined\n", lbl); return; }
  printf("    %-22s median %.0f s, 90%% %.0f s, last %.0f s%s\n", lbl, ok[ok.size() / 2], ok[(ok.size() * 9) / 10 < ok.size() ? (ok.size() * 9) / 10 : ok.size() - 1],
         ok.back(), miss ? " (some never joined)" : "");
  if (miss) printf("    %-22s %d node(s) never joined\n", "", miss);
}


// Startup study: SIM_PREF boards may start a net after 20 s, the rest wait
// 180 s (set listen); SIM_MEET 1 = meeting slot every 10 s, 2 = wide window
// every 60 s; SIM_CASE cold | cold1s | partial | preflate.
static int startupStudy() {
  g_scoutHeal = true;
  int pref = getenv("SIM_PREF") ? atoi(getenv("SIM_PREF")) : 0;
  g_meet = getenv("SIM_MEET") ? atoi(getenv("SIM_MEET")) : 0;
  std::string cs = getenv("SIM_CASE") ? getenv("SIM_CASE") : "cold";
  for (int i = 0; i < NN; i++) {
    tclass[i] = 0;
    g_xapis[i]->setListen(pref && i >= pref ? 180 : 20);
  }
  auto offOne = [&](std::vector<int> v, int k) {  // k of these boards get time 1 s off
    for (int j = 0; j < k && j < (int)v.size(); j++) { int x = j + (int)random(0, (long)v.size() - j); std::swap(v[j], v[x]); tclass[v[j]] = 1; }
  };
  std::vector<int> everyone;
  for (int i = 0; i < NN; i++) everyone.push_back(i);
  int64_t t0 = 0;
  if (cs == "partial") {
    // A settled net, then half the boards lose power for 10 s; 3 in 4 of
    // them come back with GPS time 1 s off (tonight: 4 of 8, 3 off).
    for (int i = 0; i < NN; i++) powerAt[i] = 1000000 + (int64_t)(urand() * 60e6);
    Settle s0 = settle(0, 60, 2400);
    if (s0.t < 0) { printf("R startup case=%s settle=-1 note=never-formed\n", cs.c_str()); return 0; }
    runFor(600);
    std::vector<int> down;
    for (int i = 0; i < NN; i++) if (rnd() % 2 == 0 && (int)down.size() < NN / 2) down.push_back(i);
    while ((int)down.size() < NN / 2) { int x = (int)random(0, NN); if (std::find(down.begin(), down.end(), x) == down.end()) down.push_back(x); }
    for (int i : down) { alive[i] = false; powerAt[i] = g_simTimeUs + 10000000 + (int64_t)(urand() * 2e6); }
    int k = std::max(1, (int)(down.size() * 3 / 4));
    offOne(down, k);
    t0 = g_simTimeUs;
    // restarted boards begin again from scratch (a reboot)
    for (int i : down) { g_cur = i; g_apis[i]->init(macOf(i, g_seed), names[i], 8); g_xapis[i]->setListen(pref && i >= pref ? 180 : 20); }
  } else {
    bool late = cs == "preflate";
    for (int i = 0; i < NN; i++) {
      powerAt[i] = 1000000 + (int64_t)(urand() * 1e6);  // one supply: all within 1 s
      if (late && i < pref) powerAt[i] += 180000000;      // preferred boards 3 min late
    }
    if (cs == "cold1s") offOne(everyone, std::max(2, NN / 4));
  }
  cnt = Count();
  g_moves = 0;
  // Follow until one net for 60 s (at most 40 min).
  double start = g_simTimeUs / 1e6, okSince = -1, splitS = 0, settleT = -1;
  int maxNets = 0;
  while (g_simTimeUs / 1e6 - start < 2400) {
    runFor(1);
    State st = look(0);
    int nets = st.mgrs;
    maxNets = std::max(maxNets, nets);
    if (nets > 1) splitS++;
    bool allOn = true;
    for (int i = 0; i < NN; i++) if (!alive[i]) allOn = false;
    double now = g_simTimeUs / 1e6;
    if (allOn && st.one()) {
      if (okSince < 0) okSince = now;
      if (now - okSince >= 60) { settleT = okSince - t0 / 1e6 - (t0 ? 0 : 1); break; }
    } else okSince = -1;
  }
  int rejoins = cnt.follow + cnt.lostMgr + cnt.slotTaken;
  int cls1 = 0;
  for (int i = 0; i < NN; i++) cls1 += tclass[i];
  printf("R startup case=%s pref=%d meet=%d settle=%d maxnets=%d splitsec=%.0f rejoins=%d moves=%d started=%d off1s_left=%d\n",
         cs.c_str(), pref, g_meet, (int)settleT, maxNets, splitS, rejoins, g_moves, cnt.started, cls1);
  // Then 30 min of calm: does it stay one net?
  int split2 = 0;
  for (int t = 0; t < 1800; t++) { runFor(1); if (look(0).mgrs > 1) split2++; }
  State e = look(0);
  printf("R after30 splitsec=%d mgrs=%d notin=%d rejoins=%d\n", split2, e.mgrs, e.other, cnt.follow + cnt.lostMgr + cnt.slotTaken - rejoins);
  return 0;
}

int main(int argc, char** argv) {
  NN = argc > 1 ? atoi(argv[1]) : 8;
  g_seed = argc > 2 ? atoi(argv[2]) : 1;
  std::string sc = argc > 3 ? argv[3] : "all";
  int baseLoss = getenv("SIM_LOSS") ? atoi(getenv("SIM_LOSS")) : 5;
  int spread = getenv("SIM_SPREAD") ? atoi(getenv("SIM_SPREAD")) : 15;
  double stagger = getenv("SIM_STAGGER") ? atof(getenv("SIM_STAGGER")) : 90;
  logEvents = getenv("SIM_LOG") != nullptr;
  noSync = getenv("SIM_NOSYNC") != nullptr;
  if (NN < 2 || NN > g_apiCount || NN > MAXN) { printf("nodes: 2..%d\n", g_apiCount); return 2; }
  rng ^= (uint64_t)g_seed * 0x9E3779B97F4A7C15ULL;
  for (int k = 0; k < 10; k++) rnd();
  initNodes(baseLoss, spread);
  printf("== %d nodes, seed %d, loss %d%%+0..%d%% per link, power-up spread %.0f s\n", NN, g_seed, baseLoss, spread, stagger);

  if (sc == "startup") return startupStudy();
  bool all = sc == "all";
  // 1. Cold start: every board powers up, GPS time arrives at a random moment.
  bool same = sc == "coldsame";
  for (int i = 0; i < NN; i++) powerAt[i] = 1000000 + (int64_t)(urand() * (same ? 1 : stagger) * 1e6);
  printf("-- cold start%s\n", same ? " (all within 1 s)" : "");
  cnt = Count();
  std::vector<double> jt;
  joinTimes(jt, 1800);
  pct("time to first join", jt);
  Settle s1 = settle(0, 60, 2400);
  double lastOn = 0;
  for (int i = 0; i < NN; i++) lastOn = std::max(lastOn, powerAt[i] / 1e6);
  double tCold = s1.t < 0 ? -1 : g_simTimeUs / 1e6 - 60 - lastOn;  // one net, seconds after the last board got GPS time
  printf("    one net after          %s after the last board came up (max %d managers, %.0f s with 2+ managers)\n",
         s1.t < 0 ? "never (40 min)" : (std::to_string((int)tCold) + " s").c_str(), s1.maxMgrs, s1.splitSec);
  printf("R cold settle=%d maxmgr=%d lastjoin=%.0f never=%d\n", s1.t < 0 ? -1 : (int)tCold, s1.maxMgrs, *std::max_element(jt.begin(), jt.end()), (int)std::count(jt.begin(), jt.end(), -1.0));
  printState("state", s1.last);
  printCount("events so far");
  // Hold for 30 min: rejoins while the net should be quiet (scouting is on in the first 25 min).
  cnt = Count();
  int drops = 0, mgrChanges = 0, splitSecs = 0;
  {
    std::vector<uint8_t> a0(NN);
    std::vector<int> r0(NN);
    for (int i = 0; i < NN; i++) { a0[i] = g_apis[i]->addr(); r0[i] = g_apis[i]->role(); }
    int m0 = look(0).mgr;
    std::vector<bool> was(NN, false);
    for (int t = 0; t < 1800; t++) {
      runFor(1);
      State st = look(0);
      if (st.mgrs > 1) splitSecs++;
      if (st.mgr != m0) { mgrChanges++; m0 = st.mgr; }
      for (int i = 0; i < NN; i++) {
        int r = g_apis[i]->role();
        bool bad = (r != MEMBER && r != MANAGER) || g_apis[i]->addr() != a0[i];
        if (bad && !was[i]) drops++;
        was[i] = bad;
      }
    }
  }
  printf("-- next 30 min, nothing changes\n");
  printf("    boards dropped/rejoined %d, manager changes %d, seconds split %d\n", drops, mgrChanges, splitSecs);
  { State q = look(0); printf("R quiet drops=%d dup=%d noslot=%d notin=%d mgrs=%d\n", drops, q.dupAddr, q.noSlot, q.other, q.mgrs); }
  printState("state", look(0));
  printCount("events");
  if (sc == "cold" || sc == "coldsame") return 0;

  if (all || sc == "mgr") {
    printf("-- manager switched off\n");
    State st = look(0);
    if (st.mgr >= 0) {
      std::vector<uint8_t> a0(NN);
      for (int i = 0; i < NN; i++) a0[i] = g_apis[i]->addr();
      cnt = Count();
      alive[st.mgr] = false;
      powerAt[st.mgr] = -1;
      Settle s = settle(0, 30, 1200);
      int moved = 0;
      for (int i = 0; i < NN; i++) if (alive[i] && g_apis[i]->addr() != a0[i]) moved++;
      printf("    one net again after    %s, %d boards changed address\n", s.t < 0 ? "never (20 min)" : (std::to_string((int)s.t) + " s").c_str(), moved);
      printf("R mgr settle=%d moved=%d\n", (int)s.t, moved);
      printState("state", s.last);
      printCount("events");
    }
  }
  if (all || sc == "mgraway") {
    printf("-- manager out of range 5 min, then back\n");
    State st = look(0);
    if (st.mgr >= 0) {
      int m = st.mgr;
      cnt = Count();
      group[m] = 7;
      runFor(300);
      State away = look(0);
      printf("    while away: rest has %d manager(s), it is %s\n", away.mgrs, g_apis[m]->role() == MANAGER ? "manager alone" : "not manager");
      group[m] = 0;
      Settle s = settle(0, 30, 1200);
      printf("    one net again after    %s\n", s.t < 0 ? "never (20 min)" : (std::to_string((int)s.t) + " s").c_str());
      printf("R mgraway settle=%d\n", (int)s.t);
      printState("state", s.last);
      printCount("events");
    }
  }
  if (all || sc == "leave") {
    printf("-- a tenth of the boards (at least 2) go out of range 5 min together, then come back\n");
    State st = look(0);
    std::vector<int> cand;
    for (int i = 0; i < NN; i++) if (alive[i] && i != st.mgr && !g_xapis[i]->deputyRank()) cand.push_back(i);
    int k = std::max(2, NN / 10);
    if ((int)cand.size() >= k) {
      for (int j = 0; j < k; j++) { int x = j + (int)random(0, (long)cand.size() - j); std::swap(cand[j], cand[x]); }
      cnt = Count();
      for (int j = 0; j < k; j++) group[cand[j]] = 9;
      runFor(300);
      State away = look(9);
      printf("    away group: %d node(s), %d manager(s)\n", away.alive, away.mgrs);
      for (int j = 0; j < k; j++) group[cand[j]] = 0;
      Settle s = settle(0, 30, 1200);
      printf("    one net again after    %s (%.0f s with 2+ managers)\n", s.t < 0 ? "never (20 min)" : (std::to_string((int)s.t) + " s").c_str(), s.splitSec);
      printf("R leave settle=%d split=%.0f\n", (int)s.t, s.splitSec);
      printState("state", s.last);
      printCount("events");
    }
  }
  if (all || sc == "churn") {
    printf("-- churn 30 min: every minute one random board goes out of range for 1-6 min\n");
    cnt = Count();
    std::vector<int64_t> backAt(NN, 0);
    int splitS = 0, worstOut = 0;
    for (int t = 0; t < 1800; t++) {
      if (t % 60 == 0) {
        int i = (int)random(0, NN);
        if (alive[i] && group[i] == 0) { group[i] = 20 + i; backAt[i] = g_simTimeUs + (int64_t)random(60, 361) * 1000000; }
      }
      for (int i = 0; i < NN; i++) if (backAt[i] && g_simTimeUs >= backAt[i]) { group[i] = 0; backAt[i] = 0; }
      runFor(1);
      State st = look(0);
      if (st.mgrs > 1) splitS++;
      worstOut = std::max(worstOut, st.other);
    }
    for (int i = 0; i < NN; i++) group[i] = 0;
    Settle s = settle(0, 30, 1200);
    printf("    during churn: %d s with 2+ managers, up to %d in-range boards not on the net\n", splitS, worstOut);
    printf("    one net after churn    %s\n", s.t < 0 ? "never (20 min)" : (std::to_string((int)s.t) + " s").c_str());
    printf("R churn split=%d worstout=%d settle=%d\n", splitS, worstOut, (int)s.t);
    printState("state", s.last);
    printCount("events");
  }
  return 0;
}

// Stand-ins for modules not under test (as sim_main.cpp).
namespace voice { bool activeRecently() { return false; } }
namespace radio { bool rfIdWanted() { return false; } }
namespace pos { const char* distanceLabel(uint8_t) { return ""; } }
namespace apc { int8_t nowDbm() { return 2; } }
#include "../../../src/hopseq.h"
#include "../../../src/radio.h"
namespace hopseq {
bool setSkip(const uint8_t*, int64_t, int64_t, bool) { return true; }
bool txAllowed(int64_t) { return true; }  // no adaptive hop set in this sim
int skipCount(const uint8_t m[16]) { int n = 0; for (int c = 0; c < 127; c++) n += (m[c >> 3] >> (c & 7)) & 1; return n; }
}
namespace radio {
static ChanStat s_noStats[127];
const ChanStat* channelStats() { return s_noStats; }
void resetChannelStat(uint8_t) {}
bool scouting() { return scoutingNow(); }
float channelMHz(uint8_t c) { return 902.3f + 0.2f * c; }
}
bool orthMode() { return false; }
