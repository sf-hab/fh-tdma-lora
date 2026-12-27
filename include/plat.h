#pragma once
// Processor layer. Most boards are an ESP32; the RAK WisBlock boards (RAK4631,
// RAK3401 1 W kit) are an nRF52840 and the Ebyte E77 is an STM32WLE5 (Cortex-M4
// with the sub-GHz radio on the chip). The rest of the firmware is written
// against the ESP32 names (esp_timer_get_time, portENTER_CRITICAL,
// xTaskCreatePinnedToCore, Preferences, mbedtls_sha256). On the other
// processors this header provides the same names, so the shared code stays as it is.
#include <Arduino.h>

#if !defined(ARDUINO_ARCH_NRF52) && !defined(ARDUINO_ARCH_STM32)
// ESP32 (and the host tests' stubs, which stand in for it).
#define PLAT_ESP32 1
#define PLAT_NRF52 0
#define PLAT_STM32 0
#include <esp_timer.h>

namespace plat {
inline void begin() {}
inline uint64_t chipId() { return ESP.getEfuseMac(); }
inline void restart() { ESP.restart(); }
inline const char* name() { return "ESP32"; }
}  // namespace plat

#else
#define PLAT_ESP32 0
#if defined(ARDUINO_ARCH_NRF52)
#define PLAT_NRF52 1
#define PLAT_STM32 0
#include <FreeRTOS.h>
#include <queue.h>
#include <task.h>

namespace plat {
// Starts the 1 MHz clock behind esp_timer_get_time() (TIMER3, from the 32 MHz
// crystal). Call first thing in setup().
void begin();
uint64_t chipId();  // FICR device id (unique per chip)
void restart();
inline const char* name() { return "nRF52840"; }
// Bluetooth switched the SoftDevice on: ask it to keep the crystal running.
void onSoftDeviceEnabled();
}  // namespace plat
#else
// STM32WLE5 (Ebyte E77): STM32duino core + the STM32FreeRTOS library.
#define PLAT_NRF52 0
#define PLAT_STM32 1
#include <STM32FreeRTOS.h>

namespace plat {
// Starts the 1 MHz clock behind esp_timer_get_time() (TIM2, from the radio's
// 32 MHz TCXO or crystal). Call first thing in setup().
void begin();
uint64_t chipId();  // the 96-bit unique device id, folded to 64 bits
void restart();
inline const char* name() { return "STM32WLE5"; }
// What the 32 MHz oscillator turned out to be at boot: "TCXO" (newer E77
// modules), "crystal" (older ones) or "none" (running on the internal MSI,
// timing poor). The radio is told the same.
const char* clockSource();
float tcxoVolts();  // TCXO supply for the radio (0 = crystal)
// Runs setup()'s work and then loop() in a FreeRTOS task: the STM32 core has no
// scheduler running until vTaskStartScheduler(). Never returns.
void startTasks(void (*setupFn)(), void (*loopFn)());
// Arduino's random() on this core is newlib's random(), whose state is per
// FreeRTOS task and starts the same on every board. Call this at the start of
// each task that draws random numbers: it seeds that task's state from the chip
// id and the microsecond clock.
void seedRandom();
// Restart into the chip's ROM serial bootloader (USB port, 115200 8E1), for
// flashing over USB on boards without a BOOT button. Never returns.
void enterBootloader();
}  // namespace plat
#endif

// Microseconds since boot, 64 bits (never wraps), safe in interrupts.
int64_t esp_timer_get_time();

#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif

// ESP32 critical sections take a spinlock argument; these FreeRTOS ports take
// none (one core). Variadic, so FreeRTOS's own portENTER_CRITICAL() calls
// still work. These mask FreeRTOS-level interrupts only, never the SoftDevice's.
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#undef portENTER_CRITICAL
#undef portEXIT_CRITICAL
#define portENTER_CRITICAL(...) vPortEnterCritical()
#define portEXIT_CRITICAL(...) vPortExitCritical()
#undef portYIELD_FROM_ISR
#define portYIELD_FROM_ISR(...) portYIELD()

// ESP32 stack sizes are bytes, FreeRTOS here counts 32-bit words; one core.
inline BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char* name, uint32_t stackBytes,
                                          void* arg, UBaseType_t prio, TaskHandle_t* handle, BaseType_t) {
  return xTaskCreate(fn, name, (configSTACK_DEPTH_TYPE)(stackBytes / 4), arg, prio, handle);
}

// One-shot SHA-256 with mbedtls's signature (src/sha256.cpp).
int mbedtls_sha256(const unsigned char* in, size_t len, unsigned char out[32], int is224);

// The ESP32 sets the CPU clock in power save; the nRF52840 runs at 64 MHz and
// the STM32WLE5 at 48 MHz, and both sleep between interrupts on their own.
inline bool setCpuFrequencyMhz(uint32_t) { return true; }
inline uint32_t getCpuFrequencyMhz() { return PLAT_NRF52 ? 64 : 48; }

#endif
