#pragma once
// Processor layer. Every board so far is an ESP32; the RAK WisBlock boards
// (RAK4631, RAK3401 1 W kit) are an nRF52840. The rest of the firmware is
// written against the ESP32 names (esp_timer_get_time, portENTER_CRITICAL,
// xTaskCreatePinnedToCore, Preferences, mbedtls_sha256). On the nRF52840 this
// header provides the same names, so the shared code stays as it is.
#include <Arduino.h>

#if !defined(ARDUINO_ARCH_NRF52)
// ESP32 (and the host tests' stubs, which stand in for it).
#define PLAT_ESP32 1
#define PLAT_NRF52 0
#include <esp_timer.h>

namespace plat {
inline void begin() {}
inline uint64_t chipId() { return ESP.getEfuseMac(); }
inline void restart() { ESP.restart(); }
inline const char* name() { return "ESP32"; }
}  // namespace plat

#else
#define PLAT_ESP32 0
#define PLAT_NRF52 1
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

// Microseconds since boot, 64 bits (never wraps), safe in interrupts.
int64_t esp_timer_get_time();

#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif

// ESP32 critical sections take a spinlock argument; the nRF52's FreeRTOS port
// takes none (one core). Variadic, so FreeRTOS's own portENTER_CRITICAL() calls
// still work. These mask FreeRTOS-level interrupts only, never the SoftDevice's.
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#undef portENTER_CRITICAL
#undef portEXIT_CRITICAL
#define portENTER_CRITICAL(...) vPortEnterCritical()
#define portEXIT_CRITICAL(...) vPortExitCritical()
#undef portYIELD_FROM_ISR
#define portYIELD_FROM_ISR(...) portYIELD()

// ESP32 stack sizes are bytes, FreeRTOS on the nRF52 counts 32-bit words; one core.
inline BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char* name, uint32_t stackBytes,
                                          void* arg, UBaseType_t prio, TaskHandle_t* handle, BaseType_t) {
  return xTaskCreate(fn, name, (configSTACK_DEPTH_TYPE)(stackBytes / 4), arg, prio, handle);
}

// One-shot SHA-256 with mbedtls's signature (src/sha256.cpp).
int mbedtls_sha256(const unsigned char* in, size_t len, unsigned char out[32], int is224);

// The ESP32 sets the CPU clock in power save; the nRF52840 runs at 64 MHz and
// sleeps between interrupts on its own.
inline bool setCpuFrequencyMhz(uint32_t) { return true; }
inline uint32_t getCpuFrequencyMhz() { return 64; }

#endif
