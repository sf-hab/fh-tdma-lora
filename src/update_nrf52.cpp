// Firmware update over Bluetooth: ESP32 only so far (update.cpp). The RAK
// boards update over USB (their bootloader), see docs/boards.md.
#include "plat.h"
#ifdef ARDUINO_ARCH_NRF52
#include "update.h"

namespace update {
void begin(bool) {}
void loop() {}
bool active() { return false; }
void onBlePacket(const uint8_t*, size_t) {}
void onBleDisconnect() {}
void printStatus(Print& out) {
  out.print("Update: over Bluetooth not available on this board yet; update over USB\r\n");
}
void abort(const char*) {}
}  // namespace update
#endif  // ARDUINO_ARCH_NRF52
