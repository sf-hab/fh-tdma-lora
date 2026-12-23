#pragma once
#include <stdint.h>

// Which UTC second a PPS edge marks, from the NMEA time read after it.
//
// The u-blox sends the time for second S shortly after the PPS edge at S, and
// gps::loop() pairs each new edge with the next RMC sentence it parses. A
// sentence parsed late, after the next edge (the main loop busy, the GPS slow
// to send), pairs with the wrong edge and reads 1 s behind. Over a run of
// edges with none missing, "NMEA second minus edge count" is fixed, so once it
// is known the edge count alone gives the second: a late sentence changes
// nothing. A new offset within a run (the GPS got its leap-second count) is
// taken only after RUN_CHANGE pairings in a row agree on it; after a gap in the
// edges (a missed pulse, no fix) a new one is taken after RUN_NEW.
struct PpsPair {
  static const uint8_t RUN_NEW = 3;
  static const uint8_t RUN_CHANGE = 30;
  static const int64_t NO_OFF = INT64_MIN;

  int64_t estOff = NO_OFF;   // NMEA second minus edge count, in use
  int64_t candOff = NO_OFF;  // another offset seen
  uint8_t candRun = 0;       // pairings in a row with it
  uint32_t lastCount = 0;
  int64_t lastEdgeUs = -1;
  uint32_t slips = 0;        // pairings that disagreed with the offset in use

  // Forget the offset: the next RUN_NEW agreeing pairings set it again.
  void restart() {
    estOff = NO_OFF;
    candOff = NO_OFF;
    candRun = 0;
    lastEdgeUs = -1;
  }

  // secs: NMEA time (whole seconds since 1970); count, edgeUs: the newest edge.
  // Returns true and the edge's UTC second when it can be used.
  bool pair(int64_t secs, uint32_t count, int64_t edgeUs, int64_t& utcSecs) {
    int64_t off = secs - (int64_t)count;
    uint32_t n = count - lastCount;
    int64_t dt = edgeUs - lastEdgeUs;
    int64_t err = dt - (int64_t)n * 1000000;
    bool run = lastEdgeUs >= 0 && n >= 1 && n <= 600 && err < 100000 && err > -100000;
    lastCount = count;
    lastEdgeUs = edgeUs;
    if (!run) estOff = NO_OFF;  // edges missed: the count says nothing about the second
    if (estOff == NO_OFF) {
      if (off == candOff) {
        if (candRun < 255) candRun++;
      } else {
        candOff = off;
        candRun = 1;
      }
      if (candRun < RUN_NEW) return false;
      estOff = off;
      candOff = NO_OFF;
      candRun = 0;
    } else if (off != estOff) {
      if (off == candOff) {
        if (candRun < 255) candRun++;
      } else {
        candOff = off;
        candRun = 1;
        slips++;
      }
      if (candRun >= RUN_CHANGE) {
        estOff = off;
        candOff = NO_OFF;
        candRun = 0;
      }
    } else {
      candOff = NO_OFF;
      candRun = 0;
    }
    utcSecs = (int64_t)count + estOff;
    return true;
  }
};
