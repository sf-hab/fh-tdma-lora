#pragma once
#include <Arduino.h>

// Net manager and dynamic slot allocation (design doc section 5).
//
// Managed mode (default):
//   Listen  - hop with the net and wait for a manager beacon (set listen <s>).
//             If none is heard, wait a random 1-5 frames, then become manager.
//   Joining - send JOIN (permanent ID + name) in a random free slot until the
//             manager's beacon acknowledges it with a short address.
//   Member  - transmit in the slot the manager granted. Idle members send a
//             keepalive every 10 frames. After 3k frames with no beacon,
//             deputy k takes over as manager with the same map.
//   Manager - beacon in position 0 of every frame: N, S0, slot map (in
//             chunks of 4), deputies and one join ack. Grows N (doubling)
//             when the net is full, announced 3 frames ahead. Frees nodes
//             silent for 30 frames. Sends DIRECTORY packets in free slots.
//
// Frame position of absolute slot s: p = (s - S0) mod N. p = 0 is the beacon.
//
// Static mode (set netmode static): step 2 behaviour, slot = s mod N == id.
namespace net {

enum class Role : uint8_t { Off, Static, Listen, Joining, Member, Manager };

void begin();
void loop();

// Called from the main loop for every received packet of this net.
// Before onPacket: how far (us, network time) the packet ended from where a
// packet sent at its slot's start should have ended. Valid for the next
// onPacket only; without it a check that needs it fails safe.
void noteRxTime(int64_t errUs);
void onPacket(uint8_t type, uint8_t src, const uint8_t* p, size_t plen, int64_t slot, float rssi);

// --- Radio task interface (thread safe) ---
// Borrowed: a free position the manager granted us this frame (long text
// fragments only).
enum class SlotUse { None, Own, Beacon, Scheduled, Borrowed };
// Decide what this node does in absolute slot s. For Beacon and Scheduled,
// the packet to send is copied into buf/len.
SlotUse planSlot(int64_t s, uint8_t* buf, size_t max, size_t& len);
// Idle own slot of a manager: a copy of its beacon every 2nd frame (else 0).
// Managers whose position-0 beacons collide still hear each other here.
size_t managerOwnSlotBeacon(int64_t s, uint8_t* buf, size_t max);
// A manager beacon packet whose flags say "CW/RTTY station ID next": members then
// allow the manager a few seconds off the air before a deputy takes over.
bool beaconAnnouncesId(const uint8_t* pkt, size_t len);

// Main loop: addr has more text fragments queued (heard in a TEXT header, or
// our own long text). The manager grants it the free positions of coming frames;
// fragmentsLeft = 0 (its last fragment heard) ends the grant.
void noteMoreToSend(uint8_t addr, int fragmentsLeft);

// --- Fixed frequency (set freq <MHz>): radio task, thread safe ---
uint8_t slotChannel(int64_t s, bool syncSlot);  // channel for slot s
bool monitorSlot(int64_t s);      // may listen to another channel in slot s
uint8_t fixedChannel();           // channel the net is on now
size_t takeChanReport(uint8_t* buf, size_t max);  // member's survey for the manager (slot filler)
void printFixed(Print& out);

// --- Status ---
Role role();
int memberCount();  // other active nodes in our directory
// Our net's size as its manager's beacons give it: slot map chunks (4 positions
// each). Two nets meeting: the bigger one wins (then the lower ID).
uint8_t sizeChunks();
const char* roleName(Role r);
uint8_t myAddr();         // short address used as packet source (ADDR_NONE until joined)
uint16_t currentN();
int64_t currentS0();
int position(int64_t s);  // frame position of slot s, -1 if unknown
uint32_t permId();
// A node with this permanent ID is on our net (our manager, or listed in our directory).
bool onOurNet(uint32_t id);
// A scout heard a better time source on another net with the same time: the two
// nets may never meet on the slot schedule (different hop sets, beacons in the
// same slot). Leave this net and listen, ignoring this net's managers for a while,
// so the node joins the other one. Returns false if it isn't on a managed net.
bool leaveForOtherNet();
const char* nameFor(uint8_t addr);  // display name, nullptr if unknown
// A node's own call sign (each node sets its own with `set call`... see terminal), or
// "id N" until we've heard it. Rotates through 4 buffers: up to 4 labels per printf.
const char* nodeLabel(uint8_t addr);
// Static mode: remember the call sign a node sent (ALIVE ident or test packet).
void noteCall(uint8_t addr, const uint8_t* call8);
void printStatus(Print& out);
void printHopSet(Print& out);  // adaptive hop set: skipped channels
void blockChanged();            // `set block` changed: rebuild the hop set soon
void printWho(Print& out);
// Every call sign known on the net (directory, or calls heard in static mode), us included.
void forEachName(void (*fn)(const char* name, void* ctx), void* ctx);
void restart();           // drop out and listen again (after settings change)
void nameChanged();       // apply a new display name with as little disruption as possible

}  // namespace net
