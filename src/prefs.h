#pragma once
// Saved settings. ESP32: the SDK's Preferences (NVS). nRF52840: the same calls
// over the internal flash file system (LittleFS), one file per namespace,
// written when end() is called after a change. STM32WLE5: the same, in two
// flash pages at the top of flash (prefs_stm32.cpp).
#include "plat.h"

#if PLAT_ESP32
#include <Preferences.h>
#else
#include <string.h>

class Preferences {
 public:
  bool begin(const char* ns, bool readOnly = false);
  void end();
  bool clear();
  bool remove(const char* key);
  bool isKey(const char* key) { return find(key) >= 0; }

  size_t putBytes(const char* key, const void* v, size_t len) { return set(key, v, len) ? len : 0; }
  size_t putString(const char* key, const char* v) { return putBytes(key, v, strlen(v) + 1); }
  size_t putBool(const char* key, bool v) { uint8_t b = v; return putBytes(key, &b, 1); }
  size_t putChar(const char* key, int8_t v) { return putBytes(key, &v, 1); }
  size_t putUChar(const char* key, uint8_t v) { return putBytes(key, &v, 1); }
  size_t putUShort(const char* key, uint16_t v) { return putBytes(key, &v, 2); }
  size_t putULong(const char* key, uint32_t v) { return putBytes(key, &v, 4); }

  size_t getBytes(const char* key, void* buf, size_t max);
  size_t getString(const char* key, char* buf, size_t max);
  bool getBool(const char* key, bool d = false) { uint8_t b; return getBytes(key, &b, 1) == 1 ? b != 0 : d; }
  int8_t getChar(const char* key, int8_t d = 0) { int8_t v; return getBytes(key, &v, 1) == 1 ? v : d; }
  uint8_t getUChar(const char* key, uint8_t d = 0) { uint8_t v; return getBytes(key, &v, 1) == 1 ? v : d; }
  uint16_t getUShort(const char* key, uint16_t d = 0) { uint16_t v; return getBytes(key, &v, 2) == 2 ? v : d; }
  uint32_t getULong(const char* key, uint32_t d = 0) { uint32_t v; return getBytes(key, &v, 4) == 4 ? v : d; }

 private:
  // The whole namespace in RAM between begin() and end(): records of
  // [key length][key][value length (2 bytes)][value].
  static const size_t CAP = 1536;
  uint8_t m_buf[CAP];
  size_t m_len = 0;
  char m_path[24] = {0};
  bool m_open = false, m_ro = true, m_dirty = false;
  int find(const char* key);            // offset of the record, or -1
  void trimTorn();                      // drop a partly written last record
  bool set(const char* key, const void* v, size_t len);
};
#endif
