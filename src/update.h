#pragma once
#include <Arduino.h>

// Firmware update over Bluetooth (phone page, Update tab).
//
// The phone sends a signed update file (.fhu, see fwfile.h). The board checks the
// signature and board type before the first image byte, writes the image into the
// spare flash slot (OTA partition) while its radio stays off the air, checks the
// image's SHA-256 and the ESP32 image itself, and restarts into it.
//
// Fallback: the new firmware starts "on trial". It is kept once it has run for
// TRIAL_S seconds with the radio working. If it resets or crashes before that, or
// the radio isn't found, the bootloader starts the old firmware again.
namespace update {

static const uint32_t TRIAL_S = 60;

void begin(bool radioOk);  // early in setup(): trial state, last rollback
void loop();               // main loop: writes received data, ends the trial

bool active();             // receiving an update (radio held off the air)

// Bluetooth side (NimBLE task): one packet written to the update characteristic.
void onBlePacket(const uint8_t* p, size_t len);
void onBleDisconnect();

void printStatus(Print& out);  // `update` command
void abort(const char* why);   // `update abort`

}  // namespace update
