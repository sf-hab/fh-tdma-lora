#include "gps.h"
#include "settings.h"
#include "config.h"
#include "timebase.h"
#include "ppspair.h"
#include "nmeaburst.h"
#include "terminal.h"
#include <TinyGPSPlus.h>
#include "plat.h"
#include <stdint.h>

namespace gps {

static TinyGPSPlus s_gps;
#if PLAT_ESP32
static HardwareSerial& s_uart = Serial2;
#elif PLAT_STM32
static HardwareSerial s_uart(USART1);  // STM32WLE5: USART1 (pins set in begin())
#else
static Uart& s_uart = Serial1;  // nRF52840: UART1, on any pins
#endif

static volatile int64_t s_ppsLocalUs = 0;
static volatile uint32_t s_ppsCount = 0;
static uint32_t s_ppsUsed = 0;
static PpsPair s_pair;                 // which second each edge marks (ppspair.h)
static int64_t s_rawUtcSecs = 0;       // last paired NMEA second, as the GPS said it
static int64_t s_rawLocal = -1;        // local time of that PPS edge
static NmeaBurst s_burst;              // which edge the sentences being read belong to (nmeaburst.h)
static int32_t s_rmcDelayMs = -1;      // last RMC read this long after its PPS edge
static uint32_t s_recounts = 0;
static uint32_t s_bytes = 0;
static uint32_t s_lastByteMs = 0;

// `gps trace`: when each sentence starts, against the PPS edges, for a few seconds.
struct TraceEntry { int32_t ms; uint32_t edge; char type[7]; char time[7]; };
#ifdef GPS_TRACE_MAX
static const int TRACE_MAX = GPS_TRACE_MAX;  // small-RAM boards (platformio.ini)
#else
static const int TRACE_MAX = 80;
#endif
static TraceEntry s_trace[TRACE_MAX];
static int s_traceN = -1;           // -1: off
static int s_traceFill = -1;        // entry being filled, chars of its type/time
static int s_traceChars = 0;
static uint32_t s_traceEdges = 0;   // edge count when the trace started

static void IRAM_ATTR onPps() {
  // PPS is 1 Hz: an edge sooner than 0.8 s after the last is noise on the line
  // (it would make the edge count, and so the second, wrong).
  int64_t t = esp_timer_get_time();
  if (s_ppsCount && t - s_ppsLocalUs < 800000) return;
  s_ppsLocalUs = t;
  s_ppsCount = s_ppsCount + 1;
}

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm).
static int64_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

void begin() {
#if PLAT_ESP32
  s_uart.begin(GPS_BAUD, SERIAL_8N1, g_settings.gpsRx, g_settings.gpsTx);
#elif PLAT_STM32
  // USART1 can only use PB7/PA10 (RX) and PB6/PA9 (TX); the UART needs a TX
  // pin, so with none set the board's default is used.
  // (A pin USART1 can't use would stop the core in its error handler.)
  int rx = g_settings.gpsRx, tx = g_settings.gpsTx;
  if (rx != 22 && rx != 10) {
    Serial.printf("gps rx must be PB7 (22) or PA10 (10) on this board; using PB7\r\n");
    rx = PIN_GPS_RX;
  }
  if (tx != 21 && tx != 9) tx = PIN_GPS_TX;
  s_uart.setRx((uint32_t)rx);
  s_uart.setTx((uint32_t)tx);
  s_uart.begin(GPS_BAUD);
#else
#ifdef PIN_3V3S_EN
  pinMode(PIN_3V3S_EN, OUTPUT);  // RAK: sensor slots' 3V3_S supply (powers the GPS)
  digitalWrite(PIN_3V3S_EN, HIGH);
#endif
  // The UART needs a TX pin; with none set, the board's default GPS TX pin is used.
  s_uart.setPins((uint8_t)g_settings.gpsRx, (uint8_t)(g_settings.gpsTx >= 0 ? g_settings.gpsTx : PIN_GPS_TX));
  s_uart.begin(GPS_BAUD);
#endif
  if (g_settings.gpsPps >= 0) {
    pinMode(g_settings.gpsPps, INPUT);
    attachInterrupt(digitalPinToInterrupt(g_settings.gpsPps), onPps, RISING);
  }
}

