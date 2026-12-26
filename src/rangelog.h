#pragma once
#include <Arduino.h>

// Range test feed (`range on|off`, not saved, off at boot): machine-readable
// lines for the phone page's Range tab, so a drive test can show live signal
// both ways, the power each end sends with, and drop-outs.
//
//   $RX,<call>,<type>,<rssi>,<snr>,<their dBm or empty>,<channel>
//       every packet heard from a node of our net (type = packet type number)
//   $BY,<call>,<rssi>,<snr>,<pct or empty>
//       a link report from <call> listed us: how it hears us (about once a minute)
//   $FR,<role>,<beacon>,<missed>,<my dBm>,<lat>,<lon>,<km/h>,<sats>,<manager>
//       once a frame. role: M manager, m member, j joining/listening;
//       beacon: 1 heard, 0 missed, - not expected (silent slot, scouting, manager);
//       missed = beacons missed in a row; lat/lon empty without a GPS fix.
namespace rangelog {

void set(bool on);
bool on();
void onPacket(uint8_t src, uint8_t type, float rssi, float snr, uint8_t channel);
void onHeardBy(uint8_t src, float rssi, float snr, uint8_t pct);  // pct 255 = not known
// role 'M', 'm' or 'j'; beacon 1, 0 or -1 (not expected).
void onFrame(char role, int beacon, uint32_t missed, const char* manager);

}  // namespace rangelog
