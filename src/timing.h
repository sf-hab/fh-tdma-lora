#pragma once
#include <Arduino.h>

// Slot timing measurements, for long (24 h / 72 h) timing runs: how far each
// node's clock is off when it syncs, how late the radio task starts a slot and
// a transmission, how much of the guard time packets heard from the net use,
// and how often a slot is missed or a packet ends outside its slot.
// docs/timing.md has the timing budget these are measured against.
//
// Everything is counted from boot (or `timing reset`). `timing` prints a
// summary, `timing csv` one machine-readable $TM line for tools/timing_report.py
// (each $TM line also starts a new interval for the "interval max" figures).
//
// Recording is a few additions under a spinlock, safe from the radio task
// (core 0) and the main loop (core 1).
namespace timing {

// Distributions (signed microseconds).
enum Hist : uint8_t {
  SyncPps,     // phase error of the clock at each PPS edge (our own GPS), before correction
  SyncBeacon,  // same, at each time beacon from the net's time source
  SlotWake,    // radio task start of a slot, after the slot boundary
  Retune,      // retune + start of RX at the start of a slot (receiver deaf meanwhile)
  TxStart,     // transmit started, after its planned time (slot start + G/2)
  TxLatency,   // per packet: TX done - TX started - computed airtime (SPI, mode switch, PA ramp)
  RxArrival,   // packet heard from our net: estimated start on air - (slot start + G/2)
  HIST_COUNT
};

// Guard margins (microseconds; negative = outside the slot = a guard violation).
enum Margin : uint8_t {
  TxTail,  // own transmission: slot end - TX done
  RxLead,  // packet heard: estimated start on air - slot start
  RxTail,  // packet heard: slot end - RX done
  MARGIN_COUNT
};

// Events.
enum Count : uint8_t {
  SkippedSlots,  // slots the radio task never started (it came back more than one slot later)
  SyncOutliers,  // sync readings over 1 ms ignored as glitches (clock not moved)
  SyncSteps,     // clock steps (new time source, GPS reacquired)
  COUNT_COUNT
};

static const int BINS = 26;  // 13 below zero, 13 at or above (edges in timing.cpp)

struct HistData {
  uint32_t n;
  int64_t sum;
  int32_t min, max;
  int32_t ivMaxAbs;  // largest |value| since the last $TM line
  uint32_t bins[BINS];
};
struct MarginData {
  uint32_t n;
  int32_t min;
  int32_t ivMin;     // smallest since the last $TM line
  uint32_t below0;   // outside the slot (guard violation)
  uint32_t belowHalfG;  // inside the guard time (G/2) but not outside the slot
};

void add(Hist h, int32_t us);
void margin(Margin m, int32_t us);
void count(Count c, uint32_t n = 1);
void reset();

// Bin of a value, and the edges (|value| lower edge of each non-negative bin).
int binOf(int32_t us);
int32_t binLowAbs(int b);  // for bins >= 13: lower edge of the bin; below 13: mirrored
const HistData& hist(Hist h);
const MarginData& marginData(Margin m);
uint32_t counter(Count c);
const char* histName(Hist h);
const char* marginName(Margin m);

// Copy of everything; newInterval also starts a new interval (interval max / min).
void snapshot(HistData* hs, MarginData* ms, uint32_t* cs, bool newInterval);

void print(Print& out);     // `timing`
void printCsv(Print& out);  // `timing csv`: one $TM line, then a new interval

}  // namespace timing
