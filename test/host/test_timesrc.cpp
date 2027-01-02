// Host test for the time source choice (timesrc.cpp, time mode auto) on one node:
// start with nothing heard, give way to a better source, take over when it goes
// quiet, GPS lock and the GPS handover. Build and run from this folder:
//   g++ -std=gnu++17 -I tb -I sim -I ../../include -I ../../src test_timesrc.cpp ../../src/timesrc.cpp ../../src/timebase.cpp ../../src/timing.cpp ../../src/packet.cpp -o tst && ./tst
#include "Arduino.h"
#include "../../src/settings.h"
#include "../../src/timebase.h"
#include "../../src/timesrc.h"
#include "../../src/packet.h"
#include <cstdio>
#include <cstdlib>

int64_t g_localUs = 0;
Settings g_settings;
uint32_t millis() { return (uint32_t)(g_localUs / 1000); }
long random(long a, long b) { return a + rand() % (b - a); }
static int restarts = 0;
#include "../../src/net.h"
#include "../../src/radio.h"
static net::Role g_role = net::Role::Member;
static int g_members = 2;
static int g_scoutStarts = 0;
namespace radio {
static uint32_t scoutLeftMs = 0;
void startScout(uint32_t ms) { g_scoutStarts++; scoutLeftMs = ms; }
bool scouting() { return scoutLeftMs > 0; }
}
namespace net {
Role role() { return g_role; }
int memberCount() { return g_members; }
static uint8_t g_chunks = 0;  // our net's size in map chunks (0 = not known)
uint8_t sizeChunks() { return g_chunks; }
uint32_t permId() { return 0x50000000; }
uint8_t myAddr() { return 1; }
static uint32_t g_ourNetId = 0;  // a node listed in our directory
bool onOurNet(uint32_t id) { return id && id == g_ourNetId; }
void restart() { restarts++; }
static int leaves = 0;
bool leaveForOtherNet() { leaves++; return true; }
const char* nodeLabel(uint8_t) { return "node"; }
}
namespace terminal {
void printAsync(const char* fmt, ...) {
  va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); printf("\n");
}
}

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static void run(int64_t us) {  // advance time, calling loop every 10 ms
  for (int64_t t = 0; t < us; t += 10000) {
    g_localUs += 10000;
    radio::scoutLeftMs = radio::scoutLeftMs > 10 ? radio::scoutLeftMs - 10 : 0;
    timesrc::loop();
  }
}
// chunks: the other net's size in map chunks; -1 = an older node's 21-byte beacon.
static void scoutBeacon(uint8_t kind, uint32_t id, int64_t remote, int chunks = 0) {
  uint8_t p[timesrc::PAYLOAD_LEN] = {0};
  putI64(p, remote);
  p[8] = kind;
  p[9] = (uint8_t)id; p[10] = (uint8_t)(id >> 8); p[11] = (uint8_t)(id >> 16); p[12] = (uint8_t)(id >> 24);
  p[21] = chunks > 0 ? (uint8_t)chunks : 0;
  timesrc::onScoutBeacon(9, p, chunks < 0 ? timesrc::PAYLOAD_LEN_OLD : sizeof(p), g_localUs);
}
static uint32_t pid(const uint8_t* p) { return p[9] | p[10] << 8 | p[11] << 16 | (uint32_t)p[12] << 24; }
// A beacon from source (kind, id) whose clock reads `remote` at our local time now.
static void beacon(uint8_t kind, uint32_t id, int64_t remote, int64_t delta = 0) {
  uint8_t p[timesrc::PAYLOAD_LEN] = {0};
  putI64(p, remote);
  p[8] = kind;
  p[9] = (uint8_t)id; p[10] = (uint8_t)(id >> 8); p[11] = (uint8_t)(id >> 16); p[12] = (uint8_t)(id >> 24);
  putI64(p + 13, delta);
  timesrc::onBeacon(7, p, sizeof(p), g_localUs);
}
static void pps(int64_t utc) { timebase::syncFromPps(utc, g_localUs); }

// gps.cpp is not built here: count the recount requests.
static int g_recounts = 0;
namespace gps { void recountPps() { g_recounts++; } }

