#include "timesrc.h"
#include "gps.h"
#include "timebase.h"
#include "settings.h"
#include "packet.h"
#include "net.h"
#include "terminal.h"
#include "radio.h"
#include "config.h"
#include <string.h>

namespace timesrc {

enum class St : uint8_t { Listen, Follow, Gps, Free };
static const uint8_t KIND_GPS = 0, KIND_FREE = 1;
static const uint32_t LOST_MS = 25000;        // source not heard this long: lost
static const uint32_t TAKEOVER_MAX_MS = 15000; // random wait before taking over
// A lost GPS source: hold its time this long (a crystal drifts ~1 ms in 15 min)
// and take over only a GPS source meanwhile. Another GPS node in the net starts
// beaconing within LOST_MS; a free-running takeover would split the net.
static const uint32_t GPS_HOLD_MS = 10u * 60u * 1000u;
// Smallest whole-second gap taken for a missing leap-second count: a u-blox's
// built-in count is at least 2 s old (NEO-6M: 3 s). A 1 s gap is a pairing slip.
static const int64_t LEAP_MIN_S = 2;
static const int64_t STEP_US = 5000;          // bigger time changes: rejoin the net

static St s_st = St::Listen;
static uint32_t s_startMs = 0;
static uint32_t s_jitterMs = 0;
static bool s_longListen = false;  // `rejoin`: GPS waits as long as no-GPS before taking over  // random extra listen before going free-running, picked once
// Without GPS, listen `set listen` plus 5 epochs before starting free-running.
// A node listening on the acquisition channel hears a running net there only
// once an epoch (127 slots, 15.24 s); GPS boards booted at the same time only
// start beaconing after `set listen`, and their first beacons may collide until
// all but one stop. Starting a net of its own costs a merge minutes later.
static const uint32_t FREE_LISTEN_EXTRA_MS = 5u * 127u * (SLOT_US / 1000u);
static uint8_t s_kind = 0xFF;        // followed source
static uint32_t s_id = 0;
static uint8_t s_addr = 0xFF;
static uint32_t s_heardMs = 0;
static uint32_t s_takeoverAt = 0;    // follower: become the source at this time (0 = not planned)
static uint32_t s_betterGpsMs = 0;   // Gps: a better GPS source heard (we stay quiet)
// A GPS board that has heard a better GPS source stays quiet this long after
// last hearing it, plus a random part so several such boards don't all start
// at once. Longer than a scout (the source is away 17 s) plus a few lost
// beacons: a quiet board that starts again too soon sends in the same sync
// slots as the source, the two never hear each other, and members drop off.
static const uint32_t BETTER_GPS_HOLD_MS = 75000;
static const uint32_t BETTER_GPS_JITTER_MS = 30000;
static uint32_t s_betterGpsHold = BETTER_GPS_HOLD_MS;
// Gps, not beaconing: the best GPS source heard on our own net, the one whose
// beacons the net follows. A scout compares other nets' sources with it.
static uint32_t s_netGpsId = 0;
static uint32_t s_netGpsMs = 0;
static uint8_t s_netGpsAddr = 0xFF;
static volatile int s_handoverLeft = 0;   // own GPS handover: beacons still to send
static volatile bool s_handoverDone = false;
static const int HANDOVER_OWN = 2;     // follower: handover beacons in its own slots
static const int HANDOVER_SOURCE = 4;  // free-running source: in its time beacons (sync slots)
static const int HANDOVER_RELAY = 3;   // free-running source passing on another node's handover
// Moving the net to a better source's time: a GPS handover from another node,
// or another net's source found by scouting. The free-running source passes it
// on in its time beacons (relay); a follower that found it by scouting
// announces it in its own slots (ann). Then the node follows that source.
static volatile int s_relayLeft = 0;
static volatile bool s_relayDone = false;
static volatile int s_annLeft = 0;
static volatile bool s_annDone = false;
static uint8_t s_relayKind = KIND_GPS;
static uint32_t s_relayId = 0;
static uint8_t s_relayAddr = 0xFF;
static int64_t s_relayDelta = 0;      // the better source's time minus our net time
static const int ANNOUNCE_OWN = 3;    // follower: announcements in its own slots
// Scouting (free-running nets only): now and then a node leaves the slot schedule
// for one epoch and listens on the acquisition channel for another net's source.
static const uint32_t SCOUT_MS = (uint32_t)(127LL * SLOT_US / 1000) + 1500;
static uint32_t s_nextScoutMs = 0;
// GPS nets scout too for a while after getting GPS time: a GPS that hasn't got
// the leap-second count yet runs whole seconds ahead, on another schedule.
static const uint32_t GPS_SCOUT_MS = 25u * 60u * 1000u;
static uint32_t s_gpsScoutUntilMs = 0;
static uint32_t s_secsCheckMs = 0;
static uint32_t s_scouts = 0, s_merges = 0;
static uint32_t s_steps = 0;

static uint32_t myId() { return net::permId(); }
static uint8_t myKind() { return s_st == St::Gps || g_settings.timeMode == TimeMode::Gps ? KIND_GPS : KIND_FREE; }
static bool better(uint8_t k1, uint32_t i1, uint8_t k2, uint32_t i2) { return k1 < k2 || (k1 == k2 && i1 < i2); }
// Another net's source against ours (scouting): the bigger net first, as
// net.cpp picks between two managers, so the two never pull opposite ways and
// a lone board coming back doesn't take its members from a big net one by one.
// Sizes in slot map chunks; 0 = not known (an older node): kind and ID only.
static bool otherNetBetter(uint8_t s1, uint8_t k1, uint32_t i1, uint8_t s2, uint8_t k2, uint32_t i2, bool sizeFirst) {
  if (sizeFirst && s1 && s2 && s1 != s2) return s1 > s2;
  if (k1 != k2) return k1 < k2;
  if (s1 && s2 && s1 != s2) return s1 > s2;
  return i1 < i2;
}
static uint8_t theirSize(const uint8_t* p, size_t plen) { return plen >= PAYLOAD_LEN ? p[21] : 0; }
static bool pps() { return timebase::ppsFresh() && !g_settings.powerSave; }  // power save: GPS too irregular for time
static const char* kindName(uint8_t k) { return k == KIND_GPS ? "GPS" : "free-running"; }
static bool ago(uint32_t t, uint32_t ms) { return t && millis() - t < ms; }

void begin() {
  s_st = St::Listen;
  s_startMs = millis();
  s_jitterMs = (uint32_t)random(0, 3000);
  s_kind = 0xFF;
  s_id = 0;
  s_heardMs = 0;
  s_takeoverAt = 0;
  s_betterGpsMs = 0;
  s_netGpsId = 0;
  s_netGpsMs = 0;
  s_netGpsAddr = 0xFF;
  s_handoverLeft = 0;
  s_handoverDone = false;
  s_relayLeft = 0;
  s_relayDone = false;
  s_annLeft = 0;
  s_annDone = false;
  s_nextScoutMs = 0;
  timebase::setSource(timebase::Src::None);
  s_longListen = false;
}

void rejoin() {
  begin();
  s_longListen = true;
  timebase::reset();
  net::restart();
  terminal::printAsync("* Rejoin: dropped this node's time and net, listening for up to %lu s",
                       (unsigned long)(((uint32_t)g_settings.listenSec * 1000u + FREE_LISTEN_EXTRA_MS) / 1000u));
}

// A time step the net's slot schedule can't absorb: start over with the new time.
static uint32_t s_scoutHeard[4];  // time source IDs this scout has reported
static void gpsTimeStarted() { s_gpsScoutUntilMs = (millis() + GPS_SCOUT_MS) | 1; }

static void stepped(const char* why) {
  s_steps++;
  terminal::printAsync("* Time step (%s): rejoining the net", why);
  net::restart();
}

static void goGps() {
  // From following a source with a better ID (ours was the better GPS source's
  // follower while our PPS was gone, or the net's source went free-running on a
  // short GPS loss of its own): stay quiet as if we had just heard it, so we
  // don't send time beacons in the same sync slots as it. Once it is quiet for
  // the hold (it didn't get GPS back), we beacon GPS time and the net takes it
  // with no step (the times agree).
  if (s_st == St::Follow && s_id && better(KIND_GPS, s_id, KIND_GPS, myId())) {
    s_betterGpsMs = s_heardMs ? s_heardMs : 1;
    s_betterGpsHold = BETTER_GPS_HOLD_MS + (uint32_t)random(0, BETTER_GPS_JITTER_MS);
    s_netGpsId = s_id;
    s_netGpsMs = s_betterGpsMs;
    s_netGpsAddr = s_addr;
  }
  int64_t local = timebase::localUs();
  bool had = timebase::synced();
  int64_t err = timebase::ppsUtcAt(local) - timebase::toNetwork(local);
  bool step = !had || err > STEP_US || err < -STEP_US;
  if (step) timebase::reset();
  timebase::setSource(timebase::Src::Pps);
  timebase::syncFromLastPps();  // from free-running, the last sync may be minutes old
  s_st = St::Gps;
  s_takeoverAt = 0;
  s_handoverLeft = 0;
  s_handoverDone = false;
  gpsTimeStarted();
  terminal::printAsync("* Time from this node's GPS (UTC)%s", beaconing() ? ", sending time beacons" : "");
  if (step && had) stepped("now on GPS time");
}

static void goFree(const char* why) {
  timebase::setSource(timebase::Src::Self);  // keeps the time we have
  s_st = St::Free;
  s_takeoverAt = 0;
  s_handoverLeft = 0;
  s_handoverDone = false;
  s_relayLeft = 0;
  s_relayDone = false;
  s_annLeft = 0;
  s_annDone = false;
  terminal::printAsync("* %s: this node is the net's time source (free-running), sending time beacons", why);
}

// On our own GPS but quiet (the net follows a better GPS source) and our PPS has
// gone: follow that source's beacons on the time we have, with no step. Going
// free-running instead would make this board a second time source, and when its
// PPS came back it would move "the net" to GPS time with a clock reset and a
// rejoin, though the net never followed it. Back on our own GPS once the PPS is
// steady again and agrees with the net (St::Follow).
static void followNetGps() {
  timebase::setSource(timebase::Src::Beacon);  // keeps the time we have
  s_st = St::Follow;
  s_kind = KIND_GPS;
  s_id = s_netGpsId;
  s_addr = s_netGpsAddr;
  s_heardMs = s_netGpsMs;
  s_takeoverAt = 0;
  s_handoverLeft = 0;
  s_handoverDone = false;
  s_relayLeft = 0;
  s_relayDone = false;
  s_annLeft = 0;
  s_annDone = false;
  if (s_addr == 0xFF)
    terminal::printAsync("* GPS PPS lost: following the net's GPS time source (ID %08lX)", (unsigned long)s_id);
  else
    terminal::printAsync("* GPS PPS lost: following %s's GPS time beacons", net::nodeLabel(s_addr));
}

static void follow(uint8_t kind, uint32_t id, uint8_t addr, int64_t remote, int64_t rxLocal, const char* why) {
  bool had = timebase::synced();
  int64_t err = remote - timebase::toNetwork(rxLocal);
  bool step = !had || err > STEP_US || err < -STEP_US;
  if (step) timebase::reset();
  timebase::setSource(timebase::Src::Beacon);
  timebase::syncFromBeacon(remote, rxLocal);
  s_st = St::Follow;
  s_kind = kind;
  s_id = id;
  s_addr = addr;
  s_heardMs = millis() ? millis() : 1;
  s_takeoverAt = 0;
  s_handoverLeft = 0;
  s_handoverDone = false;
  s_relayLeft = 0;
  s_relayDone = false;
  s_annLeft = 0;
  s_annDone = false;
  if (kind == KIND_GPS && step) gpsTimeStarted();
  if (addr == 0xFF)  // passed on from another net: no address here, the ID names it
    terminal::printAsync("* Time from ID %08lX (%s)%s", (unsigned long)id, kindName(kind), why);
  else
    terminal::printAsync("* Time from %s (%s, ID %08lX)%s", net::nodeLabel(addr), kindName(kind), (unsigned long)id, why);
  if (step && had) stepped("new time source");
}

// Our own handover beacons are out: move to our GPS time (UTC). The net has
// stepped to it already on our beacons, so this is one step for everyone.
static void finishHandover() {
  timebase::reset();
  timebase::setSource(timebase::Src::Pps);
  s_st = St::Gps;
  s_handoverLeft = 0;
  s_handoverDone = false;
  s_takeoverAt = 0;
  gpsTimeStarted();
  terminal::printAsync("* Net moved to this node's GPS time (UTC)");
  stepped("handover to GPS time");
}

// We run on our own GPS and hear another GPS source's time. Both are UTC, so a
// difference of whole seconds means one GPS hasn't got the leap-second count
// yet; that one is ahead. If it's us, take the seconds off and rejoin.
static void follow(uint8_t kind, uint32_t id, uint8_t addr, int64_t remote, int64_t rxLocal, const char* why);
static uint32_t netGpsSource();
static void gpsSecondsCheck(int64_t remote, int64_t rxLocal, uint8_t addr, uint32_t id, uint8_t theirChunks = 0) {
  int64_t err = remote - timebase::toNetwork(rxLocal);  // their time minus ours
  int64_t a = err < 0 ? -err : err;
  if (a < 500000) return;
  int64_t k = (a + 500000) / 1000000;
  int64_t resid = a - k * 1000000;
  if (k < 1 || k > 30 || resid > 20000 || resid < -20000) return;  // not a leap-second difference
  uint32_t now = millis();
  if (k < LEAP_MIN_S) {
    // 1 s: one of the two GPS boards reads its time against the wrong PPS
    // pulse. First count our own PPS seconds afresh and look again: if ours
    // was the wrong count, that fixes it (the other side does the same).
    static uint32_t recountMs = 0;
    if (!recountMs || (int32_t)(now - recountMs) > 180000) {
      recountMs = now ? now : 1;
      gps::recountPps();
      terminal::printAsync("* %s's GPS time is %c1 s from ours: counting this GPS's seconds again",
                           addr == 0xFF ? "Time source" : net::nodeLabel(addr), err < 0 ? '-' : '+');
      return;
    }
    if ((int32_t)(now - recountMs) < 15000) return;  // the new count isn't in yet
    // Still 1 s apart: nothing here says which side is wrong. Two nets 1 s
    // apart never hear each other, so they must agree on one: the better
    // source (lower ID) wins.
    // The other side follows its beacons instead of its own GPS (no seconds
    // taken off), and goes back to its own GPS once that agrees.
    // Another net (scouting, theirChunks known): the bigger net wins first.
    uint8_t ours = theirChunks ? net::sizeChunks() : 0;
    if (otherNetBetter(theirChunks, KIND_GPS, id, ours, KIND_GPS, netGpsSource(), false)) {
      terminal::printAsync("* %s's GPS time is %c1 s from ours: following its time (lower ID)",
                           addr == 0xFF ? "Time source" : net::nodeLabel(addr), err < 0 ? '-' : '+');
      s_merges++;
      follow(KIND_GPS, id, addr, remote, rxLocal, ", 1 s from this GPS");
      return;
    }
    static uint32_t saidMs = 0;
    if (!saidMs || (int32_t)(now - saidMs) > 300000) {
      saidMs = now ? now : 1;
      terminal::printAsync("* %s's GPS time is %c1 s from ours: it follows us (smaller net or higher ID)",
                           addr == 0xFF ? "Time source" : net::nodeLabel(addr), err < 0 ? '-' : '+');
    }
    return;
  }
  if (s_secsCheckMs && (int32_t)(now - s_secsCheckMs) < 20000) return;
  s_secsCheckMs = now ? now : 1;
  if (err < 0) {
    timebase::addGpsSecondsFix((int)k);
    timebase::reset();
    terminal::printAsync("* GPS time here is %d s ahead of %s's: this GPS hasn't got the leap-second count yet, correcting",
                         (int)k, net::nodeLabel(addr));
    stepped("GPS seconds corrected");
  } else {
    terminal::printAsync("* %s's GPS time is %d s ahead of ours (no leap-second count yet): it corrects itself when it hears us",
                         net::nodeLabel(addr), (int)k);
  }
}

// We follow a GPS-timed net and our own GPS now has time too. Take it over only
// if it agrees with the net's: stepping away from a working net leaves this
// node on a net of its own. Our GPS whole seconds ahead (no leap-second count
// yet): take those seconds off, and the next PPS edge agrees. Any other
// difference: stay on the net's time; its source corrects itself in time.
// Our GPS time and the net's time agree to within a step, whatever the net's
// source: a net on a free-running source that was itself on GPS a few minutes
// ago. No leap-second or 1 s checks (gpsAgreesWithNet): a free-running net from
// a cold start is on any time at all.
static bool gpsMatchesNet() {
  int64_t local = timebase::localUs();
  int64_t err = timebase::ppsUtcAt(local) - timebase::toNetwork(local);
  return err <= STEP_US && err >= -STEP_US;
}

static bool gpsAgreesWithNet(uint32_t now) {
  int64_t local = timebase::localUs();
  int64_t err = timebase::ppsUtcAt(local) - timebase::toNetwork(local);  // ours minus the net's
  if (err <= STEP_US && err >= -STEP_US) return true;
  static uint32_t saidMs = 0, fixedMs = 0;
  int64_t a = err < 0 ? -err : err;
  int64_t k = (a + 500000) / 1000000, resid = a - k * 1000000;
  bool whole = k >= LEAP_MIN_S && k <= 30 && resid <= 20000 && resid >= -20000;
  if (whole && err > 0 && (!fixedMs || (int32_t)(now - fixedMs) > 5000)) {
    fixedMs = now ? now : 1;
    timebase::addGpsSecondsFix((int)k);
    terminal::printAsync("* GPS time here is %d s ahead of the net's: this GPS hasn't got the leap-second count yet, correcting",
                         (int)k);
    return false;
  }
  // Exactly 1 s from the net's GPS time: this GPS may have counted its PPS
  // seconds wrong from the start (nmeaburst.h). Count them again now and then.
  static uint32_t recountMs = 0;
  if (k == 1 && resid <= 20000 && resid >= -20000 && (!recountMs || (int32_t)(now - recountMs) > 120000)) {
    recountMs = now ? now : 1;
    gps::recountPps();
    terminal::printAsync("* This node's GPS time is 1 s from the net's: counting this GPS's seconds again");
    return false;
  }
  if (!saidMs || (int32_t)(now - saidMs) > 300000) {
    saidMs = now ? now : 1;
    terminal::printAsync("* This node's GPS time is %c%lld.%03lld s from the net's: staying on the net's time",
                         err < 0 ? '-' : '+', (long long)(a / 1000000), (long long)(a / 1000 % 1000));
  }
  return false;
}

// The GPS source our net runs on, for a node on its own GPS: itself when it
// sends the time beacons, else the best GPS it hears on the net.
static uint32_t netGpsSource() {
  if (!beaconing() && ago(s_netGpsMs, LOST_MS + SCOUT_MS)) return s_netGpsId;
  return myId();
}

static bool moving() { return s_relayLeft || s_relayDone || s_annLeft || s_annDone || s_handoverLeft || s_handoverDone; }

// Follow the better source we passed on or announced, on its time.
static void followRelayed(const char* why) {
  int64_t local = timebase::localUs();
  s_relayDone = false;
  s_annDone = false;
  s_merges++;
  follow(s_relayKind, s_relayId, s_relayAddr, timebase::toNetwork(local) + s_relayDelta, local, why);
}

bool scoutNow() {
  if (g_settings.timeMode != TimeMode::Auto || !g_settings.hop || !timebase::synced() || radio::scouting() || moving())
    return false;
  s_scouts++;
  memset(s_scoutHeard, 0, sizeof s_scoutHeard);
  radio::startScout(SCOUT_MS);
  return true;
}

// Scout now and then: members of a free-running net every 2-5 min, members of
// a GPS net every 2-5 min for its first 25 min and every 10-20 min after, and
// a manager with nobody else on its net every 2-5 min whatever its time.
// A small net (up to 3 nodes, say two portables out of range of the home net)
// scouts every 2-5 min whatever its time, and its time source scouts too if it
// is a member: in a net of two GPS boards it is often the only node that would.
// Bigger nets keep the slow rate, so a healthy home net loses next to nothing.
static const int SMALL_NET_OTHERS = 2;  // other active nodes in a small net
static void maybeScout(uint32_t now) {
  bool source = beaconing();  // the net's time source: away 17 s, its followers lose it
  bool freeNet = (s_st == St::Follow && s_kind == KIND_FREE) || s_st == St::Free ||
                 (s_gpsScoutUntilMs && (int32_t)(now - s_gpsScoutUntilMs) < 0);
  net::Role r = net::role();
  // A manager scouts only after a minute with nobody on its net: right after
  // a restart its directory is empty while members are rejoining, and a
  // manager away for 17 s makes a deputy take over.
  static uint32_t loneSinceMs = 0;
  if (r == net::Role::Manager && net::memberCount() == 0) {
    if (!loneSinceMs) loneSinceMs = now ? now : 1;
  } else {
    loneSinceMs = 0;
  }
  bool lone = loneSinceMs && (int32_t)(now - loneSinceMs) > 60000;
  int others = net::memberCount();
  // The source may be away 17 s: followers hold time for 25 s. Never a manager
  // with members: they would miss 3 beacons and a deputy would take over.
  bool small = others > 0 && others <= SMALL_NET_OTHERS && r == net::Role::Member;
  // A GPS net keeps scouting after its first 25 min, slowly: two GPS nets
  // whole seconds apart never meet on the slot schedule, and only a scout
  // finds the other one. A manager alone always scouts: it has nobody to lose.
  bool gpsNet = !freeNet && (s_st == St::Gps || (s_st == St::Follow && s_kind == KIND_GPS));
  bool may = (freeNet || gpsNet || lone) && (!source || lone || small) && g_settings.hop && timebase::synced() && !moving() &&
             (r == net::Role::Member || lone);
  if (!may) return;
  bool slow = !freeNet && !lone && !small;
  // A first scout soon; and one soon after the net shrank (it lost the others):
  // a scout planned at the slow rate could be 20 min away.
  if (!s_nextScoutMs || (!slow && (int32_t)(s_nextScoutMs - now) > 300000)) {
    s_nextScoutMs = now + 30000 + (uint32_t)random(0, 90000);
    return;
  }
  if ((int32_t)(now - s_nextScoutMs) < 0 || radio::scouting()) return;
  s_nextScoutMs = slow ? now + 600000 + (uint32_t)random(0, 600000)   // 10-20 min
                       : now + 120000 + (uint32_t)random(0, 180000);  // 2-5 min
  s_scouts++;
  memset(s_scoutHeard, 0, sizeof s_scoutHeard);
  radio::startScout(SCOUT_MS);
}

void loop() {
  if (g_settings.timeMode != TimeMode::Auto) return;
  uint32_t now = millis();
  bool havePps = pps();
  // A handover under way is called off only when the PPS has been gone 10 s:
  // a noisy GPS line can drop a reading or two.
  static uint32_t ppsSeenMs = 0;
  if (havePps) ppsSeenMs = now ? now : 1;
  bool ppsGone = !ppsSeenMs || (int32_t)(now - ppsSeenMs) > 10000;
  static uint32_t announcedMs = 0;
  bool sayIt = !announcedMs || (int32_t)(now - announcedMs) > 60000;
  maybeScout(now);
  // On our own GPS, the clock steps only when the GPS time jumps (several odd
  // PPS readings in a row). The slot schedule moved with it, so start over on
  // the new time like any other step: the board finds the net that is on it,
  // instead of carrying on with its old address and role on another schedule.
  static uint32_t gpsSteps = UINT32_MAX;
  if (s_st == St::Gps) {
    uint32_t sc = timebase::stepCount();
    if (gpsSteps != UINT32_MAX && sc != gpsSteps) stepped("this node's GPS time jumped");
    gpsSteps = sc;
  } else {
    gpsSteps = UINT32_MAX;
  }
  switch (s_st) {
    case St::Listen:
      // Even with a GPS fix, listen first: a net already running on free-running
      // time is joined and then handed over to GPS time, not split off.
      {
        uint32_t listenMs = (uint32_t)g_settings.listenSec * 1000u;
        if (havePps) {
          if (now - s_startMs >= listenMs + (s_longListen ? FREE_LISTEN_EXTRA_MS : 0u)) goGps();
        } else {
          if (now - s_startMs >= listenMs + FREE_LISTEN_EXTRA_MS + s_jitterMs) goFree("No time source heard");
        }
      }
      break;
    case St::Follow:
      if (s_handoverDone) {
        finishHandover();
        break;
      }
      if (s_annDone) {
        followRelayed(", joining the other net");
        break;
      }
      if (havePps && !s_annLeft) {
        if (s_kind == KIND_GPS) {
          if (gpsAgreesWithNet(now)) goGps();  // same UTC: no step
          break;
        }
        // The net's free-running time is still GPS time (its source lost GPS a
        // short while ago): back on our GPS with no step; the net takes our GPS
        // beacons as a better source, again with no step.
        if (gpsMatchesNet()) {
          goGps();
          break;
        }
        if (!s_handoverLeft) {
          s_handoverLeft = HANDOVER_OWN;
          if (sayIt) terminal::printAsync("* GPS locked while the net runs on free-running time: announcing UTC in my next slots");
          announcedMs = now ? now : 1;
        }
      } else if (ppsGone || s_annLeft) {
        s_handoverLeft = 0;
      }
      if (now - s_heardMs > LOST_MS) {
        if (!s_takeoverAt) {
          uint32_t hold = s_kind == KIND_GPS ? GPS_HOLD_MS : 0;
          s_takeoverAt = now + hold + (uint32_t)random(0, TAKEOVER_MAX_MS) + 1;
          terminal::printAsync("* Time source %s not heard for %lu s, holding time%s", net::nodeLabel(s_addr),
                               (unsigned long)(LOST_MS / 1000), hold ? " (up to 10 min for another GPS source)" : "");
        } else if ((int32_t)(now - s_takeoverAt) >= 0) {
          goFree("Time source lost");
        }
      }
      break;
    case St::Gps:
      if (!havePps) {
        if (ppsGone && !beaconing() && s_netGpsId && ago(s_netGpsMs, LOST_MS)) {
          followNetGps();
          break;
        }
        // The net's time source (or nobody to follow): go free-running on the time
        // we have before the hold runs out, so the slots never stop (net.cpp drops
        // its schedule the moment synced() goes false).
        if (timebase::holdLeftMs() < 5000) goFree("GPS time lost");
      }
      break;
    case St::Free:
      if (s_relayDone) {  // passed on: follow that source, on its time
        followRelayed(", handover passed on");
        break;
      }
      if (s_handoverDone) {
        finishHandover();
        break;
      }
      // Our own GPS back while we are the net's source, and our free-running time
      // is still GPS time (a short GPS loss): back on GPS with no step for anyone.
      if (havePps && !s_relayLeft && !s_handoverLeft && gpsMatchesNet()) {
        goGps();
        break;
      }
      // Our own GPS locked while we are the net's source: announce UTC in our
      // next time beacons so the whole net steps with us, then switch.
      if (havePps && !s_relayLeft && !s_handoverLeft) {
        s_handoverLeft = HANDOVER_SOURCE;
        if (sayIt) terminal::printAsync("* GPS locked on the net's time source: announcing UTC in the next %d time beacons", HANDOVER_SOURCE);
        announcedMs = now ? now : 1;
      } else if (ppsGone && s_handoverLeft && !s_handoverDone) {
        s_handoverLeft = 0;  // GPS went again: stay free-running
      }
      break;
  }
}

void onBeacon(uint8_t srcAddr, const uint8_t* p, size_t plen, int64_t rxLocal) {
  if (g_settings.timeMode != TimeMode::Auto || plen < 13) return;
  uint8_t kind = p[8] == KIND_GPS ? KIND_GPS : KIND_FREE;
  uint32_t id = (uint32_t)p[9] | (uint32_t)p[10] << 8 | (uint32_t)p[11] << 16 | (uint32_t)p[12] << 24;
  if (id == myId()) return;
  int64_t remote = getI64(p) + (plen >= PAYLOAD_LEN_OLD ? getI64(p + 13) : 0);
  uint32_t now = millis() ? millis() : 1;
  switch (s_st) {
    case St::Listen:
      follow(kind, id, srcAddr, remote, rxLocal, "");
      break;
    case St::Gps:
      if (kind == KIND_GPS) {
        int64_t err = remote - timebase::toNetwork(rxLocal);
        if (err > STEP_US || err < -STEP_US) gpsSecondsCheck(remote, rxLocal, srcAddr, id);
        else if (better(kind, id, KIND_GPS, myId())) {
          if (!ago(s_betterGpsMs, s_betterGpsHold)) s_betterGpsHold = BETTER_GPS_HOLD_MS + (uint32_t)random(0, BETTER_GPS_JITTER_MS);
          s_betterGpsMs = now;
          if (!ago(s_netGpsMs, LOST_MS) || id == s_netGpsId || better(KIND_GPS, id, KIND_GPS, s_netGpsId)) {
            s_netGpsId = id;
            s_netGpsMs = now;
            s_netGpsAddr = srcAddr;
          }
        }
      }
      break;  // a free-running source gives way to us
    case St::Free:
      if (moving()) break;  // a handover is under way
      if (plen >= PAYLOAD_LEN_OLD && getI64(p + 13) != 0 && better(kind, id, KIND_FREE, myId())) {
        // A handover to a better source (a GPS node, or another net found by
        // scouting). Nodes that can't hear it still follow us, so pass it on in
        // our next time beacons before stepping ourselves.
        s_relayKind = kind;
        s_relayId = id;
        s_relayAddr = 0xFF;  // srcAddr is whoever passed it on; the source is named by ID
        s_relayDelta = remote - timebase::toNetwork(rxLocal);
        s_relayLeft = HANDOVER_RELAY;
        terminal::printAsync("* Handover to %s time from %s: passing it on in the next %d time beacons", kindName(kind),
                             net::nodeLabel(srcAddr), HANDOVER_RELAY);
        break;
      }
      if (better(kind, id, KIND_FREE, myId())) follow(kind, id, srcAddr, remote, rxLocal, ", giving way");
      break;
    case St::Follow:
      if (id == s_id) {
        int64_t err = remote - timebase::toNetwork(rxLocal);
        s_kind = kind;
        s_addr = srcAddr;
        s_heardMs = now;
        s_takeoverAt = 0;
        if (err > STEP_US || err < -STEP_US) {
          timebase::reset();
          timebase::syncFromBeacon(remote, rxLocal);
          stepped("the time source stepped");
        } else {
          timebase::syncFromBeacon(remote, rxLocal);
        }
      } else if (better(kind, id, s_kind, s_id) ||
                 (now - s_heardMs > LOST_MS && (kind == KIND_GPS || s_kind != KIND_GPS || now - s_heardMs > GPS_HOLD_MS))) {
        follow(kind, id, srcAddr, remote, rxLocal, better(kind, id, s_kind, s_id) ? ", a better source" : ", the last one went quiet");
      }
      break;
  }
}

size_t buildPayload(uint8_t* p, bool handover) {
  memset(p, 0, PAYLOAD_LEN);
  // The free-running source carries handovers in its ordinary time beacons.
  bool free = s_st == St::Free;
  bool relay = !handover && free && s_relayLeft > 0;
  // A follower's own-slot handover beacon: another net's source it found, or its GPS.
  bool ann = handover && s_st == St::Follow && s_annLeft > 0;
  if (ann) { relay = true; handover = false; }
  if (!handover && !relay && free && s_handoverLeft > 0) handover = true;
  uint32_t id = relay ? s_relayId : myId();
  p[8] = handover ? KIND_GPS : relay ? s_relayKind : myKind();
  p[9] = (uint8_t)id;
  p[10] = (uint8_t)(id >> 8);
  p[11] = (uint8_t)(id >> 16);
  p[12] = (uint8_t)(id >> 24);
  if (handover) {
    int64_t local = timebase::localUs();
    putI64(p + 13, timebase::ppsUtcAt(local) - timebase::toNetwork(local));
    if (s_handoverLeft > 0 && --s_handoverLeft == 0) s_handoverDone = true;
  } else if (ann) {
    putI64(p + 13, s_relayDelta);
    if (--s_annLeft == 0) s_annDone = true;
  } else if (relay) {
    putI64(p + 13, s_relayDelta);
    if (--s_relayLeft == 0) s_relayDone = true;
  }
  p[21] = net::sizeChunks();
  return PAYLOAD_LEN;
}

bool beaconing() {
  if (g_settings.timeMode != TimeMode::Auto) return false;
  if (s_st == St::Free) return true;
  return s_st == St::Gps && !ago(s_betterGpsMs, s_betterGpsHold);
}

bool gpsAcqBeaconing() {
  if (g_settings.timeMode != TimeMode::Gps || !timebase::synced() || timebase::source() != timebase::Src::Pps)
    return false;
  net::Role r = net::role();
  return r == net::Role::Manager || (r == net::Role::Static && net::myAddr() == 0);
}

bool handoverDue() {
  return g_settings.timeMode == TimeMode::Auto && s_st == St::Follow &&
         ((s_handoverLeft > 0 && !s_handoverDone) || (s_annLeft > 0 && !s_annDone));
}

// Report each other time source a scout hears once, with how far its time is
// from ours, so a split net shows why it doesn't merge.
static void scoutReport(uint32_t id, uint8_t kind, int64_t d) {
  // A scout also hears its own net's source on the acquisition channel.
  bool own = (s_st == St::Follow && id == s_id) || (s_st == St::Gps && id == netGpsSource()) || net::onOurNet(id);
  for (auto& x : s_scoutHeard) {
    if (x == id) return;
    if (!x) {
      x = id;
      int64_t a = d < 0 ? -d : d;
      terminal::printAsync("* Scout heard time source ID %08lX (%s), %c%lld.%03lld s from this net's time%s",
                           (unsigned long)id, kindName(kind), d < 0 ? '-' : '+', (long long)(a / 1000000),
                           (long long)(a / 1000 % 1000),
                           own ? " (this net's own source)" : a <= STEP_US ? " (same time: the nets should meet)" : "");
      return;
    }
  }
}

void onScoutBeacon(uint8_t srcAddr, const uint8_t* p, size_t plen, int64_t rxLocal) {
  if (g_settings.timeMode != TimeMode::Auto || plen < 13 || moving()) return;
  uint8_t kind = p[8] == KIND_GPS ? KIND_GPS : KIND_FREE;
  uint32_t id = (uint32_t)p[9] | (uint32_t)p[10] << 8 | (uint32_t)p[11] << 16 | (uint32_t)p[12] << 24;
  int64_t remote = getI64(p) + (plen >= PAYLOAD_LEN_OLD ? getI64(p + 13) : 0);
  int64_t d = remote - timebase::toNetwork(rxLocal);
  if (id != myId()) scoutReport(id, kind, d);
  if (id == myId()) return;
  // A source on our own net: a board that has just joined goes on sending
  // time beacons for a while, and before its in-net beacons are heard it
  // looked like another net's (0.35.0 bench: W6MRR-14 left the net for
  // W6MRR-3 that had joined it 37 s earlier).
  if (net::onOurNet(id)) return;
  if (d <= STEP_US && d >= -STEP_US) {
    // Same time, so the slot schedules line up, but another net's source: its
    // hop set differs from ours and both managers beacon in the same slot, so
    // the two nets can go on for hours without hearing each other's beacons.
    // If its source is better than ours, leave and join it. Members leave one
    // at a time as they scout; a manager left alone scouts too and follows.
    uint8_t ourKind;
    uint32_t ourId;
    if (s_st == St::Follow) { ourKind = s_kind; ourId = s_id; }
    else if (s_st == St::Free) { ourKind = KIND_FREE; ourId = myId(); }
    else if (s_st == St::Gps && beaconing()) { ourKind = KIND_GPS; ourId = myId(); }
    // On our own GPS, quiet: the net follows the best GPS we hear on it.
    else if (s_st == St::Gps && ago(s_netGpsMs, LOST_MS + SCOUT_MS)) { ourKind = KIND_GPS; ourId = s_netGpsId; }
    else return;
    // Same time: the nets merge slot by slot, so the bigger one wins whatever
    // its time source (a big free-running net takes in a small GPS one, and
    // its source takes over the GPS time in-net); then GPS, then lower ID.
    if (id == ourId || !otherNetBetter(theirSize(p, plen), kind, id, net::sizeChunks(), ourKind, ourId, true)) return;
    if (net::leaveForOtherNet()) {
      s_merges++;
      terminal::printAsync("* Found another net on this call with the same time (time source ID %08lX, %s): joining it",
                           (unsigned long)id, kindName(kind));
    }
    return;
  }
  if (s_st == St::Gps) {
    if (kind == KIND_GPS && id != netGpsSource()) gpsSecondsCheck(remote, rxLocal, 0xFF, id, theirSize(p, plen));
    return;
  }
  uint8_t ourKind;
  uint32_t ourId;
  if (s_st == St::Follow) { ourKind = s_kind; ourId = s_id; }
  else if (s_st == St::Free) { ourKind = KIND_FREE; ourId = myId(); }
  else return;
  if (id == ourId) return;
  if (ourKind == KIND_GPS) {
    // Our net is on GPS time. Another GPS whole seconds earlier counts (our
    // source has no leap-second count yet): announce it, our source corrects.
    // 1 s either way is a PPS pairing slip on one side: the better source wins.
    int64_t a = d < 0 ? -d : d;
    int64_t k = (a + 500000) / 1000000, resid = a - k * 1000000;
    if (kind != KIND_GPS || k < 1 || k > 30 || resid > 20000 || resid < -20000) return;
    if (k == 1) {
      if (!otherNetBetter(theirSize(p, plen), kind, id, net::sizeChunks(), ourKind, ourId, false)) return;
    } else if (d > 0 || k < LEAP_MIN_S) {
      return;
    }
  } else if (!otherNetBetter(theirSize(p, plen), kind, id, net::sizeChunks(), ourKind, ourId, false)) {
    // Other time: GPS wins whatever the size (the whole net steps to it
    // together), then the bigger net, then the lower ID.
    return;
  }
  s_relayKind = kind;
  s_relayId = id;
  s_relayAddr = 0xFF;  // an address on the other net means nothing here
  s_relayDelta = d;
  if (s_st == St::Follow) s_annLeft = ANNOUNCE_OWN;
  else s_relayLeft = HANDOVER_RELAY;
  // Its address belongs to the other net, so name it by ID only.
  terminal::printAsync("* Found another net on this call (time source ID %08lX, %s): moving this net to it",
                       (unsigned long)id, kindName(kind));
}

const char* stateName() {
  if (g_settings.timeMode != TimeMode::Auto) return "-";
  switch (s_st) {
    case St::Listen: return "listening for a time source";
    case St::Follow: return "following";
    case St::Gps: return beaconing() ? "own GPS, time source" : "own GPS (a better GPS source sends the beacons)";
    case St::Free:
      if (s_relayLeft || s_relayDone) return "time source (free-running), moving the net to a better source";
      if (s_handoverLeft || s_handoverDone) return "time source (free-running), handing the net over to its GPS time";
      return "time source (free-running)";
  }
  return "?";
}

void printStatus(Print& out) {
  if (g_settings.timeMode != TimeMode::Auto) return;
  out.printf("Time src:  %s", stateName());
  if (s_st == St::Follow)
    out.printf(" %s (%s, ID %08lX), heard %lu s ago%s", net::nodeLabel(s_addr), kindName(s_kind), (unsigned long)s_id,
               (unsigned long)((millis() - s_heardMs) / 1000), s_takeoverAt ? ", holding time" : "");
  out.printf("; GPS PPS %s; time steps %lu; scouts %lu, nets joined %lu%s\r\n",
             timebase::ppsFresh() ? (g_settings.powerSave ? "steady (not used: power save)" : "steady") : "none",
             (unsigned long)s_steps, (unsigned long)s_scouts, (unsigned long)s_merges,
             (s_annLeft || s_annDone) ? "; announcing another net's time" : "");
}

}  // namespace timesrc
