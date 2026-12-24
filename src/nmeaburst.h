#pragma once
#include <stdint.h>

// Which PPS edge the NMEA sentences being read belong to.
//
// The GPS sends its sentences for second S as one burst that starts shortly
// after the PPS edge at S. At 9600 baud a full burst (RMC, GGA, GSA, several
// GSV lines) can take most of a second, and some GPS modules send RMC last, so
// RMC can be read close to or after the next edge. Pairing RMC with the newest
// edge then reads the second 1 s behind, every second, and the edge count
// can't catch it (ppspair.h sees no disagreement). The burst start says it: the
// edge to use is the newest one when the burst began, after the line was idle.
//
// gps::loop() calls onRead() with each batch of bytes taken from the UART;
// bytes take ~1.04 ms each at 9600 baud, so time between reads not covered by
// the bytes read was idle line (a burst start) even if the main loop was slow.
struct NmeaBurst {
  static const int64_t IDLE_US = 30000;    // a gap this long between sentences: a new burst
  static const int64_t BYTE_US = 1042;     // one byte at 9600 baud (10 bits)
  static const int64_t MAX_AGE_US = 1500000;

  int64_t lastReadUs = -1;
  int64_t startUs = -1;     // when the current burst began (as read)
  uint32_t edgeCount = 0;   // the newest edge then
  int64_t edgeUs = -1;
  uint32_t overruns = 0;    // RMC with no burst start seen in the last 1.5 s
  uint32_t crossings = 0;   // PPS edges that came while a burst was being read
  uint32_t lastCount = 0;   // the newest edge at the last read
  int64_t lenUs = 0;        // length of the last finished burst, as read
  int64_t maxLenUs = 0;     // longest burst seen

  void onRead(int64_t nowUs, uint32_t nbytes, uint32_t count, int64_t lastEdgeUs) {
    if (!nbytes) return;
    bool start = lastReadUs < 0 || (nowUs - lastReadUs) - (int64_t)nbytes * BYTE_US >= IDLE_US;
    if (start) {
      if (startUs >= 0 && lastReadUs > startUs) {
        lenUs = lastReadUs - startUs;
        if (lenUs > maxLenUs) maxLenUs = lenUs;
      }
      startUs = nowUs;
      edgeCount = count;
      edgeUs = lastEdgeUs;
    }
    else if (count != lastCount) crossings++;  // the GPS was still sending when the edge came
    lastCount = count;
    lastReadUs = nowUs;
  }

  // For a sentence just parsed: the edge its burst belongs to. False if no
  // burst start is known (the GPS sends without a pause) or no edge came
  // shortly before it: the caller falls back to the newest edge.
  bool edgeFor(int64_t nowUs, uint32_t& count, int64_t& edge) {
    if (startUs < 0 || nowUs - startUs > MAX_AGE_US || edgeUs < 0 || !edgeCount ||
        startUs - edgeUs < 0 || startUs - edgeUs > 900000) {
      overruns++;
      return false;
    }
    count = edgeCount;
    edge = edgeUs;
    return true;
  }
};
