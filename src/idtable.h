#pragma once
// Per-node tables indexed by an 8-bit node address (0-255). On the ESP32 and
// nRF52840 each table is a plain array of 256 entries. The STM32WLE5 (Ebyte E77)
// has 64 KB of RAM, too little for that, so there a table keeps only
// NODE_TABLE_CAP entries and reuses the least recently used one when a new
// address comes along: a net larger than that loses the oldest nodes' figures
// (signal, positions, link stats) on that board only. The net itself (slots,
// directory) doesn't depend on these tables.
//
//   at(id)   the entry for id, zeroed and kept if it is new (for writing)
//   get(id)  the entry for id, or a zeroed entry if id has none (for reading)
//   clear()  forget everything
#include <stdint.h>
#include <string.h>

#ifndef NODE_TABLE_CAP
#define NODE_TABLE_CAP 256
#endif

template <typename T, int CAP = NODE_TABLE_CAP, bool FULL = (CAP >= 256)>
class IdTable;

// Every address has its entry.
template <typename T, int CAP>
class IdTable<T, CAP, true> {
 public:
  T& at(uint8_t id) { return m_v[id]; }
  const T& get(uint8_t id) const { return m_v[id]; }
  void clear() { memset((void*)m_v, 0, sizeof(m_v)); }

 private:
  T m_v[256] = {};
};

// CAP entries, least recently used reused.
template <typename T, int CAP>
class IdTable<T, CAP, false> {
 public:
  IdTable() { clear(); }
  T& at(uint8_t id) {
    uint8_t s = m_slot[id];
    if (s == NONE) {
      s = 0;
      for (int i = 1; i < CAP; i++)
        if (m_use[i] < m_use[s]) s = (uint8_t)i;  // never used (0) or least recently used
      if (m_use[s]) m_slot[m_id[s]] = NONE;
      m_slot[id] = s;
      m_id[s] = id;
      memset((void*)&m_v[s], 0, sizeof(T));
    }
    m_use[s] = ++m_clock;
    return m_v[s];
  }
  const T& get(uint8_t id) const {
    uint8_t s = m_slot[id];
    return s == NONE ? m_zero : m_v[s];
  }
  void clear() {
    memset(m_slot, NONE, sizeof(m_slot));
    memset(m_use, 0, sizeof(m_use));
    memset((void*)m_v, 0, sizeof(m_v));
    m_clock = 0;
  }

 private:
  static const uint8_t NONE = 0xFF;
  static_assert(CAP < 255, "slot numbers are 8 bits, 0xFF = none");
  uint8_t m_slot[256];
  uint8_t m_id[CAP];
  uint32_t m_use[CAP];
  uint32_t m_clock = 0;
  T m_v[CAP];
  T m_zero = {};
};
