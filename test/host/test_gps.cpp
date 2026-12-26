// gps.cpp pairing, end to end: the real gps.cpp (with ppspair.h and
// nmeaburst.h) reading a simulated GPS with the bench timing from `gps trace`
// (2026-12-24: GN/GP/BD sentences, GGA 87 ms after the PPS edge ... RMC 655 ms
// ... TXT 809 ms, 9600 baud), booted at many random phases. Every second the
// board hands to timebase::syncFromPps must be the true one for that edge.
//   cd test/host && g++ -std=gnu++17 -I gps -I stubs -I ../../include -I ../../src test_gps.cpp -o gpst && ./gpst
#include <cstdio>
#include <cstdint>
#include <ctime>
#include <deque>
#include <vector>
#include <random>
#include "Arduino.h"

static int64_t g_now = 0;
int64_t esp_timer_get_time() { return g_now; }
uint32_t millis() { return (uint32_t)(g_now / 1000); }
void noInterrupts() {}
void interrupts() {}
void pinMode(int, int) {}
int digitalPinToInterrupt(int p) { return p; }
static void (*g_isr)() = nullptr;
void attachInterrupt(int, void (*f)(), int) { g_isr = f; }

// UART: bytes become readable once received.
struct FakeUart : public HardwareSerial {
  struct B { int64_t at; char c; };
  std::deque<B> q;
  int available() override {
    int n = 0;
    for (auto& b : q) { if (b.at > g_now) break; n++; }
    return n;
  }
  int read() override {
    if (q.empty()) return -1;
    char c = q.front().c;
    q.pop_front();
    return (uint8_t)c;
  }
};
static FakeUart g_fakeUart;
#define Serial2 g_fakeUart

#include "settings.h"
Settings g_settings;
#include "timebase.h"
namespace timebase {
static int64_t g_bad = 0, g_good = 0, g_firstBadUs = -1;
static int64_t g_phase = 0, g_u0 = 0;
int64_t localUs() { return g_now; }
int64_t toNetwork(int64_t l) { return l; }
bool synced() { return false; }
int gpsSecondsFix() { return 0; }
void syncFromPps(int64_t utcUs, int64_t local) {
  int64_t k = (local - g_phase + 500000) / 1000000;
  if (utcUs == (g_u0 + k) * 1000000LL) g_good++;
  else { g_bad++; if (g_firstBadUs < 0) g_firstBadUs = local; }
}
}  // namespace timebase
namespace terminal { void printAsync(const char*, ...) {} }

#include "../../src/gps.cpp"

static void addSentence(int64_t at, const char* body) {
  uint8_t x = 0;
  for (const char* p = body; *p; p++) x ^= (uint8_t)*p;
  char s[200];
  snprintf(s, sizeof s, "$%s*%02X\r\n", body, x);
  int64_t t = at;
  if (!g_fakeUart.q.empty() && g_fakeUart.q.back().at + 1042 > t) t = g_fakeUart.q.back().at + 1042;
  for (const char* p = s; *p; p++, t += 1042) g_fakeUart.q.push_back({t, *p});
}

// One second's output for UTC second u, starting at its PPS edge.
static void addSecond(int64_t edge, int64_t u) {
  time_t tt = (time_t)u;
  struct tm g;
  gmtime_r(&tt, &g);
  char hms[32], dmy[32], b[160];
  snprintf(hms, sizeof hms, "%02d%02d%02d.000", g.tm_hour, g.tm_min, g.tm_sec);
  snprintf(dmy, sizeof dmy, "%02d%02d%02d", g.tm_mday, g.tm_mon + 1, g.tm_year % 100);
  snprintf(b, sizeof b, "GNGGA,%s,3752.75832,N,12215.82091,W,1,16,0.7,70.6,M,-25.1,M,,", hms);
  addSentence(edge + 87000, b);
  snprintf(b, sizeof b, "GNGLL,3752.75832,N,12215.82091,W,%s,A,A", hms);
  addSentence(edge + 163000, b);
  addSentence(edge + 219000, "GPGSA,A,3,02,05,11,12,13,15,18,20,25,29,,,1.2,0.7,1.0,1");
  addSentence(edge + 278000, "BDGSA,A,3,06,09,16,19,22,,,,,,,,1.2,0.7,1.0,4");
  addSentence(edge + 333000, "GPGSV,3,1,11,02,45,120,38,05,30,060,35,11,70,200,40,12,15,300,30,0");
  addSentence(edge + 404000, "GPGSV,3,2,11,13,25,050,33,15,60,250,41,18,20,320,29,20,40,180,37,0");
  addSentence(edge + 477000, "GPGSV,3,3,11,25,35,090,36,29,55,280,39,30,05,010,,0");
  addSentence(edge + 523000, "BDGSV,2,1,06,06,40,110,35,09,25,200,31,16,65,150,42,19,10,330,28,0");
  addSentence(edge + 596000, "BDGSV,2,2,06,22,50,060,39,24,05,240,,0");
  snprintf(b, sizeof b, "GNRMC,%s,A,3752.75832,N,12215.82091,W,0.00,0.00,%s,,,A,V", hms, dmy);
  addSentence(edge + 655000, b);
  addSentence(edge + 730000, "GNVTG,0.00,T,,M,0.00,N,0.00,K,A");
  snprintf(b, sizeof b, "GNZDA,%s,%02d,%02d,%04d,00,00", hms, g.tm_mday, g.tm_mon + 1, g.tm_year + 1900);
  addSentence(edge + 768000, b);
  addSentence(edge + 809000, "GPTXT,01,01,01,ANTENNA OK");
}

