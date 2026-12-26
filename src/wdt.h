#pragma once
// Task watchdog: the radio task and the Arduino loop must check in at least
// every WDT_TIMEOUT_S seconds, or the board reboots (unattended nodes, balloons).
#include "plat.h"

#define WDT_TIMEOUT_S 15  // a CW + RTTY station ID blocks the radio task for up to ~10 s (reset in between)

#if PLAT_ESP32
#include <esp_task_wdt.h>

namespace wdt {
inline void kickLoop() {}  // the Arduino core feeds the loop's watchdog itself (enableLoopWDT)
inline void begin() {
#if ESP_IDF_VERSION_MAJOR >= 5
  esp_task_wdt_config_t cfg = {};
  cfg.timeout_ms = WDT_TIMEOUT_S * 1000;
  cfg.idle_core_mask = 0;
  cfg.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&cfg) != ESP_OK) esp_task_wdt_init(&cfg);
#else
  // Already running from boot on most Arduino builds; then this just fails harmlessly.
  esp_task_wdt_init(WDT_TIMEOUT_S, true);
#endif
}
}  // namespace wdt
#else
// nRF52840: one hardware watchdog. Each watched task checks in; the watchdog
// is fed only once all of them have, so a stuck radio task or loop still
// resets the board. Once started it can't be stopped until the next reset.
#include <nrf.h>

namespace wdt {
enum : uint8_t { LOOP = 1, RADIO = 2 };
extern volatile uint8_t g_watched, g_seen;
inline void kick(uint8_t who) {
  uint8_t seen = g_seen | who;
  if ((seen & g_watched) == g_watched) {
    NRF_WDT->RR[0] = WDT_RR_RR_Reload;
    seen = 0;
  }
  g_seen = seen;
}
inline void watch(uint8_t who) {
  g_watched |= who;
  kick(who);
}
inline void kickLoop() { kick(LOOP); }
inline void begin() {
  if (!(NRF_WDT->RUNSTATUS & 1)) {  // still running after a soft reset: keep its settings
    NRF_WDT->CONFIG = WDT_CONFIG_SLEEP_Msk;  // keeps counting while asleep, pauses under a debugger
    NRF_WDT->CRV = WDT_TIMEOUT_S * 32768;
    NRF_WDT->RREN = 1;
    NRF_WDT->TASKS_START = 1;
  }
  NRF_WDT->RR[0] = WDT_RR_RR_Reload;
}
}  // namespace wdt

// The ESP32 names used by the radio task and setup().
#define esp_task_wdt_add(task) wdt::watch(wdt::RADIO)
#define esp_task_wdt_reset() wdt::kick(wdt::RADIO)
inline void enableLoopWDT() { wdt::watch(wdt::LOOP); }
#endif
