// Boards without Bluetooth (Ebyte E77, STM32WLE5): the terminal is USB serial only.
#include "plat.h"
#if PLAT_STM32
#include "bleterm.h"

namespace ble {
void begin() {}
void loop() {}
bool running() { return false; }
bool connected() { return false; }
void write(const uint8_t*, size_t) {}
int available() { return 0; }
int read() { return -1; }
bool updateNotify(const uint8_t*, size_t) { return false; }
void printStatus(Print& out) { out.print("Bluetooth: not on this board (STM32WLE5 has no Bluetooth radio)\r\n"); }
}  // namespace ble
#endif  // PLAT_STM32