// Boot one board: power on at t=0 with the GPS already running (edges at
// phase + k s, UTC u0 + k), the UART up from `beginUs`. Polls gps::loop()
// every 1-8 ms for `secs` seconds; `stallAt`>=0 adds one stall of stallUs.
static bool bootOnce(std::mt19937& rng, int64_t phase, int64_t beginUs, int64_t stallAt, int64_t stallUs, int secs) {
  // gps.cpp keeps its state in statics: reset them.
  using namespace gps;
  s_gps = TinyGPSPlus();
  s_ppsLocalUs = 0; s_ppsCount = 0; s_ppsUsed = 0; s_pair = PpsPair(); s_rawUtcSecs = 0; s_rawLocal = -1;
  s_burst = NmeaBurst(); s_rmcDelayMs = -1; s_bytes = 0; s_lastByteMs = 0;
  g_fakeUart.q.clear();
  timebase::g_bad = timebase::g_good = 0; timebase::g_firstBadUs = -1;
  timebase::g_phase = phase; timebase::g_u0 = 1798124400;
  g_settings.gpsRx = 1; g_settings.gpsTx = -1; g_settings.gpsPps = 7; g_settings.powerSave = false;
  g_settings.timeMode = TimeMode::Auto;
  // The GPS output: seconds from the one before boot on.
  for (int k = -1; k < secs + 1; k++) addSecond(phase + k * 1000000LL, timebase::g_u0 + k);
  // Bytes sent before the UART was up are lost.
  while (!g_fakeUart.q.empty() && g_fakeUart.q.front().at < beginUs) g_fakeUart.q.pop_front();
  g_now = beginUs;
  gps::begin();
  int64_t nextEdge = phase;
  while (nextEdge < beginUs) nextEdge += 1000000;
  std::uniform_int_distribution<int> step(1000, 8000);
  int64_t end = (int64_t)secs * 1000000LL;
  bool stalled = false;
  while (g_now < end) {
    int64_t t = g_now + step(rng);
    if (!stalled && stallAt >= 0 && t >= stallAt) { t = stallAt + stallUs; stalled = true; }
    while (nextEdge <= t) { g_now = nextEdge; if (g_isr) g_isr(); nextEdge += 1000000; }
    g_now = t;
    gps::loop();
  }
  return timebase::g_bad == 0 && timebase::g_good > 0;
}

int main() {
  std::mt19937 rng(1);
  int fails = 0;
  for (int mode = 0; mode < 2; mode++) {
    const char* name[] = {"boot at a random phase", "same, one 160 ms stall at start"};
    int bad = 0, runs = 200;
    for (int r = 0; r < runs; r++) {
      int64_t phase = std::uniform_int_distribution<int64_t>(0, 999999)(rng);
      int64_t begin = std::uniform_int_distribution<int64_t>(200000, 1500000)(rng);
      int64_t stallAt = mode == 1 ? begin + std::uniform_int_distribution<int64_t>(0, 3000000)(rng) : -1;
      if (!bootOnce(rng, phase, begin, stallAt, 160000, 20)) bad++;
    }
    printf("%-36s %3d of %d boots gave a wrong second\n", name[mode], bad, runs);
    if (bad) fails++;
  }
  printf("%s\n", fails ? "FAILED" : "ALL PASSED");
  return fails ? 1 : 0;
}