int main() {
  srand(5);
  g_settings.timeMode = TimeMode::Auto;
  g_settings.listenSec = 20;
  g_localUs = 1000000;
  timebase::reset();
  timesrc::begin();

  printf("1. nothing heard: becomes the free-running source\n");
  run(10000000);
  CHECK(!timebase::synced(), "synced before the listen time");
  run(80000000);
  CHECK(!timebase::synced(), "free-running before listen + 5 epochs (96 s)");
  run(10000000);
  CHECK(timesrc::beaconing() && timebase::synced(), "not the source after 100 s");
  CHECK(timebase::quality() == timebase::Quality::Reference, "quality not reference");

  printf("2. a free-running source with a lower ID: gives way and follows it\n");
  const int64_t OTHER = 777000000;  // the other source's clock minus ours
  beacon(1, 0x10000000, g_localUs + OTHER);
  CHECK(!timesrc::beaconing(), "still beaconing after a better source");
  CHECK(timebase::source() == timebase::Src::Beacon, "not following");
  CHECK(restarts == 1, "no rejoin after the time step (%d)", restarts);
  for (int i = 0; i < 20; i++) { run(3840000); beacon(1, 0x10000000, g_localUs + OTHER); }
  int64_t err = timebase::nowUs() - (g_localUs + OTHER);
  CHECK(err < 100 && err > -100, "following error %lld us", (long long)err);
  CHECK(timebase::quality() == timebase::Quality::Locked, "not locked: %s", timebase::qualityName(timebase::quality()));

  printf("3. a worse source is ignored\n");
  beacon(1, 0x60000000, g_localUs + 5);
  CHECK(timebase::source() == timebase::Src::Beacon && restarts == 1, "switched to a worse source");

  printf("4. the source goes quiet: holds time, then takes over with the same time\n");
  run(30000000);
  CHECK(timebase::synced(), "lost sync during holdover");
  run(15000000);
  CHECK(timesrc::beaconing(), "didn't take over after 45 s");
  err = timebase::nowUs() - (g_localUs + OTHER);
  CHECK(err < 1000 && err > -1000, "time changed at takeover: %lld us", (long long)err);
  CHECK(restarts == 1, "rejoined at takeover");

  printf("5. back to following, then own GPS locks: GPS handover in two own-slot beacons\n");
  beacon(1, 0x10000000, timebase::nowUs());
  CHECK(timebase::source() == timebase::Src::Beacon, "not following again");
  const int64_t UTC = 1765000000LL * 1000000LL - g_localUs;  // UTC minus local
  for (int i = 0; i < 4; i++) { run(1000000); pps(g_localUs + UTC); beacon(1, 0x10000000, timebase::nowUs()); }
  CHECK(timesrc::handoverDue(), "no handover due after GPS lock");
  uint8_t p[timesrc::PAYLOAD_LEN];
  timesrc::buildPayload(p, true);
  CHECK(p[8] == 0, "handover beacon not GPS kind");
  int64_t delta = getI64(p + 13);
  int64_t want = (g_localUs + UTC) - timebase::nowUs();
  CHECK(delta - want < 1000 && delta - want > -1000, "handover offset %lld, want %lld", (long long)delta, (long long)want);
  timesrc::buildPayload(p, true);
  run(20000);
  CHECK(timebase::source() == timebase::Src::Pps, "not on GPS after the handover");
  CHECK(restarts == 2, "no rejoin after the handover (%d)", restarts);
  for (int i = 0; i < 10; i++) { run(1000000); pps(g_localUs + UTC); }
  err = timebase::nowUs() - (g_localUs + UTC);
  CHECK(err < 100 && err > -100, "GPS time error %lld us", (long long)err);
  CHECK(timesrc::beaconing(), "GPS node not beaconing");

  printf("6. a GPS source with a lower ID: stays on own GPS, stops beaconing\n");
  beacon(0, 0x10000000, timebase::nowUs());
  CHECK(!timesrc::beaconing() && timebase::source() == timebase::Src::Pps, "GPS ranking wrong");
  beacon(1, 0x00000001, timebase::nowUs() + 99999);  // a free-running one never wins over GPS
  CHECK(timebase::source() == timebase::Src::Pps && restarts == 2, "followed a free-running source");

  printf("7. GPS gone for good: keeps its time as the free-running source\n");
  run(130000000);
  CHECK(timesrc::beaconing() && timebase::source() == timebase::Src::Self, "not a free-running source after GPS loss");

  printf("8. the free-running source gets its own GPS: hands the net over in its time beacons\n");
  // Back to free-running: no PPS for a while, then a fresh fix.
  CHECK(timebase::source() == timebase::Src::Self, "not free-running before scenario 8");
  {
    int r0 = restarts;
    const int64_t UTC2 = UTC + 123456789;  // UTC minus local, far from our net time
    for (int i = 0; i < 4; i++) { run(1000000); pps(g_localUs + UTC2); }
    CHECK(timebase::source() == timebase::Src::Self, "switched to GPS without a handover");
    CHECK(timesrc::beaconing(), "source stopped beaconing during the handover");
    int hb = 0;
    for (int i = 0; i < 6 && timebase::source() != timebase::Src::Pps; i++) {
      timesrc::buildPayload(p, false);  // a sync-slot time beacon
      if (p[8] == 0 && getI64(p + 13) != 0) {
        hb++;
        int64_t d = getI64(p + 13), w = (g_localUs + UTC2) - timebase::nowUs();
        CHECK(d - w < 1000 && d - w > -1000, "source handover offset %lld, want %lld", (long long)d, (long long)w);
      }
      run(1000000); pps(g_localUs + UTC2);
    }
    CHECK(hb == 4, "source sent %d handover beacons, want 4", hb);
    CHECK(timebase::source() == timebase::Src::Pps && restarts == r0 + 1, "source not on GPS after its handover");
    for (int i = 0; i < 5; i++) { run(1000000); pps(g_localUs + UTC2); }
    int64_t e = timebase::nowUs() - (g_localUs + UTC2);
    CHECK(e < 100 && e > -100, "GPS time error after source handover %lld us", (long long)e);
  }

  printf("9. free-running source hears another node's handover: passes it on, then follows\n");
  timebase::reset();
  timesrc::begin();
  g_settings.powerSave = true;  // PPS ignored from here on: no own GPS
  run(100000000);
  CHECK(timebase::source() == timebase::Src::Self, "not free-running before scenario 9");
  {
    int r0 = restarts;
    const int64_t D = 55500000;  // the other node's UTC minus our net time
    beacon(0, 0x70000000, timebase::nowUs(), D);  // its handover beacon (worse ID, still GPS)
    CHECK(timebase::source() == timebase::Src::Self && restarts == r0, "stepped before passing the handover on");
    int rb = 0;
    for (int i = 0; i < 5 && timebase::source() == timebase::Src::Self; i++) {
      timesrc::buildPayload(p, false);
      uint32_t id = p[9] | p[10] << 8 | p[11] << 16 | (uint32_t)p[12] << 24;
      if (p[8] == 0 && id == 0x70000000) {
        rb++;
        int64_t d = getI64(p + 13);
        CHECK(d - D < 1000 && d - D > -1000, "relayed offset %lld, want %lld", (long long)d, (long long)D);
      }
      run(20000);
    }
    CHECK(rb == 3, "relayed %d handover beacons, want 3", rb);
    CHECK(timebase::source() == timebase::Src::Beacon && restarts == r0 + 1, "not following the GPS node after the relay");
  }
  g_settings.powerSave = false;

  printf("10. GPS fix at start: listens first, joins a free-running net and hands it over\n");
  timebase::reset();
  timesrc::begin();
  {
    const int64_t UTC3 = UTC + 987654321;
    for (int i = 0; i < 5; i++) { run(1000000); pps(g_localUs + UTC3); }
    CHECK(timebase::source() == timebase::Src::None, "went on GPS before the listen time");
    beacon(1, 0x10000000, g_localUs + 4242424242LL);  // a free-running net is running
    CHECK(timebase::source() == timebase::Src::Beacon, "didn't join the running net");
    for (int i = 0; i < 3; i++) { run(1000000); pps(g_localUs + UTC3); beacon(1, 0x10000000, timebase::nowUs()); }
    CHECK(timesrc::handoverDue(), "no handover after joining with a GPS fix");
  }
  timebase::reset();
  timesrc::begin();
  {
    const int64_t UTC4 = UTC + 31415926;
    for (int i = 0; i < 25; i++) { run(1000000); pps(g_localUs + UTC4); }
    CHECK(timebase::source() == timebase::Src::Pps, "no GPS time after the listen time with nothing heard");
  }

  printf("11. two free-running nets: a member scouts, finds a better source, moves its net there\n");
  timebase::reset();
  timesrc::begin();
  g_settings.powerSave = true;  // no own GPS from here on
  g_settings.hop = true;
  g_role = net::Role::Member;
  {
    const int64_t OURS = 1000000000;   // our net's source clock minus local
    const int64_t THEIRS = 3333333333LL; // the other net's
    beacon(1, 0x40000000, g_localUs + OURS);
    CHECK(timebase::source() == timebase::Src::Beacon, "not following our source");
    int s0 = g_scoutStarts;
    for (int i = 0; i < 60 && g_scoutStarts == s0; i++) { run(3840000); beacon(1, 0x40000000, g_localUs + OURS); }
    CHECK(g_scoutStarts == s0 + 1, "member never scouted");
    int r0 = restarts;
    scoutBeacon(1, 0x60000000, g_localUs + THEIRS);  // worse ID: ignored
    CHECK(!timesrc::handoverDue(), "announced a worse net");
    scoutBeacon(1, 0x40000000, g_localUs + OURS);    // our own source: ignored
    CHECK(!timesrc::handoverDue(), "announced our own source");
    scoutBeacon(1, 0x30000000, g_localUs + THEIRS);  // better: announce it
    CHECK(timesrc::handoverDue(), "no announcement after finding a better net");
    uint8_t q[timesrc::PAYLOAD_LEN];
    int an = 0;
    for (int i = 0; i < 5 && timesrc::handoverDue(); i++) {
      timesrc::buildPayload(q, true);
      if (q[8] == 1 && pid(q) == 0x30000000) {
        an++;
        int64_t d = getI64(q + 13), w = THEIRS - OURS;
        CHECK(d - w < 1000 && d - w > -1000, "announced offset %lld, want %lld", (long long)d, (long long)w);
      }
      run(20000);
    }
    CHECK(an == 3, "%d announcements, want 3", an);
    run(20000);
    CHECK(timebase::source() == timebase::Src::Beacon && restarts == r0 + 1, "didn't step to the other net");
    int64_t e = timebase::nowUs() - (g_localUs + THEIRS);
    CHECK(e < 2000 && e > -2000, "time after joining the other net off by %lld us", (long long)e);
  }

  printf("12. free-running source on its own scouts, finds a better net, passes it on, joins it\n");
  timebase::reset();
  timesrc::begin();
  g_role = net::Role::Manager;
  g_members = 0;
  run(100000000);
  CHECK(timebase::source() == timebase::Src::Self, "not free-running before scenario 12");
  {
    int s0 = g_scoutStarts;
    run(130000000);
    CHECK(g_scoutStarts > s0, "lone manager never scouted");
    int r0 = restarts;
    const int64_t THEIRS = 777777777;
    scoutBeacon(0, 0x70000000, g_localUs + THEIRS);  // a GPS net: better whatever the ID
    int rb = 0;
    for (int i = 0; i < 5 && timebase::source() == timebase::Src::Self; i++) {
      timesrc::buildPayload(p, false);
      if (p[8] == 0 && pid(p) == 0x70000000) rb++;
      run(20000);
    }
    CHECK(rb == 3, "passed on %d times, want 3", rb);
    CHECK(timebase::source() == timebase::Src::Beacon && restarts == r0 + 1, "didn't join the GPS net");
  }

  printf("13. free-running source hears a member announce a better free-running net: passes it on\n");
  timebase::reset();
  timesrc::begin();
  g_members = 3;
  run(100000000);
  {
    int r0 = restarts;
    beacon(1, 0x20000000, timebase::nowUs(), 9999999);  // announcement in a member's slot
    int rb = 0;
    for (int i = 0; i < 5 && timebase::source() == timebase::Src::Self; i++) {
      timesrc::buildPayload(p, false);
      if (p[8] == 1 && pid(p) == 0x20000000) rb++;
      run(20000);
    }
    CHECK(rb == 3 && timebase::source() == timebase::Src::Beacon && restarts == r0 + 1, "announcement not passed on (%d)", rb);
  }
  g_settings.powerSave = false;
  g_role = net::Role::Member;

  printf("14. two GPS nodes 3 s apart (one without the leap-second count): the one ahead corrects\n");
  timebase::reset();
  timesrc::begin();
  {
    const int64_t UTC5 = UTC + 50000000;  // true UTC minus local
    const int64_t AHEAD = 3000000;        // our GPS reports 3 s late... ahead
    for (int i = 0; i < 25; i++) { run(1000000); pps(g_localUs + UTC5 + AHEAD); }
    CHECK(timebase::source() == timebase::Src::Pps, "not on GPS before scenario 14");
    int r0 = restarts;
    beacon(0, 0x70000000, g_localUs + UTC5 + AHEAD + 7000000);  // 7 s ahead of us: not ours to fix
    CHECK(timebase::gpsSecondsFix() == 0 && restarts == r0, "corrected for a source that is ahead");
    for (int i = 0; i < 25; i++) { run(1000000); pps(g_localUs + UTC5 + AHEAD); }  // past the 20 s rate limit
    beacon(0, 0x70000000, g_localUs + UTC5);                     // a GPS 3 s earlier: we are ahead
    CHECK(timebase::gpsSecondsFix() == 3 && restarts == r0 + 1, "no 3 s correction (fix %d)", timebase::gpsSecondsFix());
    for (int i = 0; i < 5; i++) { run(1000000); pps(g_localUs + UTC5 + AHEAD); }
    int64_t e = timebase::nowUs() - (g_localUs + UTC5);
    CHECK(e < 1000 && e > -1000, "time after the seconds fix off by %lld us", (long long)e);
    // Later our GPS gets the leap-second count and jumps back by itself.
    for (int i = 0; i < 5; i++) { run(1000000); pps(g_localUs + UTC5); }
    CHECK(timebase::gpsSecondsFix() == 0, "fix not dropped after the GPS jumped back (%d)", timebase::gpsSecondsFix());
    e = timebase::nowUs() - (g_localUs + UTC5);
    CHECK(e < 1000 && e > -1000, "time after the GPS jumped back off by %lld us", (long long)e);
    CHECK(restarts == r0 + 1, "rejoined when the GPS jumped back");
  }

  printf("15. member of a GPS net scouts, finds a GPS 2 s earlier: announces it\n");
  timebase::reset();
  timesrc::begin();
  g_settings.powerSave = true;
  g_role = net::Role::Member;
  {
    const int64_t SRC = UTC + 2000000;
    beacon(0, 0x10000000, g_localUs + SRC);
    CHECK(timebase::source() == timebase::Src::Beacon, "not following the GPS source");
    int s0 = g_scoutStarts;
    for (int i = 0; i < 60 && g_scoutStarts == s0; i++) { run(3840000); beacon(0, 0x10000000, g_localUs + SRC); }
    CHECK(g_scoutStarts == s0 + 1, "GPS-net member never scouted");
    scoutBeacon(0, 0x70000000, g_localUs + SRC + 2000000);   // later GPS: ignored
    CHECK(!timesrc::handoverDue(), "announced a GPS that is ahead");
    scoutBeacon(0, 0x70000000, g_localUs + SRC - 2000000);   // 2 s earlier: announce
    CHECK(timesrc::handoverDue(), "didn't announce the earlier GPS");
  }
  g_settings.powerSave = false;

  printf("16. noisy GPS line: a lost NMEA sentence every few seconds keeps the PPS steady\n");
  timebase::reset();
  timesrc::begin();
  {
    const int64_t U = UTC + 70000000;
    bool alwaysFresh = true;
    for (int i = 0; i < 60; i++) {
      run(1000000);
      if (i % 3 != 2) pps(g_localUs + U);  // every third pairing lost
      if (i > 5 && !timebase::ppsFresh()) alwaysFresh = false;
    }
    CHECK(alwaysFresh, "PPS not steady with lost NMEA sentences");
    CHECK(timebase::source() == timebase::Src::Pps, "not on GPS with a noisy line");
  }

  printf("17. following a GPS net, own GPS locks: takes it over only if it agrees\n");
  for (int c = 0; c < 3; c++) {
    const int64_t NET = UTC + 55500000;                     // the net's GPS time minus local
    const int64_t OFF[3] = {0, -3000000, 3000000};           // ours: same, 3 s behind, 3 s ahead
    timebase::reset();
    timesrc::begin();
    run(7000000);  // the last test's PPS goes stale
    beacon(0, 0x10000000, g_localUs + NET);
    CHECK(timebase::source() == timebase::Src::Beacon, "case %d: didn't follow the GPS net", c);
    int r0 = restarts;
    for (int i = 0; i < 12; i++) { run(1000000); pps(g_localUs + NET + OFF[c]); beacon(0, 0x10000000, timebase::nowUs()); }
    int64_t err = timebase::nowUs() - (g_localUs + NET);
    if (c == 1) CHECK(timebase::source() == timebase::Src::Beacon, "case 1: left the net for a GPS 3 s behind");
    else CHECK(timebase::source() == timebase::Src::Pps, "case %d: not on own GPS", c);
    CHECK(restarts == r0, "case %d: rejoined (%d restarts)", c, restarts - r0);
    CHECK(err < 5000 && err > -5000, "case %d: off the net's time by %lld us", c, (long long)err);
  }

  printf("18. a no-GPS follower loses its GPS source: holds, ignores free-running, takes the next GPS\n");
  timebase::reset();
  timesrc::begin();
  g_settings.powerSave = true;  // no own GPS
  {
    const int64_t NET = UTC + 7700000;
    beacon(0, 0x10000000, g_localUs + NET);
    run(70000000);  // source quiet 70 s
    CHECK(!timesrc::beaconing() && timebase::source() == timebase::Src::Beacon, "went free-running 70 s after losing a GPS source");
    beacon(1, 0x00000001, timebase::nowUs() + 1234567);
    CHECK(timebase::source() == timebase::Src::Beacon && timebase::nowUs() - (g_localUs + NET) < 5000, "followed a free-running source");
    int r0 = restarts;
    beacon(0, 0x30000000, timebase::nowUs());  // another GPS node took over the beacons
    for (int i = 0; i < 5; i++) { run(1000000); beacon(0, 0x30000000, timebase::nowUs()); }
    CHECK(restarts == r0, "rejoined when the next GPS source took over");
    run(30000000);
    CHECK(!timesrc::beaconing(), "lost the new GPS source too early");
  }
  g_settings.powerSave = false;

  printf("19. another GPS 1 s apart (a pairing slip on one board): recounts its own seconds, then the lower ID wins\n");
  timebase::reset();
  timesrc::begin();
  {
    const int64_t U = UTC + 99000000;
    run(7000000);
    for (int i = 0; i < 25; i++) { run(1000000); pps(g_localUs + U); }
    CHECK(timebase::source() == timebase::Src::Pps, "not on own GPS");
    int f0 = timebase::gpsSecondsFix(), r0 = restarts, c0 = g_recounts;
    const int64_t OURS = timebase::nowUs() - g_localUs;  // our time minus local (any seconds fix from before)
    // A worse source 1 s off: it comes to us.
    for (int i = 0; i < 10; i++) { run(1000000); pps(g_localUs + U); beacon(0, 0x70000000, g_localUs + OURS - 1000000); }
    CHECK(timebase::source() == timebase::Src::Pps && restarts == r0, "followed a worse GPS 1 s off");
    CHECK(g_recounts == c0 + 1, "didn't count its own PPS seconds again first (%d)", g_recounts - c0);
    // A better one 1 s off: follow its beacons, keep this GPS's seconds as they are.
    for (int i = 0; i < 30; i++) { run(1000000); pps(g_localUs + U); beacon(0, 0x01000000, g_localUs + OURS - 1000000); }
    CHECK(timebase::gpsSecondsFix() == f0, "took 1 s off for another GPS (fix %d)", timebase::gpsSecondsFix());
    CHECK(timebase::source() == timebase::Src::Beacon && restarts == r0 + 1, "didn't follow the better GPS 1 s off once (%d)",
          restarts - r0);
    int64_t e = timebase::nowUs() - (g_localUs + OURS - 1000000);
    CHECK(e < 1000 && e > -1000, "not on the better GPS's time: %lld us", (long long)e);
  }

  printf("20. rejoin: a GPS node on a net of its own drops it and joins the net it hears\n");
  {
    const int64_t U = UTC + 99000000;  // still on its own GPS from test 19
    timesrc::rejoin();
    CHECK(timebase::source() == timebase::Src::None, "rejoin kept the old time");
    for (int i = 0; i < 40; i++) { run(1000000); pps(g_localUs + U); }
    CHECK(timebase::source() == timebase::Src::None, "took own GPS during the long listen");
    beacon(0, 0x01000000, g_localUs + U - 1000000);  // the main net, 1 s behind this GPS
    for (int i = 0; i < 20; i++) { run(1000000); pps(g_localUs + U); beacon(0, 0x01000000, timebase::nowUs()); }
    CHECK(timebase::source() == timebase::Src::Beacon, "didn't stay on the net it heard");
  }

  printf("21. a scout hears a better source with the same time on another net: the node leaves for it\n");
  {
    // Following 0x01000000 (GPS) from test 20.
    int l0 = net::leaves;
    scoutBeacon(0, 0x01000000, timebase::nowUs());  // our own source
    scoutBeacon(0, 0x02000000, timebase::nowUs());  // same time, worse ID
    CHECK(net::leaves == l0, "left for our own or a worse source");
    scoutBeacon(1, 0x00100000, timebase::nowUs());  // same time, free-running: worse than GPS
    CHECK(net::leaves == l0, "left a GPS net for a free-running one");
    scoutBeacon(0, 0x00800000, timebase::nowUs());  // same time, better ID
    CHECK(net::leaves == l0 + 1, "didn't leave for a better source on the same time");
    net::g_ourNetId = 0x00400000;  // a better source, but listed in our own directory
    scoutBeacon(0, 0x00400000, timebase::nowUs());
    CHECK(net::leaves == l0 + 1, "left for a board already on our net");
    net::g_ourNetId = 0;
    CHECK(timebase::source() == timebase::Src::Beacon, "leaving the net dropped the time");
  }

  printf("21b. same time, nets of different size: the bigger net wins, whatever the ID or time kind\n");
  {
    int l0 = net::leaves;
    net::g_chunks = 25;  // a net of about 100
    scoutBeacon(0, 0x00000100, timebase::nowUs(), 1);   // a lone GPS board with a much lower ID
    CHECK(net::leaves == l0, "a member of a big net left for a lone board");
    scoutBeacon(1, 0x00000100, timebase::nowUs(), 30);  // a bigger free-running net: it wins
    CHECK(net::leaves == l0 + 1, "didn't leave for a bigger net on the same time");
    net::g_chunks = 1;
    scoutBeacon(0, 0x7F000000, timebase::nowUs(), 25);  // small net hears a big one with a worse ID
    CHECK(net::leaves == l0 + 2, "small net didn't leave for the big one");
    scoutBeacon(0, 0x00000100, timebase::nowUs(), -1);  // an older node: size unknown, the ID decides
    CHECK(net::leaves == l0 + 3, "older node's beacon not taken by ID");
    net::g_chunks = 0;
  }

  printf("22. a big GPS net costs little: its source never scouts, a quiet GPS member at most every 10 min\n");
  timebase::reset();
  timesrc::begin();
  const int64_t U2 = UTC + 50000000;
  g_role = net::Role::Member;
  g_members = 7;
  int sc0 = g_scoutStarts;
  for (int i = 0; i < 26 * 60; i++) { run(1000000); pps(g_localUs + U2); }  // past the first 25 min on GPS
  CHECK(timebase::source() == timebase::Src::Pps && timesrc::beaconing(), "not the GPS source of the net");
  CHECK(g_scoutStarts == sc0, "the source of a big net scouted (%d)", g_scoutStarts - sc0);
  // A better GPS of the same net (the home net's source): this node goes quiet.
  auto homeTick = [&](int sec, uint32_t src) {
    for (int i = 0; i < sec; i++) {
      run(1000000);
      pps(g_localUs + U2);
      if (src && i % 4 == 0) beacon(0, src, timebase::nowUs());
    }
  };
  sc0 = g_scoutStarts;
  homeTick(9 * 60, 0x08000000);
  CHECK(!timesrc::beaconing(), "still beaconing next to a better GPS");
  CHECK(g_scoutStarts - sc0 <= 1, "quiet member of a big GPS net scouted %d times in 9 min", g_scoutStarts - sc0);
  {
    int l0 = net::leaves;
    scoutBeacon(0, 0x08000000, timebase::nowUs());  // our net's own source
    scoutBeacon(0, 0x09000000, timebase::nowUs());  // another net, worse source
    CHECK(net::leaves == l0, "quiet GPS member left for its own or a worse source");
    scoutBeacon(0, 0x04000000, timebase::nowUs());  // another net on the same time, better source
    CHECK(net::leaves == l0 + 1, "quiet GPS member didn't leave for a better net on the same time");
  }

  printf("23. two GPS portables on a net of their own: both scout every few minutes and leave for the home net\n");
  {
    // This node is the quiet one; the other portable (0x08000000) sends the time.
    g_members = 1;
    sc0 = g_scoutStarts;
    homeTick(150, 0x08000000);
    CHECK(g_scoutStarts > sc0, "quiet portable didn't scout within 2.5 min of its net shrinking");
    sc0 = g_scoutStarts;
    homeTick(5 * 60 + 10, 0x08000000);
    CHECK(g_scoutStarts > sc0, "quiet portable didn't scout again within 5 min");
    // Now this node is the portable net's source: the other one has a worse ID.
    // It stays quiet 75-105 s after last hearing the better GPS source.
    homeTick(110, 0);
    CHECK(timesrc::beaconing(), "not beaconing after the better GPS went quiet");
    sc0 = g_scoutStarts;
    homeTick(5 * 60 + 10, 0);
    CHECK(g_scoutStarts > sc0, "the source of a two-board net never scouted");
    int l0 = net::leaves;
    scoutBeacon(0, 0x60000000, timebase::nowUs());  // the home net, worse source: stay, the home net comes to us
    CHECK(net::leaves == l0, "portable source left for a worse net");
    scoutBeacon(0, 0x04000000, timebase::nowUs());
    CHECK(net::leaves == l0 + 1, "portable source didn't leave for a better net on the same time");
    // A manager with a member never scouts: its members would lose the beacons.
    g_role = net::Role::Manager;
    sc0 = g_scoutStarts;
    homeTick(6 * 60, 0);
    CHECK(g_scoutStarts == sc0, "a manager with a member scouted");
    g_role = net::Role::Member;
    g_members = 2;
  }

  printf("24. on own GPS, the GPS time jumps 1 s (odd PPS readings in a row): the node rejoins the net\n");
  timebase::reset();
  timesrc::begin();
  {
    const int64_t U = UTC + 200000000;
    for (int i = 0; i < 40; i++) { run(1000000); pps(g_localUs + U); }
    CHECK(timebase::source() == timebase::Src::Pps, "not on own GPS");
    int r0 = restarts;
    for (int i = 0; i < 3; i++) { run(1000000); pps(g_localUs + U); }
    CHECK(restarts == r0, "rejoined with steady GPS time");
    for (int i = 0; i < 6; i++) { run(1000000); pps(g_localUs + U - 1000000); }  // past the outlier limit
    CHECK(restarts == r0 + 1, "no rejoin after the GPS time jumped (%d)", restarts - r0);
  }

  printf("%s\n", fails ? "FAILED" : "ALL PASSED");
  return fails ? 1 : 0;
}
