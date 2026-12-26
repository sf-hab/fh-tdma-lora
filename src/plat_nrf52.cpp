// nRF52840 side of plat.h (RAK WisBlock boards). Nothing here builds for the ESP32.
#include "plat.h"
#if PLAT_NRF52
#include <nrf.h>
#include <nrf_sdm.h>
#include <nrf_soc.h>
#include <Adafruit_TinyUSB.h>  // USB serial (the terminal); also pulls the library into the build

// ---------------------------------------------------------------------------
// Microsecond clock: TIMER3, 32 bits at 1 MHz from the 32 MHz crystal, widened
// to 64 bits in software. Arduino's micros() on this core counts CPU cycles,
// which stop while the CPU sleeps, so it can't keep slot time.

static volatile uint32_t s_hi = 0;    // wraps of the 32-bit counter (every 71.6 min)
static volatile uint32_t s_last = 0;  // last reading, to see a wrap

static bool softDeviceOn() {
  uint8_t en = 0;
  sd_softdevice_is_enabled(&en);
  return en;
}

static void startCrystal() {
  if (softDeviceOn()) {
    sd_clock_hfclk_request();  // the SoftDevice owns the clock block: ask it
    return;
  }
  NRF_CLOCK->EVENTS_HFCLKSTARTED = 0;
  NRF_CLOCK->TASKS_HFCLKSTART = 1;
  for (int i = 0; i < 10000 && !NRF_CLOCK->EVENTS_HFCLKSTARTED; i++) delayMicroseconds(10);
}

namespace plat {

void begin() {
  startCrystal();  // TIMER3 then runs from the crystal (+-20 ppm), not the 1.5 % RC
  NRF_TIMER3->TASKS_STOP = 1;
  NRF_TIMER3->MODE = TIMER_MODE_MODE_Timer;
  NRF_TIMER3->BITMODE = TIMER_BITMODE_BITMODE_32Bit;
  NRF_TIMER3->PRESCALER = 4;  // 16 MHz / 2^4 = 1 MHz
  NRF_TIMER3->TASKS_CLEAR = 1;
  NRF_TIMER3->TASKS_START = 1;
}

void onSoftDeviceEnabled() { startCrystal(); }

uint64_t chipId() { return ((uint64_t)NRF_FICR->DEVICEID[1] << 32) | NRF_FICR->DEVICEID[0]; }

void restart() { NVIC_SystemReset(); }

}  // namespace plat

int64_t esp_timer_get_time() {
  // PRIMASK for a few instructions: the capture register and the wrap count are
  // shared by tasks and interrupts.
  uint32_t pm = __get_PRIMASK();
  __disable_irq();
  NRF_TIMER3->TASKS_CAPTURE[0] = 1;
  uint32_t lo = NRF_TIMER3->CC[0];
  if (lo < s_last) s_hi = s_hi + 1;
  s_last = lo;
  uint32_t hi = s_hi;
  __set_PRIMASK(pm);
  return (int64_t)(((uint64_t)hi << 32) | lo);
}

#endif  // PLAT_NRF52

#if PLAT_NRF52
#include "wdt.h"
namespace wdt {
volatile uint8_t g_watched = 0, g_seen = 0;
}
#endif
