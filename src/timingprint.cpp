// `timing` and `timing csv` output (timing.h). Kept apart from timing.cpp so the
// host tests can link the recording side without the radio.
#include "timing.h"
#include "boardid.h"
#include "config.h"
#include "plat.h"
#include "radio.h"
#include "settings.h"
#include "timebase.h"

namespace timing {

static const char* srcName() {
  if (g_settings.timeMode == TimeMode::Local) return "local";
  if (g_settings.timeMode == TimeMode::Gps) return "gps";
  switch (timebase::source()) {
    case timebase::Src::Pps: return "pps";
    case timebase::Src::Beacon: return "beacon";
    case timebase::Src::Self: return "self";
    default: return "none";
  }
}

// Share of |value| at or above `edge` microseconds.
static uint32_t atOrAbove(const HistData& h, int32_t edge) {
  uint32_t n = 0;
  for (int b = 0; b < BINS; b++)
    if (binLowAbs(b) >= edge) n += h.bins[b];
  return n;
}

void print(Print& out) {
  HistData hs[HIST_COUNT];
  MarginData ms[MARGIN_COUNT];
  uint32_t cs[COUNT_COUNT];
  snapshot(hs, ms, cs, false);
  const radio::Counters& rc = radio::counters();
  out.printf("Slot timing since boot or `timing reset` (%lu min). T %lu us, G %lu us, TX at G/2. Time: %s, %s.\r\n",
             (unsigned long)(millis() / 60000), (unsigned long)SLOT_US, (unsigned long)GUARD_US, srcName(),
             timebase::qualityName(timebase::quality()));
  out.print("                count     mean      min      max  |x|>=100us >=500us  >=1ms  >=2.5ms\r\n");
  static const char* label[HIST_COUNT] = {"sync err (PPS)", "sync err (bcn)", "slot wake", "retune+RX", "TX start late",
                                          "TX latency", "RX arrival"};
  for (int i = 0; i < HIST_COUNT; i++) {
    const HistData& h = hs[i];
    if (!h.n) {
      out.printf("%-14s %6lu        -        -        -\r\n", label[i], 0UL);
      continue;
    }
    out.printf("%-14s %6lu %8ld %8ld %8ld  %9lu %7lu %6lu %8lu\r\n", label[i], (unsigned long)h.n, (long)(h.sum / (int64_t)h.n),
               (long)h.min, (long)h.max, (unsigned long)atOrAbove(h, 100), (unsigned long)atOrAbove(h, 500),
               (unsigned long)atOrAbove(h, 1000), (unsigned long)atOrAbove(h, 2500));
  }
  out.print("guard margin    count  min (us)  outside slot  inside G/2\r\n");
  static const char* mlabel[MARGIN_COUNT] = {"own TX end", "RX start", "RX end"};
  for (int i = 0; i < MARGIN_COUNT; i++) {
    const MarginData& m = ms[i];
    if (!m.n) out.printf("%-14s %6lu         -             -           -\r\n", mlabel[i], 0UL);
    else
      out.printf("%-14s %6lu  %8ld  %12lu  %10lu\r\n", mlabel[i], (unsigned long)m.n, (long)m.min, (unsigned long)m.below0,
                 (unsigned long)m.belowHalfG);
  }
  out.printf("slots %lu, skipped %lu, retune failed %lu; TX %lu, late (no room left in slot) %lu, ran past slot end %lu; "
             "sync glitches ignored %lu, clock steps %lu; TX latency now %ld us\r\n",
             (unsigned long)rc.slots, (unsigned long)cs[SkippedSlots], (unsigned long)rc.retuneFail, (unsigned long)rc.txOk,
             (unsigned long)rc.txLate, (unsigned long)rc.txOverrun, (unsigned long)cs[SyncOutliers],
             (unsigned long)cs[SyncSteps], (long)radio::txLatencyUs());
}

void printCsv(Print& out) {
  HistData hs[HIST_COUNT];
  MarginData ms[MARGIN_COUNT];
  uint32_t cs[COUNT_COUNT];
  snapshot(hs, ms, cs, true);  // and start a new interval
  const radio::Counters& rc = radio::counters();
  // Format v1 (tools/timing_report.py): fixed fields, then H: and M: groups.
  out.printf("$TM,1,%s,%s,%s,%s,%lu,%s,%s,%ld,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu", FW_VERSION, FH_BOARD_ENV, plat::name(),
             g_settings.name, (unsigned long)(millis() / 1000), srcName(), timebase::qualityName(timebase::quality()),
             (long)radio::txLatencyUs(), (unsigned long)rc.slots, (unsigned long)rc.txOk, (unsigned long)rc.txLate,
             (unsigned long)rc.txOverrun, (unsigned long)rc.retuneFail, (unsigned long)cs[SkippedSlots],
             (unsigned long)cs[SyncOutliers], (unsigned long)cs[SyncSteps]);
  for (int i = 0; i < HIST_COUNT; i++) {
    const HistData& h = hs[i];
    out.printf(",H:%s:%lu:%lld:%ld:%ld:%ld:", histName((Hist)i), (unsigned long)h.n, (long long)h.sum, (long)(h.n ? h.min : 0),
               (long)(h.n ? h.max : 0), (long)h.ivMaxAbs);
    for (int b = 0; b < BINS; b++) out.printf(b ? ".%lu" : "%lu", (unsigned long)h.bins[b]);
  }
  for (int i = 0; i < MARGIN_COUNT; i++) {
    const MarginData& m = ms[i];
    out.printf(",M:%s:%lu:%ld:", marginName((Margin)i), (unsigned long)m.n, (long)(m.n ? m.min : 0));
    if (m.ivMin == INT32_MAX) out.print("-");  // nothing in this interval
    else out.printf("%ld", (long)m.ivMin);
    out.printf(":%lu:%lu", (unsigned long)m.below0, (unsigned long)m.belowHalfG);
  }
  out.print("\r\n");
}

}  // namespace timing
