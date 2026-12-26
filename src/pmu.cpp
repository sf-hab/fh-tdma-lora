#include "pmu.h"
#include "config.h"
#include <Arduino.h>

#if defined(BOARD_TBEAM) || defined(BOARD_TBEAM_SUPREME)
#include <Wire.h>
#include <esp_sleep.h>

namespace pmu {

static const uint8_t ADDR = 0x34;  // AXP192 and AXP2101 share the address
static const char* s_name = "not found";
static uint8_t s_chip = 0;  // 1 = AXP192, 2 = AXP2101
#if defined(BOARD_TBEAM_SUPREME)
static TwoWire& s_wire = Wire1;  // the Supreme has the PMU on its own I2C bus
#else
static TwoWire& s_wire = Wire;   // shared with the OLED
#endif

static int readReg(uint8_t r) {
  s_wire.beginTransmission(ADDR);
  s_wire.write(r);
  if (s_wire.endTransmission(false) != 0) return -1;
  if (s_wire.requestFrom((int)ADDR, 1) != 1) return -1;
  return s_wire.read();
}

static void writeReg(uint8_t r, uint8_t v) {
  s_wire.beginTransmission(ADDR);
  s_wire.write(r);
  s_wire.write(v);
  s_wire.endTransmission();
}

#if defined(BOARD_TBEAM_SUPREME)
void begin() {
  s_wire.begin(PIN_PMU_SDA, PIN_PMU_SCL);
  pinMode(PIN_GPS_WAKE, OUTPUT);
  digitalWrite(PIN_GPS_WAKE, HIGH);  // GPS awake
  int id = readReg(0x03);
  if (id == 0x4A) {
    // AXP2101 on the T-Beam Supreme: ALDO3 = LoRa, ALDO4 = GPS, ALDO1/ALDO2 = sensors
    // and the OLED's I2C bus, BLDO1/BLDO2 = SD card. LilyGO's own setup: power the
    // sensor and SD rails off for 250 ms first (on a cold start), so a sensor left
    // holding the I2C bus lets go, then everything on at 3.3 V = (3300 - 500) / 100.
    s_name = "AXP2101";
    s_chip = 2;
    int en = readReg(0x90);
    if (en >= 0 && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED) {
      writeReg(0x90, (uint8_t)en & ~0x13);  // ALDO1, ALDO2, BLDO1 off
      delay(250);
    }
    for (uint8_t r = 0x92; r <= 0x97; r++) writeReg(r, 28);  // ALDO1-4, BLDO1-2 3.3 V
    en = readReg(0x90);
    if (en >= 0) writeReg(0x90, (uint8_t)en | 0x3F);  // ALDO1-4, BLDO1-2 on
    int adc = readReg(0x30);
    if (adc >= 0) writeReg(0x30, (uint8_t)adc | 0x01);  // battery voltage ADC on
  } else {
    Serial.printf("PMU not found (id %d): LoRa and GPS may be unpowered\r\n", id);
    return;
  }
  delay(50);  // let the radio and GPS supplies settle
}
#else
void begin() {
  s_wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);  // PMU and OLED share this I2C bus
  int id = readReg(0x03);
  if (id == 0x03) {
    // AXP192 (T-Beam v1.0/v1.1): LDO2 = LoRa, LDO3 = GPS, DCDC1 = OLED/3V3 header,
    // DCDC3 = ESP32 (keep it on). Both LDOs to 3.3 V, then enable.
    s_name = "AXP192";
    s_chip = 1;
    writeReg(0x28, 0xFF);                       // LDO2 and LDO3 = 3.3 V
    int en = readReg(0x12);
    if (en >= 0) writeReg(0x12, (uint8_t)en | 0x4D);  // DCDC1, LDO2, LDO3, EXTEN on
  } else if (id == 0x4A) {
    // AXP2101 (T-Beam v1.2): ALDO2 = LoRa, ALDO3 = GPS. 3.3 V = (3300 - 500) / 100.
    s_name = "AXP2101";
    s_chip = 2;
    writeReg(0x93, 28);                         // ALDO2 3.3 V
    writeReg(0x94, 28);                         // ALDO3 3.3 V
    int en = readReg(0x90);
    if (en >= 0) writeReg(0x90, (uint8_t)en | 0x06);  // ALDO2 and ALDO3 on
    int adc = readReg(0x30);
    if (adc >= 0) writeReg(0x30, (uint8_t)adc | 0x01);  // battery voltage ADC on
  } else {
    Serial.printf("PMU not found (id %d): LoRa and GPS may be unpowered\r\n", id);
    return;
  }
  delay(50);  // let the radio and GPS supplies settle
}
#endif

const char* name() { return s_name; }

// Read at most every 10 s: on the T-Beam the I2C bus is shared with the OLED.
int batteryMv() {
  static uint32_t lastMs = 0;
  static int mv = 0;
  if (!s_chip || (lastMs && millis() - lastMs < 10000)) return mv;
  lastMs = millis();
  mv = 0;
  if (s_chip == 1) {
    int st = readReg(0x01);  // bit 5: battery connected
    int hi = readReg(0x78), lo = readReg(0x79);
    if (st >= 0 && (st & 0x20) && hi >= 0 && lo >= 0) mv = (int)(((hi << 4) | (lo & 0x0F)) * 1.1f);
  } else {
    int st = readReg(0x00);  // bit 3: battery present
    int hi = readReg(0x34), lo = readReg(0x35);
    if (st >= 0 && (st & 0x08) && hi >= 0 && lo >= 0) mv = ((hi & 0x3F) << 8) | lo;
  }
  if (mv < 2000 || mv > 5000) mv = 0;  // no cell, or a bad reading
  return mv;
}

}  // namespace pmu

#else
namespace pmu {
void begin() {}
const char* name() { return "none"; }
int batteryMv() { return 0; }
}  // namespace pmu
#endif
