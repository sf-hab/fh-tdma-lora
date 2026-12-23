#pragma once
#include <Arduino.h>

// Link reports (PKT_LINKS): about once a minute every node broadcasts what it
// hears from each neighbour, so any node (and the Pi bridge) can show the
// whole net's link matrix (`links`).
//
// Payload: [0..1] the sender's packets sent so far (LE, this one included),
// [2] part << 4 | parts, then up to 12 x 4 bytes per neighbour:
//   address, RSSI as -dBm (0..255), SNR x 4 (int8), share of its packets heard
//   in % (0-100, 255 = not known yet).
// The share comes from the neighbour's own sent count in its reports: packets
// heard from it between two of its reports, divided by what it sent meanwhile.
namespace links {

static const size_t ENTRIES_PER_PART = 12;
static const size_t HEADER_LEN = 3;

void onHeard(uint8_t src, float rssi, float snr);              // every packet of this net
void onReport(uint8_t src, const uint8_t* p, size_t plen);    // a PKT_LINKS payload
// Slot filler: our next report part when one is due, else 0.
size_t takeReport(uint8_t* pl, size_t max);
void loop();  // main loop: prepares the next report part
void print(Print& out, const char* call);  // `links [call]`
void clear();

}  // namespace links
