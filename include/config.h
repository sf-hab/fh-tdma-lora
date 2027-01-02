#pragma once
#ifdef ARDUINO
#include "plat.h"  // processor layer: ESP32 or nRF52840
#endif
// Board pins and radio defaults. Check the pins against your board revision.

#if defined(BOARD_HELTEC_V3)
// ---- Heltec WiFi LoRa 32 V3 / V3.2 (ESP32-S3 + SX1262) ----
#define RADIO_SX1262
#define PIN_LORA_SCK   9
#define PIN_LORA_MISO  11
#define PIN_LORA_MOSI  10
#define PIN_LORA_CS    8
#define PIN_LORA_RST   12
#define PIN_LORA_BUSY  13
#define PIN_LORA_DIO1  14
#define LORA_TCXO_V    1.8f
#define PIN_LED        35
// GPS TX -> GPIO1, GPS PPS -> GPIO7. GPS RX not wired (the GPS needs no commands).
// GPIO1 also feeds the battery divider, a light load the GPS TX drives easily.
// GPIO47/48 also work. The `pinscan` command shows which GPIO a wire is on.
// These are defaults: `set gps <rx> <tx> <pps>` changes them at run time (reboot to apply).
#define PIN_GPS_RX     1
#define PIN_GPS_TX     -1
#define PIN_GPS_PPS    7
#define PIN_SLOT_DEBUG 19           // high at slot start, low once retuned (scope test)
#define PIN_OLED_SDA   17
#define PIN_OLED_SCL   18
#define PIN_OLED_RST   21
#define PIN_VEXT       36           // LOW powers the OLED
// External pins follow Heltec's V3 guide: GPIO 1, 2, 4, 5, 6, 7, 19, 20, 47, 48.
// GPIO26 and 33-38 are flash/SubSPI, 43/44 are USB serial, 46 is a strapping pin.
// Audio: INMP441 mic VDD 3V3, GND, L/R -> GND (left channel). An SPH0645 uses the same
// pins (BCLK, LRCL, DOUT; SEL -> GND) with `audio mictype sph0645`.
#define HAS_AUDIO      1
#define PIN_MIC_SCK    4            // INMP441 SCK / SPH0645 BCLK (I2S bit clock)
#define PIN_MIC_WS     5            // INMP441 WS / SPH0645 LRCL (word select)
#define PIN_MIC_SD     2            // INMP441 SD / SPH0645 DOUT (data out of the mic)
// Audio out: MAX98357A I2S amp sharing the mic's clocks (BCLK = GPIO4, LRC = GPIO5,
// DIN = PIN_AUDIO_OUT). Set AUDIO_OUT_I2S to 0 for sigma-delta on PIN_AUDIO_OUT into an RC filter.
#define AUDIO_OUT_I2S  1
#define PIN_AUDIO_OUT  6            // MAX98357A DIN (or sigma-delta out with AUDIO_OUT_I2S 0)
#define PIN_PTT        20           // push-to-talk switch to GND (internal pull-up)
#elif defined(BOARD_HELTEC_V2)
// ---- Heltec WiFi LoRa 32 V2 (ESP32 + SX1276) ----
#define PIN_LORA_SCK   5
#define PIN_LORA_MISO  19
#define PIN_LORA_MOSI  27
#define PIN_LORA_CS    18
#define PIN_LORA_RST   14
#define PIN_LORA_DIO0  26
#define PIN_LORA_DIO1  35
#define PIN_LED        25
// GPS TX -> GPIO23, ESP32 GPIO17 -> GPS RX, GPS PPS -> GPIO39.
// GPIO 4/15/16 are the OLED and 34/35 are LoRa DIO lines, so they are avoided.
#define PIN_GPS_RX     23
#define PIN_GPS_TX     17
#define PIN_GPS_PPS    39
#define PIN_SLOT_DEBUG 13
#define PIN_OLED_SDA   4
#define PIN_OLED_SCL   15
#define PIN_OLED_RST   16
#define PIN_VEXT       21           // LOW powers the OLED
#elif defined(BOARD_TBEAM)
// ---- LilyGO T-Beam v1.0 / v1.1 / v1.2 (ESP32, SX1276 or SX1262, built-in GPS) ----
// The PMU (AXP192, or AXP2101 on v1.2) powers the radio and GPS; src/pmu.cpp turns them on.
#if defined(TBEAM_SX1262)
#define RADIO_SX1262
#define PIN_LORA_BUSY  32
#define LORA_TCXO_V    1.8f
#else
#define PIN_LORA_DIO0  26
#endif
#define PIN_LORA_SCK   5
#define PIN_LORA_MISO  19
#define PIN_LORA_MOSI  27
#define PIN_LORA_CS    18
#define PIN_LORA_RST   23
#define PIN_LORA_DIO1  33
#define PIN_LED        4
// Built-in NEO-6M / NEO-M8N: GPS TX -> GPIO34, GPIO12 -> GPS RX, PPS -> GPIO37.
#define PIN_GPS_RX     34
#define PIN_GPS_TX     12
#define PIN_GPS_PPS    37
#define PIN_SLOT_DEBUG 25
#define PIN_OLED_SDA   21           // shared with the PMU
#define PIN_OLED_SCL   22
#define PIN_OLED_RST   -1
#define PIN_VEXT       -1
#elif defined(BOARD_TBEAM_SUPREME)
// ---- LilyGO T-Beam Supreme (ESP32-S3 + SX1262, built-in GPS, SH1106 OLED) ----
// Pins from LilyGO's LilyGo-LoRa-Series utilities.h (T_BEAM_S3_SUPREME_SX1262).
// The AXP2101 power chip (on its own I2C bus, SDA 42 / SCL 41) powers the radio
// (ALDO3) and GPS (ALDO4); src/pmu.cpp turns them on. The terminal is the S3's native USB.
#define RADIO_SX1262
#define PIN_LORA_SCK   12
#define PIN_LORA_MISO  13
#define PIN_LORA_MOSI  11
#define PIN_LORA_CS    10
#define PIN_LORA_RST   5
#define PIN_LORA_BUSY  4
#define PIN_LORA_DIO1  1
#define LORA_DIO2_RF_SWITCH
#define LORA_TCXO_V    1.8f
#define PIN_LED        -1           // no user LED (the red one is the charge LED)
// Built-in GPS (L76K or u-blox MAX-M10S, both 9600 baud from the factory):
// GPS TX -> GPIO9, GPIO8 -> GPS RX, PPS -> GPIO6. GPIO7 is the GPS wake line, held high.
#define PIN_GPS_RX     9
#define PIN_GPS_TX     8
#define PIN_GPS_PPS    6
#define PIN_GPS_WAKE   7
#define PIN_SLOT_DEBUG -1           // no slot pulse (header pin use not checked yet)
#define PIN_OLED_SDA   17           // SH1106 OLED (and the QMC6310 compass)
#define PIN_OLED_SCL   18
#define PIN_OLED_RST   -1
#define PIN_VEXT       -1
#define OLED_SH1106
#define PIN_PMU_SDA    42           // AXP2101 and PCF8563 RTC
#define PIN_PMU_SCL    41
#elif defined(BOARD_XIAO_S3_WIO)
// ---- Seeed XIAO ESP32-S3 + Wio-SX1262 kit (862-930 MHz) ----
// The terminal is the S3's native USB. Pins are GPIO numbers (XIAO pad names in brackets).
#define RADIO_SX1262
#define PIN_LORA_SCK   7            // D8
#define PIN_LORA_MISO  8            // D9
#define PIN_LORA_MOSI  9            // D10
#define PIN_LORA_CS    41
#define PIN_LORA_RST   42
#define PIN_LORA_BUSY  40
#define PIN_LORA_DIO1  39
#define PIN_LORA_RXEN  38           // RF switch: RX enable (DIO2 drives TX)
#define LORA_DIO2_RF_SWITCH
#define LORA_TCXO_V    1.8f
#define PIN_LED        21           // user LED, on when low
#define LED_ACTIVE_LOW
// GPS on the XIAO UART pads: GPS TX -> GPIO44 (D7), GPIO43 (D6) -> GPS RX, PPS -> GPIO1 (D0).
#define PIN_GPS_RX     44
#define PIN_GPS_TX     43
#define PIN_GPS_PPS    1
#ifdef XIAO_VOICE
// Voice build (env xiao_s3_wio_voice): the last five free pads go to audio, so
// no OLED and no slot debug output. INMP441 mic VDD 3V3, GND, L/R -> GND, or an SPH0645
// on the same pads (SEL -> GND) with `audio mictype sph0645`.
// MAX98357A amp VIN 5V (or 3V3), GND, BCLK/LRC shared with the mic's clocks.
#define PIN_SLOT_DEBUG -1
#define PIN_OLED_SDA   -1
#define PIN_OLED_SCL   -1
#define PIN_OLED_RST   -1
#define PIN_VEXT       -1
#define HAS_AUDIO      1
#define PIN_MIC_SCK    4            // D3: INMP441 SCK + MAX98357A BCLK
#define PIN_MIC_WS     5            // D4: INMP441 WS  + MAX98357A LRC
#define PIN_MIC_SD     2            // D1: INMP441 SD
#define AUDIO_OUT_I2S  1
#define PIN_AUDIO_OUT  6            // D5: MAX98357A DIN
#define PIN_PTT        3            // D2: push-to-talk switch to GND (internal pull-up)
#else
#define PIN_SLOT_DEBUG 2            // D1
#define PIN_OLED_SDA   5            // D4, the expansion board's OLED (optional)
#define PIN_OLED_SCL   6            // D5
#define PIN_OLED_RST   -1
#define PIN_VEXT       -1
#endif
#elif defined(BOARD_E22_ESP32)
// ---- Ebyte E22-400M22S (SX1262, 410-493 MHz, TCXO) wired to an ESP32 DevKitC ----
// A 400 MHz module: only the 70cm amateur band (Part 97) suits its RF filter, so this
// build starts on `band 70cm` and refuses 915/33cm. Suggested wiring (change to taste):
//   E22 SCK 18, MISO 19, MOSI 23, NSS 5, NRST 27, BUSY 26, DIO1 33, RXEN 14, TXEN 13,
//   VCC 3.3 V (the module draws ~110 mA at 22 dBm), GND. Leave DIO2 unconnected.
#define RADIO_SX1262
#define PIN_LORA_SCK   18
#define PIN_LORA_MISO  19
#define PIN_LORA_MOSI  23
#define PIN_LORA_CS    5
#define PIN_LORA_RST   27
#define PIN_LORA_BUSY  26
#define PIN_LORA_DIO1  33
#define PIN_LORA_RXEN  14
#define PIN_LORA_TXEN  13
#define LORA_TCXO_V    1.8f
#define BAND_70CM_ONLY
#define PIN_LED        2            // DevKitC blue LED
// GPS TX -> GPIO16, GPIO17 -> GPS RX, PPS -> GPIO4.
#define PIN_GPS_RX     16
#define PIN_GPS_TX     17
#define PIN_GPS_PPS    4
#define PIN_SLOT_DEBUG 25
#define PIN_OLED_SDA   21           // optional SSD1306
#define PIN_OLED_SCL   22
#define PIN_OLED_RST   -1
#define PIN_VEXT       -1
#elif defined(BOARD_E77)
// ---- Ebyte E77-400M22S (STM32WLE5CC: Cortex-M4 at 48 MHz + SX126x-class radio on the
// chip, 410-510 MHz, 22 dBm) on Ebyte's E77-400MBL-01 board ----
// A 400 MHz module: 70cm (Part 97) only, like the E22. Pin numbers are the STM32 core's
// digital pin numbers: PA0-PA15 = 0-15, PB0 = 16, PB2 = 17, PB3 = 18, PB4 = 19, PB5 = 20,
// PB6 = 21, PB7 = 22, PB8 = 23, PB12 = 24, PC13 = 25, PC14 = 26, PC15 = 27, PH3 = 28.
// `set gps` also takes the names (PB7). The terminal is the board's USB port (CH340 on PA2/PA3).
// No OLED, no Bluetooth, no voice, no firmware update over Bluetooth on this build.
#define RADIO_SX1262
#define PIN_LORA_TXEN  6            // PA6, inside the module: RF switch TX enable
#define PIN_LORA_RXEN  7            // PA7: RF switch RX enable
#define LORA_TCXO_V    1.8f         // replaced at boot by what the clock setup found (plat_stm32.cpp)
#define BAND_70CM_ONLY
#define PIN_LED        19           // PB4: LED1 on the MBL board
// GPS TX -> PB7 (USART1 RX), PB6 (USART1 TX) -> GPS RX, PPS -> PB12.
// USART1 can only use PB7 or PA10 for its RX: `set gps` refuses other rx pins.
#define PIN_GPS_RX     22           // PB7
#define PIN_GPS_TX     21           // PB6
#define PIN_GPS_PPS    24           // PB12
#define PIN_SLOT_DEBUG -1
#define PIN_OLED_SDA   -1
#define PIN_OLED_SCL   -1
#define PIN_OLED_RST   -1
#define PIN_VEXT       -1
#define PIN_SAFE_BTN   -1           // the board's buttons aren't confirmed yet: no safe mode
#elif defined(BOARD_RAK4631) || defined(BOARD_RAK3401_1W)
// ---- RAK WisBlock (nRF52840): RAK4631/RAK4630 core, or the 1 W kit (RAK3401 core +
// RAK13302 SX1262 + SKY66122 amplifier in the IO slot), on a RAK19007/19003 base ----
// Pin numbers are the nRF52840's (P0.n = n, P1.n = 32 + n), as RAK's WB_IO names map them.
// The terminal is the nRF52840's native USB. No OLED on these builds.
#define RADIO_SX1262
#if defined(BOARD_RAK4631)
// The SX1262 inside the RAK4630 module.
#define PIN_LORA_SCK   43
#define PIN_LORA_MISO  45
#define PIN_LORA_MOSI  44
#define PIN_LORA_CS    42
#define PIN_LORA_RST   38
#define PIN_LORA_BUSY  46
#define PIN_LORA_DIO1  47
#define PIN_LORA_PWR   37           // high powers the radio (antenna switch supply)
#else
// RAK13302 in the IO slot, on the IO slot's SPI (WB_SPI) and WB_IO3..6.
#define PIN_LORA_SCK   3
#define PIN_LORA_MISO  29
#define PIN_LORA_MOSI  30
#define PIN_LORA_CS    26
#define PIN_LORA_RST   4            // WB_IO4
#define PIN_LORA_BUSY  9            // WB_IO5 (an NFC pin, used as GPIO)
#define PIN_LORA_DIO1  10           // WB_IO6 (an NFC pin, used as GPIO)
#define PIN_LORA_PWR   21           // WB_IO3: high powers the module and its amplifier
// The SKY66122 adds about 8 dB: RAK's table gives 9 dBm out at radio setting 1 and
// 30 dBm at 22. `set power` is the power at the antenna socket; the radio is set
// LORA_PA_GAIN_DB lower. Below 9 dBm RAK publishes nothing: check a meter.
#define LORA_PA_GAIN_DB 8
#endif
#define LORA_DIO2_RF_SWITCH
#define LORA_TCXO_V    1.8f
#define PIN_LED        35           // green LED on the base board
// GPS in sensor slot A (RAK12501 L76K or RAK1910): its TX -> UART1 RX (P0.15),
// UART1 TX (P0.16) -> its RX, PPS -> WB_IO1 (P0.17). WB_IO2 (P0.34) switches the
// slots' 3V3_S supply and must stay high. Slots C/D or a GPS elsewhere: `set gps`.
#define PIN_GPS_RX     15
#define PIN_GPS_TX     16
#define PIN_GPS_PPS    17
#define PIN_3V3S_EN    34
#define PIN_SLOT_DEBUG -1
#define PIN_OLED_SDA   -1
#define PIN_OLED_SCL   -1
#define PIN_OLED_RST   -1
#define PIN_VEXT       -1
#define PIN_SAFE_BTN   -1           // no user button on the base board: no safe mode
#else
// ---- LilyGO T3 LoRa32 V2.1_1.6 (ESP32 + SX1276) ----
#define PIN_LORA_SCK   5
#define PIN_LORA_MISO  19
#define PIN_LORA_MOSI  27
#define PIN_LORA_CS    18
#define PIN_LORA_RST   23
#define PIN_LORA_DIO0  26
#define PIN_LORA_DIO1  33
#define PIN_LED        25
// GPS TX -> ESP32 GPIO34 (input only), ESP32 GPIO4 -> GPS RX, GPS PPS -> GPIO39.
// GPIO 2/13/14/15 are used by the SD card slot on V2.1, so they are avoided.
#define PIN_GPS_RX     34
#define PIN_GPS_TX     4
#define PIN_GPS_PPS    39
#define PIN_SLOT_DEBUG 12
#define PIN_OLED_SDA   21
#define PIN_OLED_SCL   22
#define PIN_OLED_RST   -1
#define PIN_VEXT       -1
#endif
#ifndef HAS_AUDIO
#define HAS_AUDIO      0
#endif
#ifndef PIN_SAFE_BTN
#define PIN_SAFE_BTN   0            // held low through reset: safe mode (PRG/BOOT button)
#endif
#ifdef LED_ACTIVE_LOW
#define LED_ON  LOW
#define LED_OFF HIGH
#else
#define LED_ON  HIGH
#define LED_OFF LOW
#endif
// Set the LED, on boards that have one (PIN_LED -1 = none).
#define LED_SET(v) do { if (PIN_LED >= 0) digitalWrite(PIN_LED, (v)); } while (0)
#ifndef AUDIO_OUT_I2S
#define AUDIO_OUT_I2S  0
#endif
#define GPS_BAUD       9600

