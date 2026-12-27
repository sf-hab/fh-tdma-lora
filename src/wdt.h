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
// nRF52840 and STM32WLE5: one hardware watchdog. Each watched task checks in;
// the watchdog is fed only once all of them have, so a stuck radio task or loop
// still resets the board. Once started it can't be stopped until the next reset.
#if PLAT_NRF52
#include <nrf.h>
#define WDT_FEED() (NRF_WDT->RR[0] = WDT_RR_RR_Reload)
#else
#define WDT_FEED() (IWDG->KR = 0xAAAA)
#endif

namespace wdt {
enum : uint8_t { LOOP = 1, RADIO = 2 };
extern volatile uint8_t g_watched, g_seen;
inline void kick(uint8_t who) {
  uint8_t seen = g_seen | who;
  if ((seen & g_watched) == g_watched) {
    WDT_FEED();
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
#if PLAT_STM32
  // Independent watchdog on the ~32 kHz LSI: /256 = 125 Hz, WDT_TIMEOUT_S * 125
  // counts (the LSI is only good to ~10 %, so the timeout is roughly 14-17 s).
  IWDG->KR = 0xCCCC;  // start (also starts the LSI)
  IWDG->KR = 0x5555;  // unlock PR and RLR
  IWDG->PR = 6;       // /256
  IWDG->RLR = WDT_TIMEOUT_S * 125;
  for (int i = 0; i < 100000 && IWDG->SR; i++) {}  // wait for the registers to take
  IWDG->KR = 0xAAAA;
#else
  if (!(NRF_WDT->RUNSTATUS & 1)) {  // still running after a soft reset: keep its settings
    NRF_WDT->CONFIG = WDT_CONFIG_SLEEP_Msk;  // keeps counting while asleep, pauses under a debugger
    NRF_WDT->CRV = WDT_TIMEOUT_S * 32768;
    NRF_WDT->RREN = 1;
    NRF_WDT->TASKS_START = 1;
  }
  NRF_WDT->RR[0] = WDT_RR_RR_Reload;
#endif
}
}  // namespace wdt

// The ESP32 names used by the radio task and setup().
#define esp_task_wdt_add(task) wdt::watch(wdt::RADIO)
#define esp_task_wdt_reset() wdt::kick(wdt::RADIO)
inline void enableLoopWDT() { wdt::watch(wdt::LOOP); }
#endif
