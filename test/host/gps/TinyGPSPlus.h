#pragma once
// Host stand-in for TinyGPSPlus 1.1.0 with the behaviour gps.cpp depends on:
// sentences are committed only when their checksum is good; GGA commits time
// (and location if it has a fix), RMC commits time and date (and location if
// status A); commit sets isUpdated(); value(), hour(), year() etc. clear it.
// Talker ids (GP, GN, BD...) are ignored, as TinyGPSPlus does for GGA/RMC.
#include <cstdint>
#include <cstdlib>
#include <cstring>
uint32_t millis();

struct TinyGPSTimeBase {
  bool valid = false, updated = false;
  uint32_t lastMs = 0;
  bool isValid() const { return valid; }
  bool isUpdated() { return updated; }
  uint32_t age() const { return valid ? millis() - lastMs : 0xFFFFFFFF; }
  void commit() { valid = updated = true; lastMs = millis(); }
};
struct TinyGPSTime : TinyGPSTimeBase {
  uint32_t v = 0, pend = 0;
  uint32_t value() { updated = false; return v; }
  uint8_t hour() { updated = false; return v / 1000000; }
  uint8_t minute() { updated = false; return (v / 10000) % 100; }
  uint8_t second() { updated = false; return (v / 100) % 100; }
  uint8_t centisecond() { updated = false; return v % 100; }
};
struct TinyGPSDate : TinyGPSTimeBase {
  uint32_t v = 0, pend = 0;  // ddmmyy
  uint32_t value() { updated = false; return v; }
  uint16_t year() { updated = false; return v % 100 + 2000; }
  uint8_t month() { updated = false; return (v / 100) % 100; }
  uint8_t day() { updated = false; return v / 10000; }
};
struct TinyGPSLocation : TinyGPSTimeBase {
  double la = 0, lo = 0;
  double lat() { updated = false; return la; }
  double lng() { updated = false; return lo; }
};
struct TinyGPSDecimal : TinyGPSTimeBase {
  int32_t v = 0;
  int32_t value() { updated = false; return v; }
};
struct TinyGPSSpeed : TinyGPSDecimal { double knots() { return v / 100.0; } double mph() { return 0; } double mps() { return 0; } double kmph() { return 0; } };
struct TinyGPSCourse : TinyGPSDecimal { double deg() { return v / 100.0; } };
struct TinyGPSAltitude : TinyGPSDecimal { double meters() { return v / 100.0; } double feet() { return 0; } };
struct TinyGPSHDOP : TinyGPSDecimal { double hdop() { return v / 100.0; } };
struct TinyGPSInteger : TinyGPSTimeBase {
  uint32_t v = 0;
  uint32_t value() { updated = false; return v; }
};

struct TinyGPSPlus {
  TinyGPSLocation location;
  TinyGPSDate date;
  TinyGPSTime time;
  TinyGPSSpeed speed;
  TinyGPSCourse course;
  TinyGPSAltitude altitude;
  TinyGPSInteger satellites;
  TinyGPSHDOP hdop;
  uint32_t good = 0, bad = 0;
  char buf[160];
  int n = -1;

  uint32_t charsProcessed() const { return 0; }
  uint32_t sentencesWithFix() const { return 0; }
  uint32_t failedChecksum() const { return bad; }
  uint32_t passedChecksum() const { return good; }

  bool encode(char c) {
    if (c == '$') { n = 0; return false; }
    if (n < 0) return false;
    if (c == '\r' || c == '\n') {
      buf[n] = 0;
      n = -1;
      return sentence();
    }
    if (n < (int)sizeof(buf) - 1) buf[n++] = c;
    return false;
  }

 private:
  bool sentence() {
    char* star = strchr(buf, '*');
    if (!star) return false;
    uint8_t x = 0;
    for (char* p = buf; p < star; p++) x ^= (uint8_t)*p;
    if ((uint8_t)strtoul(star + 1, nullptr, 16) != x) { bad++; return false; }
    good++;
    *star = 0;
    char* f[20] = {};
    int nf = 0;
    for (char* p = buf; nf < 20;) {
      f[nf++] = p;
      char* q = strchr(p, ',');
      if (!q) break;
      *q = 0;
      p = q + 1;
    }
    if (strlen(f[0]) < 5) return false;
    const char* type = f[0] + 2;
    auto tm = [](const char* s) { return (uint32_t)(atof(s) * 100 + 0.5); };  // hhmmsscc
    if (!strcmp(type, "GGA") && nf > 9) {
      if (*f[1]) { time.v = tm(f[1]); time.commit(); }
      if (atoi(f[6]) > 0) { location.la = atof(f[2]) / 100; location.lo = atof(f[4]) / 100; location.commit(); altitude.v = (int32_t)(atof(f[9]) * 100); altitude.commit(); }
      satellites.v = atoi(f[7]); satellites.commit();
      hdop.v = (int32_t)(atof(f[8]) * 100); hdop.commit();
      return true;
    }
    if (!strcmp(type, "RMC") && nf > 9) {
      if (*f[1]) { time.v = tm(f[1]); time.commit(); }
      if (*f[9]) { date.v = (uint32_t)atol(f[9]); date.commit(); }
      if (*f[2] == 'A') { location.la = atof(f[3]) / 100; location.lo = atof(f[5]) / 100; location.commit(); speed.commit(); course.commit(); }
      return true;
    }
    return true;
  }
};
