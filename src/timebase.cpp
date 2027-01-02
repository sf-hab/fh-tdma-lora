#include "timebase.h"
#include "settings.h"
#include "config.h"
#include "plat.h"
#include "timing.h"

namespace timebase {

// Read from the radio task (core 0) and written from the main loop (core 1).
//
// Clock discipline: each sync (PPS edge or time beacon) measures the phase
// error against the predicted time. Small errors are slewed in over SLEW_US, so
// network time never jumps; the rate error is learned from them (a frequency-
// locked loop), so time keeps going through gaps (holdover). Errors over STEP_US
// are steps: while locked, up to MAX_OUTLIERS in a row are ignored as glitches.
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_offset = 0;        // offset at s_lastSyncLocal, before slewing
static int64_t s_slew = 0;          // phase error still being slewed in
static int64_t s_lastSyncLocal = -1;
static int64_t s_lastCorrection = 0;
static int32_t s_ratePpb = 0;       // crystal rate error, parts per billion
static uint32_t s_rateSamples = 0;
static uint32_t s_outliers = 0;
static uint32_t s_steps = 0;
static const int64_t STEP_US = 1000;           // bigger errors are steps, not drift
static const int64_t SLEW_US = 500000;         // small errors are spread over 0.5 s
static const int32_t RATE_LIMIT_PPB = 100000;  // 100 ppm
static const uint32_t MAX_OUTLIERS = 2;
static const uint32_t LOCK_SAMPLES = 8;
static volatile Src s_src = Src::None;
static int64_t s_ppsUtc = 0, s_ppsLocal = -1;  // last PPS edge seen (any mode)
static uint32_t s_ppsRun = 0;                  // edges in a row about 1 s apart

void setSource(Src s) { s_src = s; }
Src source() { return s_src; }
static bool autoFrom(Src s) { return g_settings.timeMode == TimeMode::Auto && s_src == s; }

void begin() { reset(); }

void reset() {
  portENTER_CRITICAL(&s_mux);
  s_offset = 0;
  s_slew = 0;
  s_lastSyncLocal = -1;
  s_lastCorrection = 0;
  s_ratePpb = 0;
  s_rateSamples = 0;
  s_outliers = 0;
  portEXIT_CRITICAL(&s_mux);
}

// Offset at local time `local`: learned rate plus the slew in progress. Call with s_mux held.
static int64_t offsetAt(int64_t local) {
  if (s_lastSyncLocal < 0) return s_offset;
  int64_t dt = local - s_lastSyncLocal;
  int64_t off = s_offset + dt * (int64_t)s_ratePpb / 1000000000LL;
  if (s_slew && dt > 0) off += dt >= SLEW_US ? s_slew : s_slew * dt / SLEW_US;
  return off;
}

int64_t localUs() { return esp_timer_get_time(); }
int64_t toNetwork(int64_t local) {
  portENTER_CRITICAL(&s_mux);
  int64_t off = offsetAt(local);
  portEXIT_CRITICAL(&s_mux);
  return local + off;
}
int64_t nowUs() { return toNetwork(localUs()); }

// What a sync did, for the timing statistics (timing.h), recorded outside the lock.
enum class SyncResult { First, Slewed, Outlier, Step };

static SyncResult applyOffsetLocked(int64_t newOffset, int64_t local, int64_t& corrOut);

static void applyOffset(int64_t newOffset, int64_t local, timing::Hist hist) {
  int64_t corr = 0;
  SyncResult r = applyOffsetLocked(newOffset, local, corr);
  if (r == SyncResult::Slewed) {
    timing::add(hist, (int32_t)corr);
  } else if (r == SyncResult::Outlier) {
    timing::count(timing::SyncOutliers);
  } else if (r == SyncResult::Step) {
    timing::count(timing::SyncSteps);
  }
}

static SyncResult applyOffsetLocked(int64_t newOffset, int64_t local, int64_t& corrOut) {
  SyncResult result = SyncResult::First;
  portENTER_CRITICAL(&s_mux);
  if (s_lastSyncLocal < 0) {
    s_lastCorrection = 0;
    s_offset = newOffset;
    s_slew = 0;
  } else {
    int64_t pred = offsetAt(local);
    int64_t corr = newOffset - pred;  // phase error of the prediction
    int64_t interval = local - s_lastSyncLocal;
    s_lastCorrection = corr;
    corrOut = corr;
    if (corr > STEP_US || corr < -STEP_US) {
      if (s_rateSamples >= LOCK_SAMPLES && s_outliers < MAX_OUTLIERS) {
        s_outliers++;  // locked: one odd reading doesn't move the clock
        portEXIT_CRITICAL(&s_mux);
        return SyncResult::Outlier;
      }
      result = SyncResult::Step;
      s_offset = newOffset;  // a real step (new master, GPS reacquired)
      s_slew = 0;
      s_ratePpb = 0;
      s_rateSamples = 0;
      s_steps++;
    } else {
      if (interval >= 500000 && interval <= 120000000) {
        // Frequency-locked loop with gain 1/8: smooths PPS and beacon jitter.
        int64_t r = s_ratePpb + corr * 1000000000LL / interval / 8;
        if (r > RATE_LIMIT_PPB) r = RATE_LIMIT_PPB;
        if (r < -RATE_LIMIT_PPB) r = -RATE_LIMIT_PPB;
        s_ratePpb = (int32_t)r;
        if (s_rateSamples < 1000) s_rateSamples++;
      }
      s_offset = pred;  // continue from where the clock is now...
      s_slew = corr;    // ...and slew the error in
      result = SyncResult::Slewed;
    }
    s_outliers = 0;
  }
  s_lastSyncLocal = local;
  portEXIT_CRITICAL(&s_mux);
  return result;
}

Quality quality() {
  if (g_settings.timeMode == TimeMode::Local || autoFrom(Src::Self)) return Quality::Reference;
  uint32_t age = syncAgeMs();
  if (age == UINT32_MAX) return Quality::None;
  if (!synced()) return Quality::Lost;
  bool pps = g_settings.timeMode == TimeMode::Gps || autoFrom(Src::Pps);
  uint32_t nominal = pps ? 1000 : (uint32_t)((int64_t)SYNC_PERIOD * SLOT_US / 1000);
  if (age > 3 * nominal) return Quality::Holdover;
  return s_rateSamples >= LOCK_SAMPLES ? Quality::Locked : Quality::Acquiring;
}

const char* qualityName(Quality q) {
  switch (q) {
    case Quality::None: return "no sync yet";
    case Quality::Acquiring: return "acquiring";
    case Quality::Locked: return "locked";
    case Quality::Holdover: return "holdover";
    case Quality::Lost: return "lost";
    case Quality::Reference: return "reference";
  }
  return "?";
}

uint32_t stepCount() { return s_steps; }

int32_t ratePpb() { return s_ratePpb; }

void syncFromBeacon(int64_t remoteUs, int64_t local) {
  if (!autoFrom(Src::Beacon)) return;
  applyOffset(remoteUs - local, local, timing::SyncBeacon);
}

static int s_gpsFixSecs = 0;
static int64_t s_ppsRawUtc = 0;  // last PPS edge's UTC as the GPS reported it
void addGpsSecondsFix(int secs) { s_gpsFixSecs += secs; if (s_gpsFixSecs < 0) s_gpsFixSecs = 0; }
int gpsSecondsFix() { return s_gpsFixSecs; }

void syncFromPps(int64_t utcUs, int64_t local) {
  int64_t gap = local - s_ppsLocal;
  // The next edge of a run: whole seconds later. An NMEA sentence lost to noise
  // (a bad checksum) skips a pairing; that mustn't make the PPS look unsteady.
  int64_t secs = (gap + 500000) / 1000000;
  int64_t off = gap - secs * 1000000;
  bool next = s_ppsLocal >= 0 && secs >= 1 && secs <= 5 && off > -100000 && off < 100000;
  // The GPS jumped back by whole seconds between two edges: it got the leap-second
  // count. Whatever we had taken off for that is no longer needed.
  if (next && s_gpsFixSecs) {
    int64_t d = utcUs - (s_ppsRawUtc + secs * 1000000);
    if (d <= -1000000) addGpsSecondsFix((int)(d / 1000000));
  }
  s_ppsRawUtc = utcUs;
  utcUs -= (int64_t)s_gpsFixSecs * 1000000;
  s_ppsRun = next ? s_ppsRun + 1 : 1;
  s_ppsUtc = utcUs;
  s_ppsLocal = local;
  if (g_settings.timeMode == TimeMode::Gps || autoFrom(Src::Pps)) applyOffset(utcUs - local, local, timing::SyncPps);
}

// Apply the last PPS edge again, just after switching to PPS as the source: the
// edges that came while another source was in use weren't applied.
void syncFromLastPps() {
  if (s_ppsLocal < 0 || !(g_settings.timeMode == TimeMode::Gps || autoFrom(Src::Pps))) return;
  portENTER_CRITICAL(&s_mux);
  int64_t last = s_lastSyncLocal;
  portEXIT_CRITICAL(&s_mux);
  if (last >= s_ppsLocal) return;  // already has it
  applyOffset(s_ppsUtc - s_ppsLocal, s_ppsLocal, timing::SyncPps);
}

bool ppsFresh() { return s_ppsLocal >= 0 && s_ppsRun >= 3 && localUs() - s_ppsLocal < 3500000; }
int64_t ppsUtcAt(int64_t local) { return s_ppsUtc + (local - s_ppsLocal); }

uint32_t syncAgeMs() {
  portENTER_CRITICAL(&s_mux);
  int64_t last = s_lastSyncLocal;
  portEXIT_CRITICAL(&s_mux);
  if (last < 0) return UINT32_MAX;
  return (uint32_t)((localUs() - last) / 1000);
}

int64_t lastCorrectionUs() { return s_lastCorrection; }

bool synced() {
  switch (g_settings.timeMode) {
    case TimeMode::Local:
      return true;
    case TimeMode::Gps:
      break;
    case TimeMode::Auto:
      if (s_src == Src::Self) return true;
      if (s_src == Src::None) return false;
      break;
  }
  return syncAgeMs() < holdMs();
}

// How long synced() lasts after the last sync, for the current source.
// Beacons come every SYNC_PERIOD slots (3.8 s). Before the crystal's rate is
// learned, 25 s rides out a source's ~10 s CW/RTTY ID. Once it is learned, as
// long as timesrc.cpp holds a lost GPS source's time (GPS_HOLD_MS, 10 min, plus
// its random takeover wait): a board that misses the source's beacons for a
// minute or two (out of its reach, everyone else still heard) stays on the net
// instead of dropping off and rejoining. With the learned rate a crystal drifts
// about 1 ms in 15 min (GPS_HOLD_MS), so under 1 ms in that time.
// PPS: once the rate is learned (about 30 PPS edges), keep slot timing through
// PPS gaps of up to 2 minutes: a few ppm of residual error is a few hundred us,
// well inside the G/2 = 2.5 ms budget.
uint32_t holdMs() {
  if (s_src == Src::Beacon && g_settings.timeMode == TimeMode::Auto)
    return s_rateSamples >= LOCK_SAMPLES ? 11u * 60u * 1000u : 25000u;
  return s_rateSamples >= 30 ? 120000u : 3000u;
}

uint32_t holdLeftMs() {
  if (g_settings.timeMode == TimeMode::Local || autoFrom(Src::Self)) return UINT32_MAX;
  if (!synced()) return 0;
  uint32_t age = syncAgeMs(), hold = holdMs();
  return age < hold ? hold - age : 0;
}

}  // namespace timebase
