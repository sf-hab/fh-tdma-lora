// One private copy of net.cpp per simulated node, for sim_scale.cpp (up to 100
// nodes). Like node.inc, but terminal lines go to simEvent() so the scale run
// can count rejoins, takeovers and step-downs without printing them.
#define CAT2(a, b) a##b
#define CAT(a, b) CAT2(a, b)
#define g_settings CAT(g_settings_, NODE)
#define net CAT(net_, NODE)
#define terminal CAT(terminal_, NODE)
#define ESP CAT(ESP_, NODE)
#define rangelog CAT(rangelog_, NODE)
#include "../../../src/net.cpp"
#include "simapi.h"

void simEvent(const char* line);

Settings g_settings;
EspClass ESP;
namespace terminal {
void printAsync(const char* fmt, ...) {
  char line[160];
  va_list a;
  va_start(a, fmt);
  vsnprintf(line, sizeof(line), fmt, a);
  va_end(a);
  simEvent(line);
}
void printMessage(const char*, uint8_t, const char*) {}
}  // namespace terminal
namespace rangelog {
bool on() { return false; }
void onFrame(char, int, uint32_t, const char*) {}
}  // namespace rangelog

static void apiInit(uint64_t mac, const char* name, uint16_t n) {
  memset(&g_settings, 0, sizeof(g_settings));
  strlcpy(g_settings.call, "W6MRR", sizeof(g_settings.call));
  strlcpy(g_settings.name, name, sizeof(g_settings.name));
  g_settings.slots = n;
  g_settings.hop = true;
  g_settings.timeMode = TimeMode::Auto;
  g_settings.netMode = NetMode::Managed;
  g_settings.listenSec = 20;
  ESP.mac = mac;
  net::begin();
}
static int apiPlan(int64_t s, uint8_t* buf, size_t& len) { return (int)net::planSlot(s, buf, PKT_MAX_LEN, len); }
static void apiRx(uint8_t type, uint8_t src, const uint8_t* p, size_t plen, int64_t slot) {
  net::noteRxTime(0);  // the sim gives every board the same, perfect time
  net::onPacket(type, src, p, plen, slot, -50);
}
static int apiRole() { return (int)net::role(); }
static uint8_t apiAddr() { return net::myAddr(); }
static int apiPos(int64_t s) { return net::position(s); }
static uint16_t apiN() { return net::currentN(); }
static uint32_t apiId() { return net::permId(); }
static void apiRename(const char* n) { strlcpy(g_settings.name, n, sizeof(g_settings.name)); net::restart(); }
static size_t apiOwnBeacon(int64_t s, uint8_t* buf) { return net::managerOwnSlotBeacon(s, buf, PKT_MAX_LEN); }
static void apiMore(uint8_t a, int left) { net::noteMoreToSend(a, left); }
static int apiChan(int64_t) { return 0; }
static void apiFixed(uint8_t) {}
static uint8_t apiCurCh() { return net::fixedChannel(); }
static bool apiLeave() { return net::leaveForOtherNet(); }
static int apiMembers() { return net::memberCount(); }
static void apiForceAddr(uint8_t a) { net::s_sch.myAddr = a; }

NodeApi CAT(api_, NODE) = {apiInit, net::loop, apiPlan, apiRx, apiRole, apiAddr, apiPos, apiN, apiId, apiRename, apiOwnBeacon, apiMore,
                           apiChan, apiFixed, apiCurCh, apiLeave, apiMembers, apiForceAddr};

#include "simscale.h"
static uint32_t apiMgrId() { return net::s_role == net::Role::Manager ? net::s_permId : net::s_mgrId; }
static int apiDeputy() { return net::myDeputyRank(); }
static uint8_t apiMapVer() { return net::s_mapVer; }
static bool apiOwnSlot() {
  uint8_t me = net::s_sch.myAddr;
  if (me == ADDR_NONE) return false;
  for (int p = 1; p < net::s_sch.n; p++)
    if (net::s_sch.owner[p] == me) return true;
  return false;
}
static bool apiHaveMap() { return net::s_haveMap; }
static void apiSetListen(int sec) { g_settings.listenSec = (uint16_t)sec; }
ScaleApi CAT(xapi_, NODE) = {apiMgrId, apiDeputy, apiMapVer, apiOwnSlot, apiHaveMap, apiSetListen};
