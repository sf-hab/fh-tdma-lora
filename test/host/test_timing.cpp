// Host test for the slot timing statistics (src/timing.cpp): bin edges, margins,
// and that the clock discipline (timebase.cpp) records its sync errors there.
// Build and run from this folder:
//   g++ -std=gnu++17 -I tb -I sim -I ../../include -I ../../src test_timing.cpp ../../src/timebase.cpp ../../src/timing.cpp -o tmt && ./tmt
#include "Arduino.h"
#include "../../src/settings.h"
#include "../../src/timebase.h"
#include "../../src/timing.h"
#include <cstdio>
#include <cstdlib>

int64_t g_localUs = 0;
Settings g_settings;
uint32_t millis() { return (uint32_t)(g_localUs / 1000); }

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

int main() {
  // Bins: 13 below zero, 13 at or above, mirrored edges.
  CHECK(timing::binOf(0) == 13, "0 -> %d", timing::binOf(0));
  CHECK(timing::binOf(9) == 13, "9 -> %d", timing::binOf(9));
  CHECK(timing::binOf(10) == 14, "10 -> %d", timing::binOf(10));
  CHECK(timing::binOf(2499) == 22, "2499 -> %d", timing::binOf(2499));
  CHECK(timing::binOf(2500) == 23, "2500 -> %d", timing::binOf(2500));
  CHECK(timing::binOf(99999) == 25, "99999 -> %d", timing::binOf(99999));
  CHECK(timing::binOf(-1) == 12, "-1 -> %d", timing::binOf(-1));
  CHECK(timing::binOf(-10) == 11, "-10 -> %d", timing::binOf(-10));
  CHECK(timing::binOf(-2500) == 2, "-2500 -> %d", timing::binOf(-2500));
  CHECK(timing::binOf(INT32_MIN) == 0, "min -> %d", timing::binOf(INT32_MIN));
  for (int b = 0; b < timing::BINS; b++) {
    int32_t lo = timing::binLowAbs(b);
    int32_t v = b >= 13 ? lo : -(lo ? lo : 1);
    CHECK(timing::binOf(v) == b, "edge of bin %d (%ld) -> %d", b, (long)v, timing::binOf(v));
  }

  timing::reset();
  timing::add(timing::TxStart, 40);
  timing::add(timing::TxStart, -3);
  timing::add(timing::TxStart, 1200);
  const timing::HistData& h = timing::hist(timing::TxStart);
  CHECK(h.n == 3 && h.min == -3 && h.max == 1200 && h.sum == 1237 && h.ivMaxAbs == 1200, "hist n %u min %d max %d", h.n, h.min, h.max);
  timing::margin(timing::RxTail, 9000);
  timing::margin(timing::RxTail, 1000);
  timing::margin(timing::RxTail, -50);
  const timing::MarginData& m = timing::marginData(timing::RxTail);
  CHECK(m.n == 3 && m.min == -50 && m.below0 == 1 && m.belowHalfG == 1, "margin n %u min %d below0 %u halfG %u", m.n, m.min,
        m.below0, m.belowHalfG);
  timing::HistData hs[timing::HIST_COUNT];
  timing::MarginData ms[timing::MARGIN_COUNT];
  uint32_t cs[timing::COUNT_COUNT];
  timing::snapshot(hs, ms, cs, true);
  CHECK(timing::hist(timing::TxStart).ivMaxAbs == 0 && timing::hist(timing::TxStart).max == 1200, "new interval keeps totals");

  // Clock discipline: PPS with +-8 us jitter on a 23 ppm crystal; one 40 ms glitch.
  timing::reset();
  g_settings.timeMode = TimeMode::Gps;
  timebase::reset();
  srand(5);
  const int64_t UTC0 = 1764000000LL * 1000000LL;
  for (int64_t s = 0; s <= 600; s++) {
    int64_t t = s * 1000000;
    g_localUs = 5000000 + t + t * 23 / 1000000;
    int64_t jitter = rand() % 17 - 8;
    if (s == 400) timebase::syncFromPps(UTC0 + t + 40000, g_localUs);
    else timebase::syncFromPps(UTC0 + t, g_localUs + jitter);
  }
  const timing::HistData& sp = timing::hist(timing::SyncPps);
  CHECK(sp.n == 599, "PPS syncs recorded %u (want 599: not the first, not the glitch)", sp.n);
  CHECK(timing::counter(timing::SyncOutliers) == 1, "outliers %u", timing::counter(timing::SyncOutliers));
  printf("PPS sync error (simulated, 23 ppm crystal, +-8 us jitter): n %u, min %d, max %d us\n", sp.n, sp.min, sp.max);
  CHECK(sp.max < 1000 && sp.min > -1000, "sync error too big");
  printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
  return fails ? 1 : 0;
}
