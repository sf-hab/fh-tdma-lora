// Host test for PPS edge / NMEA second pairing (src/ppspair.h). Build and run from this folder:
//   g++ -std=gnu++17 -I ../../src test_ppspair.cpp -o ppt && ./ppt
#include "ppspair.h"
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
  printf("1. a new run: used from the second pairing that agrees\n");
  CHECK(!step(sec, utc), "used the first pairing");
  sec++;
  CHECK(step(sec, utc) && utc == sec, "second pairing: utc %lld want %lld", (long long)utc, (long long)sec);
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

  printf("4. a missed pulse (gap in the edges): the count says nothing, a new pairing is taken after 2\n");
  edgeUs += 1000000;  // one second without an edge
  sec++;
  sec++;
  CHECK(!step(sec, utc), "used the first pairing after a gap");
  sec++;
  CHECK(step(sec, utc) && utc == sec, "after the gap: utc %lld want %lld", (long long)(utc - T0), (long long)(sec - T0));

  printf("%s\n", fails ? "FAILED" : "ALL PASSED");
  return fails ? 1 : 0;
}