// GPS power save (u-blox UBX-CFG-RXM, lpMode 1 = power save, 0 = continuous)
// while set powersave is on and the clock doesn't come from GPS: the receiver
// then cycles its tracking engine and draws a fraction of the current, but PPS
// and fixes can come less regularly. Needs the ESP32 TX pin wired to the GPS
// RX. Not saved in the GPS, so it is sent again every 10 min in case the GPS
// lost power.
static void sendUbx(uint8_t cls, uint8_t id, const uint8_t* p, uint16_t len) {
  uint8_t hdr[6] = {0xB5, 0x62, cls, id, (uint8_t)(len & 0xFF), (uint8_t)(len >> 8)};
  uint8_t a = 0, b = 0;
  for (int i = 2; i < 6; i++) { a += hdr[i]; b += a; }
  for (uint16_t i = 0; i < len; i++) { a += p[i]; b += a; }
  s_uart.write(hdr, sizeof(hdr));
  s_uart.write(p, len);
  s_uart.write(a);
  s_uart.write(b);
}

static int8_t s_psmSent = -1;
static uint32_t s_psmAtMs = 0;

static void powerSaveLoop() {
  if (g_settings.gpsTx < 0 || millis() < 5000) return;  // not wired, or GPS still starting
  int8_t want = g_settings.powerSave && g_settings.timeMode != TimeMode::Gps;
  if (want == s_psmSent && millis() - s_psmAtMs < 600000) return;
  const uint8_t rxm[2] = {0x08, (uint8_t)want};  // reserved (8), lpMode
  sendUbx(0x06, 0x11, rxm, sizeof(rxm));
  s_psmSent = want;
  s_psmAtMs = millis();
}

bool powerSaving() { return s_psmSent == 1; }

static void traceChar(char ch, int64_t readUs) {
  if (ch == '$') {
    s_traceFill = -1;
    if (s_traceN >= TRACE_MAX) return;
    noInterrupts();
    uint32_t c = s_ppsCount;
    int64_t e = s_ppsLocalUs;
    interrupts();
    TraceEntry& t = s_trace[s_traceN];
    memset(&t, 0, sizeof(t));
    t.edge = c - s_traceEdges;
    t.ms = c ? (int32_t)((readUs - e) / 1000) : -1;
    s_traceFill = s_traceN++;
    s_traceChars = 0;
    return;
  }
  if (s_traceFill < 0) return;
  TraceEntry& t = s_trace[s_traceFill];
  // "$GPRMC,hhmmss.ss,...": the type up to the first comma, then the time.
  if (s_traceChars < 6) {
    if (ch == ',') s_traceChars = 6;
    else t.type[s_traceChars++] = ch;
  } else if (s_traceChars == 6) {
    if (ch == ',') s_traceChars = 7;
  } else if (s_traceChars < 13) {
    if (ch == ',' || ch == '.' || ch == '*') s_traceFill = -1;
    else t.time[s_traceChars++ - 7] = ch;
  } else {
    s_traceFill = -1;
  }
}

static void traceLoop() {
  if (s_traceN < 0) return;
  uint32_t c = s_ppsCount;
  if (s_traceN < TRACE_MAX && c - s_traceEdges < 4 && (c || millis() - s_lastByteMs < 5000)) return;
  terminal::printAsync("GPS trace: each sentence as read, ms after the newest PPS edge (edge 0 = before the trace began)");
  for (int i = 0; i < s_traceN; i++) {
    const TraceEntry& t = s_trace[i];
    terminal::printAsync("  edge %lu %+5ld ms  %-6s %s", (unsigned long)t.edge, (long)t.ms, t.type, t.time);
  }
  terminal::printAsync("GPS trace done (%d sentences)", s_traceN);
  s_traceN = -1;
}

void startTrace() {
  s_traceEdges = s_ppsCount;
  s_traceFill = -1;
  s_traceN = 0;
}