// ---- Radio parameters (design doc defaults) ----
#define LORA_BW_KHZ        125.0f
#define LORA_SF            7
#define LORA_CR            5        // 4/5
#define LORA_SYNC_WORD     0x12     // private network sync word
#define LORA_PREAMBLE      6
#define LORA_POWER_DEFAULT 2        // dBm; keep low on a bench
#ifndef LORA_PA_GAIN_DB
#define LORA_PA_GAIN_DB    0        // external amplifier gain (RAK 1 W kit), dB
#endif
#ifdef RADIO_SX1262
// SX1262 range -9..+22 dBm, plus an external amplifier's gain: `set power` is at the antenna.
#define LORA_POWER_MIN     (-9 + LORA_PA_GAIN_DB)
#define LORA_POWER_MAX     (22 + LORA_PA_GAIN_DB)
#else
#define LORA_POWER_MIN     2        // SX1276/78 PA_BOOST pin (all supported boards): 2..17 dBm
#define LORA_POWER_MAX     17
#endif

// Channel plan: 127 channels, 902.3 + 0.2*k MHz (k = 0..126)
#define CH_COUNT       127
#define CH_BASE_MHZ    902.3f
#define CH_STEP_MHZ    0.2f
#define CH_DEFAULT     63           // 914.9 MHz: fixed channel with hop off, bench sync channel
// 70 cm (Part 97): logical channel k -> 433.1 + 0.2*(k mod 10) MHz, 433.1-434.9 MHz.
// Stays inside 433-435 MHz, clear of the 432-433 weak-signal and 435-438 satellite segments.
#define CH70_BASE_MHZ  433.1f
#define CH70_COUNT     10
// `set base70` range: the first channel's centre, so that all 10 channels (125 kHz wide) stay
// inside 420-450 MHz with room for the signal's skirts.
#define BASE70_MIN_KHZ 420100
#define BASE70_MAX_KHZ 448100

