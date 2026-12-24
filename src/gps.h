#pragma once
#include <Arduino.h>

namespace gps {

void begin();
void loop();
void printStatus(Print& out);
// `gps trace`: print when each NMEA sentence arrives against the PPS edges, for 3 s.
void startTrace();

bool hasFix();

struct Summary {
  bool data;        // NMEA arriving in the last 3 s
  bool fix;
  uint32_t sats;
  bool timeValid;
  uint8_t hour, minute, second;
  bool ppsRecent;   // PPS edge in the last 2 s
};
Summary summary();
// Net time minus this GPS's time at the last PPS pairing, in ms (whole seconds
// mean the two disagree on the second). False when not synced or no pairing in 5 s.
bool netOffsetMs(int32_t& ms);

// Latest position fix (main loop only; TinyGPS++ isn't thread safe).
struct Fix {
  bool valid;         // location updated in the last 3 s
  double lat, lon;    // degrees
  float altM;         // metres above mean sea level
  float speedMps;
  float courseDeg;
  float hdop;
  uint8_t sats;
  uint32_t unixTime;  // 0 if date/time not known
};
Fix fix();
uint32_t ppsCount();
// Count the PPS seconds afresh (the next few pairings set them): this board's
// GPS reads exactly 1 s from the net's, so its count may have started wrong.
void recountPps();
bool powerSaving();  // GPS told to use its power save mode (set powersave, time mode not gps)

}  // namespace gps
