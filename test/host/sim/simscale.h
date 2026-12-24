#pragma once
#include <cstdint>
// Extra per-node hooks for sim_scale.cpp (node_scale.inc).
struct ScaleApi {
  uint32_t (*mgrId)();   // manager it follows (its own ID when manager, 0 = none)
  int (*deputyRank)();   // 1-3 when it is a deputy, else 0
  uint8_t (*mapVer)();   // slot map version it holds
  bool (*ownSlot)();
  bool (*haveMap)();     // holds a complete slot map
  void (*setListen)(int sec);  // set listen: wait before starting a net of its own     // its own address has a position in the map it holds
};