void loop() {
  powerSaveLoop();
  traceLoop();
  // The burst a batch of bytes belongs to is noted before parsing it, so a
  // sentence completed by this batch is paired with that burst's edge.
  // Called on every pass, bytes or not, so a stall of the main loop shows.
  int avail = s_uart.available();
  if (avail < 0) avail = 0;
  {
    noInterrupts();
    uint32_t c = s_ppsCount;
    int64_t e = s_ppsLocalUs;
    interrupts();
    s_burst.onRead(esp_timer_get_time(), (uint32_t)avail, c, c ? e : -1);
  }
  int64_t readUs = avail > 0 ? esp_timer_get_time() : 0;
  for (int i = 0; i < avail; i++) {
    char ch = (char)s_uart.read();
    if (s_traceN >= 0) traceChar(ch, readUs);
    s_gps.encode(ch);
    s_bytes++;
    s_lastByteMs = millis();
  }

  // u-blox sends the NMEA time for second S shortly after the PPS edge at S.
  // Pair each new PPS edge with the next RMC sentence: only RMC carries the
  // date, so a GGA time just after midnight can't pair with yesterday's date.
  if (s_gps.time.isUpdated() && s_gps.date.isUpdated() && s_gps.time.isValid() && s_gps.date.isValid() &&
      s_burst.unsure()) {
    // Read after a main-loop stall: which edge it belongs to is unknown
    // (nmeaburst.h). Use up the flags so it isn't paired later either.
    (void)s_gps.time.value();
    (void)s_gps.date.value();
  }
  if (s_gps.time.isUpdated() && s_gps.date.isUpdated() && s_gps.time.isValid() && s_gps.date.isValid()) {
    noInterrupts();
    uint32_t count = s_ppsCount;
    int64_t ppsLocal = s_ppsLocalUs;
    interrupts();
    // The edge whose burst this RMC came in (nmeaburst.h): not always the
    // newest edge, if RMC comes late in a long burst.
    int64_t nowUs = esp_timer_get_time();
    uint32_t bc;
    int64_t be;
    bool inBurst = count && s_burst.edgeFor(nowUs, bc, be);
    if (inBurst) {
      count = bc;
      ppsLocal = be;
    }
    int64_t age = nowUs - ppsLocal;
    if (count && count != s_ppsUsed && age >= 0 && age < (inBurst ? 1500000 : 900000) && s_gps.date.year() >= 2020 && hasFix()) {
      s_rmcDelayMs = (int32_t)(age / 1000);
      s_ppsUsed = count;
      int64_t days = daysFromCivil(s_gps.date.year(), s_gps.date.month(), s_gps.date.day());
      int64_t secs = days * 86400 + s_gps.time.hour() * 3600 + s_gps.time.minute() * 60 + s_gps.time.second();
      // A sentence read late pairs with the wrong edge, 1 s off: the edge
      // count over a run of edges gives the right second (ppspair.h).
      int64_t utc;
      if (s_pair.pair(secs, count, ppsLocal, utc)) {
        s_rawUtcSecs = utc;
        s_rawLocal = ppsLocal;
        timebase::syncFromPps(utc * 1000000LL, ppsLocal);
      }
    }
  }
  // An RMC is paired in the pass that parsed it or never. If it couldn't be
  // (no PPS edge yet after boot, or this edge already used), its updated
  // flags would otherwise stay set, and the check above would pair its time
  // with the next edge as soon as that edge's burst starts: 1 s behind, and
  // the same again every second after (bench, 2026-12-24: W6MRR-3 and -69
  // paired RMC "91 ms after its edge" and read 1 s behind; test_gps.cpp).
  if (s_gps.date.isUpdated()) (void)s_gps.date.value();
  if (s_gps.time.isUpdated()) (void)s_gps.time.value();
}

Fix fix() {
  Fix f = {};
  f.valid = hasFix();
  if (!f.valid) return f;
  f.lat = s_gps.location.lat();
  f.lon = s_gps.location.lng();
  f.altM = s_gps.altitude.isValid() ? (float)s_gps.altitude.meters() : 0.0f;
  f.speedMps = s_gps.speed.isValid() ? (float)s_gps.speed.mps() : 0.0f;
  f.courseDeg = s_gps.course.isValid() ? (float)s_gps.course.deg() : 0.0f;
  f.hdop = s_gps.hdop.isValid() ? (float)s_gps.hdop.hdop() : 0.0f;
  f.sats = s_gps.satellites.isValid() ? (uint8_t)s_gps.satellites.value() : 0;
  if (s_gps.date.isValid() && s_gps.time.isValid() && s_gps.date.year() >= 2020) {
    int64_t days = daysFromCivil(s_gps.date.year(), s_gps.date.month(), s_gps.date.day());
    f.unixTime = (uint32_t)(days * 86400 + s_gps.time.hour() * 3600 + s_gps.time.minute() * 60 + s_gps.time.second());
  }
  return f;
}

bool hasFix() { return s_gps.location.isValid() && s_gps.location.age() < 3000; }
uint32_t ppsCount() { return s_ppsCount; }

void recountPps() {
  s_pair.restart();
  s_recounts++;
}

