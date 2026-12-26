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
// gps::loop() calls onRead() on every pass, with the bytes taken from the
// UART (0 if none); bytes take ~1.04 ms each at 9600 baud, so time between
// reads not covered by the bytes read was idle line (a burst start).
//
// That holds only if the main loop kept polling. After a stall (the loop
// busy for more than STALL_US, e.g. a long terminal print at 115200 baud),
// the bytes waiting in the UART could have come at any time during it: the
// end of one second's burst and the idle line after it look like a burst that
// just started, after the next PPS edge. Pairing a sentence from that batch
// labels the edge with the second before it, 1 s behind (seen on the bench:
// RMC sent 670-740 ms after its edge, paired 109 ms after the next one). So a
// stall makes the burst unsure until the line is seen idle again, and no
// sentence from an unsure burst is paired.
struct NmeaBurst {
  static const int64_t IDLE_US = 30000;    // a gap this long between sentences: a new burst
  static const int64_t BYTE_US = 1042;     // one byte at 9600 baud (10 bits)
  static const int64_t MAX_AGE_US = 1500000;
  static const int64_t STALL_US = 60000;   // no poll for this long: read times can't be trusted

  int64_t lastReadUs = -1;
  int64_t startUs = -1;     // when the current burst began (as read)
  uint32_t edgeCount = 0;   // the newest edge then
  int64_t edgeUs = -1;
  uint32_t overruns = 0;    // RMC with no burst start seen in the last 1.5 s
  uint32_t crossings = 0;   // PPS edges that came while a burst was being read
  uint32_t lastCount = 0;   // the newest edge at the last read
  int64_t lenUs = 0;        // length of the last finished burst, as read
  int64_t maxLenUs = 0;     // longest burst seen
  int64_t lastPollUs = -1;  // the last onRead() call, bytes or not
  bool unsureBurst = false; // a stall came while this burst was being read
  uint32_t stalls = 0;      // stalls with bytes waiting after them
  int64_t maxStallUs = 0;
  uint32_t skipped = 0;     // sentences not paired: read after a stall

  void onRead(int64_t nowUs, uint32_t nbytes, uint32_t count, int64_t lastEdgeUs) {
    int64_t sincePoll = lastPollUs < 0 ? 0 : nowUs - lastPollUs;
    lastPollUs = nowUs;
    if (!nbytes) return;
    bool stalled = sincePoll > STALL_US;
    if (stalled) {
      stalls++;
      if (sincePoll > maxStallUs) maxStallUs = sincePoll;
    }
    bool start = lastReadUs < 0 || (nowUs - lastReadUs) - (int64_t)nbytes * BYTE_US >= IDLE_US;
    if (stalled) {
      // These bytes may be the rest of the last burst or the start of a new
      // one: unknown until the line is seen idle again.
      unsureBurst = true;
      lastCount = count;
      lastReadUs = nowUs;
      return;
    }
    if (start) {
      unsureBurst = false;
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
  // True: the sentence just parsed was read after a stall (see above); don't
  // pair it at all, not even with the newest edge.
  bool unsure() {
    if (unsureBurst) skipped++;
    return unsureBurst;
  }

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