// ---- TDMA timing (design doc defaults) ----
#define SLOT_US        120000       // T: slot time; fits a 57-byte packet (Codec2 2400 voice)
#define GUARD_US       5000         // G: guard time; TX starts G/2 into the slot
// Slots in the 20 s dwell window of Part 15.247 (167 at T = 120 ms).
#define DWELL_WINDOW_SLOTS ((20000000 + SLOT_US - 1) / SLOT_US)
// Bench time mode only: every SYNC_PERIOD slots (on the hop channel), and in the slot
// of each epoch that hops to the fixed channel, the bench master sends its time beacon.
#define SYNC_PERIOD    32

// ---- Packet sizes ----
#define PKT_HEADER_LEN 6
#define PKT_TEXT_MAX   42           // text per packet stays 42 characters (48-byte packets)
#define MSG_TEXT_MAX   200          // long texts go as up to 5 fragments (msg.h)
// Largest payload (voice, beacon). A 57-byte packet is 105.7 ms on air at SF7/125 kHz
// (58 bytes would be 110.8): it fits a 120 ms slot with G = 5 ms and a few ms of TX
// latency, and 3 hits on one channel in 20 s stay under 400 ms.
#define PKT_PAYLOAD_MAX 51
#define PKT_MAX_LEN    (PKT_HEADER_LEN + PKT_PAYLOAD_MAX)   // 57 bytes

#define FW_VERSION     "0.39.0"
// The phone terminal page, printed at boot and under `help`.
#define PHONE_URL      "https://sf-hab.github.io/fhtdma-web/"
