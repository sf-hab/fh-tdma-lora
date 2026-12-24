// Host test for PPS edge / NMEA second pairing (src/ppspair.h). Build and run from this folder:
//   g++ -std=gnu++17 -I ../../src test_ppspair.cpp -o ppt && ./ppt
#include "ppspair.h"
#include "nmeaburst.h"
#include <cstdio>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static const int64_t T0 = 1797979000;  // UTC second of the first edge
static PpsPair p;
static uint32_t cnt = 0;
static int64_t edgeUs = 5000000;
// One second: an edge; then the RMC for second `nmea` is parsed (late = after the next edge).
static bool step(int64_t nmea, int64_t& utc) { cnt++; edgeUs += 1000000; return p.pair(nmea, cnt, edgeUs, utc); }

int main() {
  int64_t utc = 0, sec = T0;
  printf("1. a new run: used once %d pairings in a row agree\n", PpsPair::RUN_NEW);
  for (int i = 1; i < PpsPair::RUN_NEW; i++) { CHECK(!step(sec, utc), "used pairing %d", i); sec++; }
  CHECK(step(sec, utc) && utc == sec, "pairing %d: utc %lld want %lld", PpsPair::RUN_NEW, (long long)utc, (long long)sec);
  for (int i = 0; i < 20; i++) { sec++; CHECK(step(sec, utc) && utc == sec, "steady run wrong at %d", i); }

  printf("2. RMC parsed late (after the next edge) for 20 s in a row: the edge count keeps the second right\n");
  for (int i = 0; i < 20; i++) {
    sec++;
    CHECK(step(sec - 1, utc) && utc == sec, "late read %d: utc %lld want %lld", i, (long long)(utc - T0), (long long)(sec - T0));
  }
  for (int i = 0; i < 5; i++) { sec++; CHECK(step(sec, utc) && utc == sec, "back to on time %d", i); }
  CHECK(p.slips == 1, "slips %u, want 1", p.slips);

  printf("3. the GPS gets its leap-second count (jumps back 3 s): taken after %d agreeing pairings\n", PpsPair::RUN_CHANGE);
  int used = 0;
  for (int i = 0; i < 40; i++) {
    sec++;
    step(sec - 3, utc);
    if (utc == sec - 3) used++;
  }
  CHECK(used == 40 - PpsPair::RUN_CHANGE + 1, "new offset used %d times, want %d", used, 40 - PpsPair::RUN_CHANGE + 1);
  sec -= 3;

  printf("4. a missed pulse (gap in the edges): the count says nothing, a new pairing is taken after %d\n", PpsPair::RUN_NEW);
  edgeUs += 1000000;  // one second without an edge
  sec++;
  sec++;
  for (int i = 1; i < PpsPair::RUN_NEW; i++) { CHECK(!step(sec, utc), "used pairing %d after a gap", i); sec++; }
  CHECK(step(sec, utc) && utc == sec, "after the gap: utc %lld want %lld", (long long)(utc - T0), (long long)(sec - T0));

  printf("5. restart (the net says this GPS is 1 s off): a wrong count from the start is set again\n");
  {
    PpsPair q;
    uint32_t c = 0;
    int64_t e = 1000000, s2 = T0, u = 0;
    // A start with RMC read late every time: the count starts 1 s behind, and stays so.
    for (int i = 0; i < 10; i++) { c++; e += 1000000; s2++; q.pair(s2 - 1, c, e, u); }
    CHECK(u == s2 - 1 && q.slips == 0, "late start not 1 s behind (%lld)", (long long)(u - s2));
    q.restart();
    int ok = 0;
    for (int i = 0; i < 10; i++) { c++; e += 1000000; s2++; if (q.pair(s2, c, e, u) && u == s2) ok++; }
    CHECK(ok == 10 - PpsPair::RUN_NEW + 1, "after restart right %d times, want %d", ok, 10 - PpsPair::RUN_NEW + 1);
  }

  printf("6. NMEA bursts: RMC sent last in a long burst, read after the next edge, belongs to the burst's edge\n");
  {
    NmeaBurst b;
    uint32_t cnt2 = 0, bc = 0;
    int64_t t = 10000000, edge = -1, be = 0;
    int wrong = 0, fell = 0;
    for (int sec2 = 0; sec2 < 20; sec2++) {
      cnt2++;
      edge = t;  // PPS edge at the top of the second
      // The burst: 40 ms later, 900 bytes read in batches every 20 ms (0.94 s),
      // RMC complete at its end, which is after the next edge.
      int64_t r = edge + 40000;
      uint32_t left = 900;
      while (left) {
        uint32_t n = left < 19 ? left : 19;
        uint32_t c = cnt2;
        int64_t le = edge;
        if (r >= edge + 1000000) { c = cnt2 + 1; le = edge + 1000000; }  // the next edge has come
        b.onRead(r, n, c, le);
        left -= n;
        r += 20000;
      }
      if (!b.edgeFor(r, bc, be)) fell++;
      else if (bc != cnt2 || be != edge) wrong++;
      t += 1000000;
    }
    CHECK(!fell && !wrong, "RMC late in its burst: fell back %d, wrong edge %d", fell, wrong);
    // A slow main loop: one read 200 ms after the last, with 30 bytes (31 ms of line
    // time): the line was idle most of that time, a new burst.
    NmeaBurst s3;
    s3.onRead(1000000, 10, 1, 900000);
    s3.onRead(1200000, 30, 2, 1150000);
    CHECK(s3.edgeFor(1210000, bc, be) && bc == 2, "slow loop: burst start missed");
    // Bytes back to back (the GPS sends more than 9600 baud allows): no burst
    // start after the first, so after 1.5 s it falls back.
    NmeaBurst s4;
    for (int64_t r2 = 0; r2 < 3000000; r2 += 20000) s4.onRead(r2, 19, 1 + (uint32_t)(r2 / 1000000), (r2 / 1000000) * 1000000);
    CHECK(!s4.edgeFor(3000000, bc, be), "no pause at all, still gave an edge");
    CHECK(s4.crossings >= 2, "back-to-back bytes over PPS edges: %u crossings counted", (unsigned)s4.crossings);
    // A burst of 700 ms after each edge, idle before the next: no crossings,
    // burst length measured.
    NmeaBurst s5;
    for (int sec = 1; sec <= 4; sec++)
      for (int64_t r2 = 50000; r2 <= 750000; r2 += 50000) s5.onRead(sec * 1000000LL + r2, 48, (uint32_t)sec, sec * 1000000LL);
    CHECK(s5.crossings == 0, "bursts clear of the edges: %u crossings", (unsigned)s5.crossings);
    CHECK(s5.lenUs == 700000 && s5.maxLenUs == 700000, "burst length %lld us", (long long)s5.lenUs);
  }

  printf("%s\n", fails ? "FAILED" : "ALL PASSED");
  return fails ? 1 : 0;
}
