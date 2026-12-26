// Host test for link reports (links.cpp), seen from node 1. Build and run from this folder:
//   g++ -std=gnu++17 -I sim -I ../../include -I ../../src test_links.cpp ../../src/links.cpp -o lt && ./lt
#include "Arduino.h"
#include "../../src/settings.h"
#include "../../src/links.h"
#include "../../src/net.h"
#include "../../src/radio.h"
#include "../../src/bridge.h"
#include <array>
#include <initializer_list>

Settings g_settings;
EspClass ESP;
static uint32_t g_ms = 1000;
uint32_t millis() { return g_ms; }
long random(long a, long b) { return a; }
static radio::Counters g_c = {};
namespace radio { const Counters& counters() { return g_c; } }
namespace net {
Role role() { return Role::Member; }
uint8_t myAddr() { return 1; }
const char* nameFor(uint8_t a) { static char b[4][12]; static int k; char* s = b[k++ & 3]; snprintf(s, 12, "N%u", a); return s; }
}
namespace rangelog { void onHeardBy(uint8_t, float, float, uint8_t) {} }
static int g_bridgeLines = 0;
namespace bridge {
bool enabled() { return true; }
void onLinks(const char* who, int part, int parts, const char (*items)[28], int n) {
  g_bridgeLines++;
  printf("bridge LNK %s,%d/%d", who, part, parts);
  for (int i = 0; i < n; i++) printf(",%s", items[i]);
  printf("\n");
}
}
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void report(uint8_t src, uint16_t tx, std::initializer_list<std::array<uint8_t, 4>> e) {
  uint8_t p[64] = {(uint8_t)tx, (uint8_t)(tx >> 8), 0x01};
  size_t n = 3;
  for (auto& x : e) { memcpy(p + n, x.data(), 4); n += 4; }
  links::onHeard(src, -60, 8);
  links::onReport(src, p, n);
}

int main() {
  g_settings.netMode = NetMode::Managed;
  strcpy(g_settings.name, "N1");
  // Node 2: report at tx 10, then 20 more sent of which we hear 15 (+ the report).
  for (int i = 0; i < 5; i++) links::onHeard(2, -50, 10);
  report(2, 10, {{1, 55, 36, 255}});
  for (int i = 0; i < 15; i++) { g_ms += 1000; links::onHeard(2, -50, 10); }
  report(2, 30, {{1, 55, 36, 90}, {3, 70, 20, 80}});
  // Node 3 heard a little.
  links::onHeard(3, -80, 2);

  // Our own report.
  links::loop();
  uint8_t pl[PKT_PAYLOAD_MAX];
  g_c.txOk = 41;
  size_t n = links::takeReport(pl, sizeof(pl));
  CHECK(n == 3 + 2 * 4, "report length %zu", n);
  CHECK(pl[0] == 42 && pl[1] == 0, "sent count %u", pl[0] | pl[1] << 8);
  CHECK(pl[2] == 0x01, "parts byte %02X", pl[2]);
  CHECK(pl[3] == 2 && pl[4] >= 50 && pl[4] <= 55 && pl[6] == 80, "entry for node 2: addr %u rssi %u pct %u", pl[3], pl[4], pl[6]);
  CHECK(pl[7] == 3 && pl[10] == 255, "entry for node 3: addr %u pct %u", pl[7], pl[10]);
  CHECK(links::takeReport(pl, sizeof(pl)) == 0, "a second take without loop");
  links::loop();
  CHECK(links::takeReport(pl, sizeof(pl)) == 0, "next report before a minute");
  g_ms += 71000;
  links::loop();
  CHECK(links::takeReport(pl, sizeof(pl)) > 0, "no report after a minute");

  // 30 neighbours: three parts.
  for (int a = 10; a < 40; a++) links::onHeard((uint8_t)a, -70, 5);
  g_ms += 71000;
  int parts = 0;
  for (int k = 0; k < 5; k++) { links::loop(); if (links::takeReport(pl, sizeof(pl))) { parts++; CHECK((pl[2] & 15) == 3, "parts %u", pl[2] & 15); } }
  CHECK(parts == 3, "sent %d parts, want 3", parts);

  Print out;
  links::print(out, nullptr);
  links::print(out, "N2");
  CHECK(g_bridgeLines >= 4, "bridge lines %d", g_bridgeLines);

  printf("%s\n", fails ? "FAILED" : "ALL PASSED");
  return fails ? 1 : 0;
}
