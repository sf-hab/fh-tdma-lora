#include "timing.h"
#include "config.h"
#include "plat.h"

namespace timing {

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static HistData s_hist[HIST_COUNT];
static MarginData s_margin[MARGIN_COUNT];
static uint32_t s_count[COUNT_COUNT];

// Lower edges of the bins, in microseconds of |value|. The guard budget lives at
// 1-2.5 ms (G/2 = 2.5 ms), so the bins are finer there.
static const int32_t EDGE[13] = {0, 10, 20, 50, 100, 200, 500, 1000, 1500, 2000, 2500, 5000, 10000};
static const int HALF = 13;

static const char* HNAME[HIST_COUNT] = {"syncpps", "syncbcn", "wake", "retune", "txstart", "txlat", "rxarr"};
static const char* MNAME[MARGIN_COUNT] = {"txtail", "rxlead", "rxtail"};

const char* histName(Hist h) { return h < HIST_COUNT ? HNAME[h] : "?"; }
const char* marginName(Margin m) { return m < MARGIN_COUNT ? MNAME[m] : "?"; }

int binOf(int32_t us) {
  if (us >= 0) {
    int k = 0;
    while (k + 1 < HALF && us >= EDGE[k + 1]) k++;
    return HALF + k;
  }
  int64_t a = -(int64_t)us;  // below zero: bin 12 is (-10, 0), bin 0 is <= -10000
  int k = 0;
  while (k + 1 < HALF && a >= EDGE[k + 1]) k++;
  return HALF - 1 - k;
}

int32_t binLowAbs(int b) {
  if (b >= HALF) return EDGE[b - HALF];
  return EDGE[HALF - 1 - b];
}

static void clearHist(HistData& h) {
  memset(&h, 0, sizeof(h));
  h.min = INT32_MAX;
  h.max = INT32_MIN;
}
static void clearMargin(MarginData& m) {
  memset(&m, 0, sizeof(m));
  m.min = INT32_MAX;
  m.ivMin = INT32_MAX;
}

static bool s_init = false;
static void initOnce() {
  if (s_init) return;
  for (auto& h : s_hist) clearHist(h);
  for (auto& m : s_margin) clearMargin(m);
  memset(s_count, 0, sizeof(s_count));
  s_init = true;
}

void reset() {
  portENTER_CRITICAL(&s_mux);
  s_init = false;
  initOnce();
  portEXIT_CRITICAL(&s_mux);
}

// A reading over 1 s isn't slot timing: the network time jumped between the two
// readings (time source changed, e.g. free-running time to GPS UTC).
static const int32_t JUMP_US = 1000000;

void add(Hist hi, int32_t us) {
  if (hi >= HIST_COUNT || us > JUMP_US || us < -JUMP_US) return;
  int b = binOf(us);
  int32_t a = us < 0 ? (us == INT32_MIN ? INT32_MAX : -us) : us;
  portENTER_CRITICAL(&s_mux);
  initOnce();
  HistData& h = s_hist[hi];
  h.n++;
  h.sum += us;
  if (us < h.min) h.min = us;
  if (us > h.max) h.max = us;
  if (a > h.ivMaxAbs) h.ivMaxAbs = a;
  h.bins[b]++;
  portEXIT_CRITICAL(&s_mux);
}

void margin(Margin mi, int32_t us) {
  if (mi >= MARGIN_COUNT || us > JUMP_US || us < -JUMP_US) return;
  portENTER_CRITICAL(&s_mux);
  initOnce();
  MarginData& m = s_margin[mi];
  m.n++;
  if (us < m.min) m.min = us;
  if (us < m.ivMin) m.ivMin = us;
  if (us < 0) m.below0++;
  else if (us < GUARD_US / 2) m.belowHalfG++;
  portEXIT_CRITICAL(&s_mux);
}

void count(Count c, uint32_t n) {
  if (c >= COUNT_COUNT) return;
  portENTER_CRITICAL(&s_mux);
  initOnce();
  s_count[c] += n;
  portEXIT_CRITICAL(&s_mux);
}

const HistData& hist(Hist h) {
  initOnce();
  return s_hist[h < HIST_COUNT ? h : 0];
}
const MarginData& marginData(Margin m) {
  initOnce();
  return s_margin[m < MARGIN_COUNT ? m : 0];
}
uint32_t counter(Count c) { return c < COUNT_COUNT ? s_count[c] : 0; }

void snapshot(HistData* hs, MarginData* ms, uint32_t* cs, bool newInterval) {
  portENTER_CRITICAL(&s_mux);
  initOnce();
  memcpy(hs, s_hist, sizeof(s_hist));
  memcpy(ms, s_margin, sizeof(s_margin));
  memcpy(cs, s_count, sizeof(s_count));
  if (newInterval) {
    for (auto& h : s_hist) h.ivMaxAbs = 0;
    for (auto& m : s_margin) m.ivMin = INT32_MAX;
  }
  portEXIT_CRITICAL(&s_mux);
}

}  // namespace timing
