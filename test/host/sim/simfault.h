#pragma once
#include <cstdint>
#include <cstddef>
// Per-node entry points for sim_fault.cpp (node_fault.inc).
struct FaultApi {
  void (*init)(uint64_t mac, const char* name, uint16_t n, uint16_t listenSec);
  void (*loop)();                                     // timesrc::loop + net::loop
  bool (*synced)();
  int64_t (*toNet)(int64_t local);                    // timebase::toNetwork
  void (*pps)(int64_t utcUs, int64_t localUs);        // gps.cpp: PPS edge paired with NMEA time
  uint8_t (*hopCh)(int64_t slot);
  bool (*txAllowed)(int64_t slot);
  bool (*beaconing)();
  bool (*handoverDue)();
  size_t (*beacon)(uint8_t* payload, bool handover);  // timesrc::buildPayload
  void (*onBeacon)(uint8_t src, const uint8_t* p, size_t plen, int64_t rxLocal);
  void (*onScout)(uint8_t src, const uint8_t* p, size_t plen, int64_t rxLocal);
  int (*plan)(int64_t s, uint8_t* buf, size_t& len);
  size_t (*ownBeacon)(int64_t s, uint8_t* buf);
  void (*rx)(uint8_t type, uint8_t src, const uint8_t* p, size_t plen, int64_t slot, float rssi);
  void (*more)(uint8_t addr, int left);
  int (*role)();
  uint8_t (*addr)();
  int (*pos)(int64_t s);
  uint16_t (*n)();
  uint32_t (*id)();
  uint32_t (*mgrId)();     // manager it follows (its own ID as manager, 0 = none)
  int (*members)();
  const char* (*tsState)();
  int (*tbSrc)();          // timebase::Src
  uint32_t (*steps)();     // clock steps since boot
  uint8_t (*netTag)();
};