Summary summary() {
  Summary m = {};
  m.data = s_bytes > 0 && (millis() - s_lastByteMs) < 3000;
  m.fix = hasFix();
  m.sats = s_gps.satellites.isValid() ? s_gps.satellites.value() : 0;
  m.timeValid = s_gps.time.isValid() && s_gps.time.age() < 3000;
  if (m.timeValid) {
    // gps::loop() checks isUpdated() right after parsing, before this runs,
    // so clearing the flag here doesn't make it miss a PPS pairing.
    uint32_t v = s_gps.time.value();  // hhmmsscc
    m.hour = (v / 1000000) % 100;
    m.minute = (v / 10000) % 100;
    m.second = (v / 100) % 100;
  }
  noInterrupts();
  int64_t last = s_ppsLocalUs;
  uint32_t count = s_ppsCount;
  interrupts();
  m.ppsRecent = count > 0 && (timebase::localUs() - last) < 2000000;
  return m;
}

bool netOffsetMs(int32_t& ms) {
  if (s_rawLocal < 0 || !timebase::synced() || timebase::localUs() - s_rawLocal > 5000000) return false;
  int64_t d = (timebase::toNetwork(s_rawLocal) - s_rawUtcSecs * 1000000LL) / 1000;
  ms = (int32_t)(d > 32767 ? 32767 : d < -32767 ? -32767 : d);
  return true;
}

void printStatus(Print& out) {
  out.printf("GPS bytes rx: %lu  sentences ok: %lu  checksum fail: %lu\r\n",
             (unsigned long)s_bytes, (unsigned long)s_gps.passedChecksum(),
             (unsigned long)s_gps.failedChecksum());
  if (s_bytes == 0)
    out.printf("  No data from GPS. Check wiring (GPS TX -> GPIO%d) and baud (%d).\r\n", g_settings.gpsRx, GPS_BAUD);

  if (s_gps.date.isValid() && s_gps.time.isValid()) {
    out.printf("UTC:  %04u-%02u-%02u %02u:%02u:%02u\r\n", s_gps.date.year(), s_gps.date.month(),
               s_gps.date.day(), s_gps.time.hour(), s_gps.time.minute(), s_gps.time.second());
  } else {
    out.print("UTC:  (no time yet)\r\n");
  }
  if (s_gps.location.isValid()) {
    out.printf("Fix:  %s  lat %.6f  lon %.6f  alt %.1f m\r\n", hasFix() ? "yes" : "stale",
               s_gps.location.lat(), s_gps.location.lng(), s_gps.altitude.meters());
  } else {
    out.print("Fix:  no\r\n");
  }
  out.printf("Sats: %lu  HDOP: %.1f\r\n", (unsigned long)s_gps.satellites.value(), s_gps.hdop.hdop());
  uint32_t pc = s_ppsCount;
  if (pc == 0) {
    if (g_settings.gpsPps < 0) out.print("PPS:  not wired (set gps <rx> <tx> <pps> to add it)\r\n");
    else out.printf("PPS:  none seen (needs a fix, and PPS wired to GPIO%d)\r\n", g_settings.gpsPps);
  } else {
    int64_t age = (timebase::localUs() - s_ppsLocalUs) / 1000;
    out.printf("PPS:  %lu pulses, last %lld ms ago\r\n", (unsigned long)pc, (long long)age);
  }
  if (s_rawLocal >= 0 && timebase::synced()) {
    // Net time at the last paired edge against what this GPS said: whole seconds
    // here mean the net and this GPS disagree (leap-second fix, or another board).
    int64_t d = timebase::toNetwork(s_rawLocal) - s_rawUtcSecs * 1000000LL;
    int64_t a = d < 0 ? -d : d;
    out.printf("Net:  net time %c%lld.%03lld s from this GPS; leap-second fix %d s; late NMEA ignored %lu\r\n",
               d < 0 ? '-' : '+', (long long)(a / 1000000), (long long)(a / 1000 % 1000), timebase::gpsSecondsFix(),
               (unsigned long)s_pair.slips);
  }
  if (s_rmcDelayMs >= 0) {
    out.printf("NMEA: RMC read %ld ms after its PPS edge; no pause between seconds %lu times; seconds recounted %lu\r\n",
               (long)s_rmcDelayMs, (unsigned long)s_burst.overruns, (unsigned long)s_recounts);
    out.printf("      PPS edge while the GPS was still sending %lu times; last burst %ld ms, longest %ld ms (gps trace shows one)\r\n",
               (unsigned long)s_burst.crossings, (long)(s_burst.lenUs / 1000), (long)(s_burst.maxLenUs / 1000));
    out.printf("      main loop stalls with GPS data waiting %lu (longest %ld ms); times not used after a stall %lu\r\n",
               (unsigned long)s_burst.stalls, (long)(s_burst.maxStallUs / 1000), (unsigned long)s_burst.skipped);
  }
}

}  // namespace gps
