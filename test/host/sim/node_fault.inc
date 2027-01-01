// One simulated node for sim_fault.cpp: private copies of the time and net code
// (timebase.cpp, timesrc.cpp, hopseq.cpp, net.cpp), so every node keeps its own
// clock, time source state, hop set and slot map. The radio, GPS receiver and
// app layer are modelled in sim_fault.cpp. Generated per node by run_fault.sh:
//   #define NODE n3
//   #include "node_fault.inc"
#define CAT2(a, b) a##b
#define CAT(a, b) CAT2(a, b)
#define g_settings CAT(g_settings_, NODE)
#define net CAT(net_, NODE)
#define timesrc CAT(timesrc_, NODE)
#define timebase CAT(timebase_, NODE)
#define hopseq CAT(hopseq_, NODE)
#define ESP CAT(ESP_, NODE)
#include "../../../src/timebase.cpp"
#include "../../../src/hopseq.cpp"
#include "../../../src/timesrc.cpp"
#include "../../../src/net.cpp"
#include "simfault.h"

Settings g_settings;
EspClass ESP;

static void fInit(uint64_t mac, const char* name, uint16_t n, uint16_t listenSec) {
  memset(&g_settings, 0, sizeof(g_settings));
  strlcpy(g_settings.call, "W6MRR", sizeof(g_settings.call));
  strlcpy(g_settings.name, name, sizeof(g_settings.name));
  g_settings.channel = CH_DEFAULT;
  g_settings.slots = n;
  g_settings.hop = true;
  g_settings.timeMode = TimeMode::Auto;
  g_settings.netMode = NetMode::Managed;
  g_settings.listenSec = listenSec;
  g_settings.band = Band::Ism915;
  g_settings.sf = LORA_SF;
  ESP.mac = mac;
  uint8_t key[16];
  hopseq::keyFromCall(g_settings.call, key);
  hopseq::setKey(key);
  // main.cpp order
  net::begin();
  timebase::begin();
  timesrc::begin();
}
static void fLoop() {
  timesrc::loop();
  net::loop();
}
static bool fSynced() { return timebase::synced(); }
static int64_t fToNet(int64_t local) { return timebase::toNetwork(local); }
static void fPps(int64_t utc, int64_t local) { timebase::syncFromPps(utc, local); }
static uint8_t fHopCh(int64_t s) { return hopseq::channel(s, 0); }
static bool fTxAllowed(int64_t s) { return hopseq::txAllowed(s); }
static bool fBeaconing() { return timesrc::beaconing(); }
static bool fHandoverDue() { return timesrc::handoverDue(); }
static size_t fBeacon(uint8_t* p, bool handover) { return timesrc::buildPayload(p, handover); }
static void fOnBeacon(uint8_t src, const uint8_t* p, size_t plen, int64_t rx) { timesrc::onBeacon(src, p, plen, rx); }
static void fOnScout(uint8_t src, const uint8_t* p, size_t plen, int64_t rx) { timesrc::onScoutBeacon(src, p, plen, rx); }
static int fPlan(int64_t s, uint8_t* buf, size_t& len) { return (int)net::planSlot(s, buf, PKT_MAX_LEN, len); }
static size_t fOwnBeacon(int64_t s, uint8_t* buf) { return net::managerOwnSlotBeacon(s, buf, PKT_MAX_LEN); }
static void fRx(uint8_t type, uint8_t src, const uint8_t* p, size_t plen, int64_t slot, float rssi) {
  net::onPacket(type, src, p, plen, slot, rssi);
}
static void fMore(uint8_t a, int left) { net::noteMoreToSend(a, left); }
static int fRole() { return (int)net::role(); }
static uint8_t fAddr() { return net::myAddr(); }
static int fPos(int64_t s) { return net::position(s); }
static uint16_t fN() { return net::currentN(); }
static uint32_t fId() { return net::permId(); }
static uint32_t fMgrId() { return net::s_role == net::Role::Manager ? net::s_permId : net::s_mgrId; }
static int fMembers() { return net::memberCount(); }
static const char* fTsState() { return timesrc::stateName(); }
static int fTbSrc() { return (int)timebase::source(); }
static uint32_t fSteps() { return timebase::stepCount(); }
static uint8_t fNetTag() { return 0x5A; }

FaultApi CAT(fapi_, NODE) = {fInit, fLoop, fSynced, fToNet, fPps, fHopCh, fTxAllowed, fBeaconing, fHandoverDue,
                            fBeacon, fOnBeacon, fOnScout, fPlan, fOwnBeacon, fRx, fMore, fRole, fAddr, fPos, fN,
                            fId, fMgrId, fMembers, fTsState, fTbSrc, fSteps, fNetTag};
