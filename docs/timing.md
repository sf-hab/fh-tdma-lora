# Slot timing: budget and measurements

Every node transmits only in its own 120 ms slot, on that slot's hop channel. This
page shows how much timing error the slot design allows (the budget), where the
error comes from, and how to measure what each board type actually does over a 24-hour
or 72-hour run.

Two kinds of figure are on this page, and they are labelled:

- **Calculated**: worked out from the design, the firmware and data sheets. Not
  measured.
- **Measured**: from real boards, with the `timing` command and the report script
  below. Only these count as results.

## The slot

| | Value | Where it is set |
|---|---|---|
| Slot time T | 120 ms | `SLOT_US`, config.h |
| Guard time G | 5 ms: G/2 at the start of the slot, G/2 at the end | `GUARD_US` |
| Transmission starts | G/2 = 2.5 ms into the slot (network time) | radio.cpp |
| Latest end of a transmission | T - G/2 = 117.5 ms (the sender checks this before it starts; if the packet wouldn't fit, it waits for its next slot and counts a *late TX*) | radio.cpp |
| Largest packet | 57 bytes: 105.7 ms on air at SF7 / 125 kHz, preamble 6 | config.h |
| Time beacons | every 32nd slot (3.84 s), plus once per 127-slot epoch on the acquisition channel | timesrc.cpp |

```
 slot start                                                               slot end
 |<- G/2 ->|<-TX latency->|<-------- packet on air (up to 105.7 ms) -------->|  ...  |<- G/2 ->|
 0        2.5 ms         ~4.5 ms                                          ~110 ms        117.5   120 ms
 receiver: wakes at 0, retunes to the hop channel, listens            next slot: retunes away
```

The receiver retunes at its own slot boundary. A packet is lost if it starts before the
receiver has retuned, or is still on the air when the receiver retunes for the next slot.

## Timing budget (calculated)

What matters is the error **between** two nodes: the sender's clock against the
receiver's clock (relative error, sender ahead = positive).

**Early side** (packet must not start before the receiver listens):

&nbsp;&nbsp;&nbsp;&nbsp;relative error < G/2 + sender's TX latency - (receiver's slot start delay + retune time)

With a TX latency of about 2 ms and a retune of about 1.3 ms that is about **3 ms**. (On
SX1262 boards the retune took 6-10 ms until the radio was kept on its crystal oscillator in
standby; with it, one board measured 1.15-1.3 ms, at most 4.6 ms, over 455 slots.) The 6-symbol preamble (6 ms at SF7) gives a little more, but the budget does
not count on it.

**Late side** (packet must end before the receiver retunes away):

&nbsp;&nbsp;&nbsp;&nbsp;relative error < T - G/2 - TX start delay - TX latency - airtime, and never less than **G/2 = 2.5 ms**

The sender's own check guarantees the 2.5 ms. Real packets have more room, because the
sender's start and latency are taken out of that 2.5 ms only when the packet would
otherwise not fit:

| Packet | Airtime (SF7, calculated) | Room at the end of the slot, with 2 ms TX latency |
|---|---|---|
| 57 bytes (voice, largest) | 105.7 ms | 9.8 ms |
| 48 bytes (text) | 95.5 ms | 20.0 ms |
| 28 bytes (time beacon) | 64.8 ms | 50.7 ms |

So the tightest limit anywhere is **2.5 ms of relative clock error** (late side, worst-
length packet), and in practice about 4 ms (early side) for most packets.

### Where the error comes from (calculated estimates)

| Source | Size | Notes |
|---|---|---|
| GPS PPS edge | under 1 us | u-blox class modules; other modules unknown |
| PPS interrupt latency | a few us on ESP32; nRF52840 a few us, more when Bluetooth's SoftDevice is busy | timestamp taken in the interrupt |
| Crystal drift between syncs | 10-20 ppm before the rate is learned, about 1 ppm after (8 syncs) | at 1 ppm: 4 us between beacons (3.84 s), 1 us between PPS edges |
| Holdover, own GPS | PPS gap of up to 120 s at a few ppm left over: up to about 250 us | then the node stops transmitting until PPS returns |
| Holdover, beacon follower | up to 60 s without a beacon once locked (25 s before): up to about 100 us (locked) or 500 us (not yet locked) | |
| Beacon time stamp | the sender's per-packet TX latency spread (measured: TX latency) | the stamp is the predicted end of the packet |
| RX-done timing, different radio chips | unknown: SX1276 and SX1262 may report end of packet at slightly different times | shows as a different mean RX arrival between board types |
| Radio propagation | 3.3 us per km: 33 us at 10 km, 170 us at 50 km | beacon followers are behind by this; not corrected |
| Radio task wake-up | a few us (the task sleeps until 1.5 ms before the slot, then waits in a loop) | longer if another task or Bluetooth holds core 0 |
| Flash writes (settings, firmware update) | tens of ms with both cores stopped | the radio is held during a firmware update |

**Expected relative error** (calculated): a few tens of microseconds between two boards
on their own GPS; under about 0.3 ms between a beacon follower and its source at bench
distance, up to 0.5 ms in holdover. That is well inside the 2.5 ms budget. The long runs
below are there to show whether that holds, and to catch the rare cases (a stalled task, a
clock step, a busy core) that a short test misses.

## What the firmware measures

`timing` prints a summary; `timing csv` prints one `$TM` line for the report script;
`timing reset` starts over. Counting starts at boot.

| Figure | What it is |
|---|---|
| Sync error (PPS) | at each PPS edge: how far the clock had drifted since the last edge, before it was corrected |
| Sync error (beacon) | the same at each time beacon from the net's time source: this is the follower's error against its source |
| Slot start delay | how late the radio task started each slot |
| Retune + RX | time the receiver is deaf at the start of each slot |
| TX start delay | how late each transmission started after its planned time (G/2) |
| TX latency | per packet: from start of transmit to TX done, minus the computed airtime |
| RX arrival | for each packet heard from our net: its estimated start on the air minus (slot start + G/2). Its mean is about the sender's TX latency; its spread is the relative clock error plus latency spread |
| Guard margins | own TX end to slot end; slot start to the start of each packet heard; end of each packet heard to slot end. **Below zero = a guard violation**: the packet was on the air outside its slot |
| Missed slots | slots the radio task never started (it came back more than one slot late), plus slots kept silent because a retune failed |
| Late TX | packets that no longer fitted in their slot and waited for the next one |
| TX past slot end | transmissions still on the air when the next slot started |
| Sync glitches, clock steps | readings over 1 ms that were ignored; real steps (new time source, GPS reacquired) |

Packets that are lost entirely (for example because they were badly out of their slot)
can't be measured by the receiver; they show as loss in `stats`.

## Running a 24-hour or 72-hour test

1. Put every board type you want results for on the net, two or more of each if you
   can, at least one with GPS and one without (so both sync paths are measured). Leave
   the settings as they are for normal use. Don't flash or change settings during the
   run; a board that reboots is counted from its reboot on and listed in the report.
2. Start the logger with timing lines every 10 minutes:
   - Raspberry Pi: `./log_all.sh -t 10`
   - Windows PC: `.\log_all.ps1 -TimingMin 10`

   Both can run at the same time for boards on the Pi and on the PC. The board the Pi
   bridge uses is not logged while the bridge runs.
3. After 24 hours, make the 24-hour report (the logger can keep running):

   `python3 tools/timing_report.py logs/<folder> --hours 24 --md timing-24h.md`

   After 72 hours, the full run:

   `python3 tools/timing_report.py logs/<folder> --md timing-72h.md --series timing-72h.csv`

   Give the Pi folder and the PC folder together to get one report. On Windows use
   `py tools\timing_report.py logs\<folder> ...`.

The report has one table per board type and one per board, with p99 and worst case for
each figure, late TX, missed slots, guard violations and reboots, then a detail section
per board. `--series` writes each 10-minute interval's worst values to a CSV file for a
graph over time.

## Measured results

### 24 hours, ESP32-S3 + SX1262 (measured)

Run 2026-12-28 06:09 to 2026-12-29 06:05 PST, firmware 0.38.4, eleven boards on one net,
logged from the Pi and two PCs: seven heltec_v3 (W6MRR-2, -8, -14, -17, -19, -69, -99; -2
has no GPS fix), one tbeam_supreme (W6MRR-88) and three xiao_s3_wio (W6MRR-3, -33, -44).
W6MRR-3 was the net manager. Figures in microseconds.

| Figure | heltec_v3 (7 boards) | tbeam_supreme (1) | xiao_s3_wio (3) |
|---|---|---|---|
| Sync error at PPS: p99 / max | under 10 / 548 | under 20 / 538 | under 10 / 538 |
| Sync error at time beacon: p99 / max | under 200 / 628 | under 200 / 550 | under 500 / 491 |
| Retune + RX start at each slot: mean / max | 6 400 / 13 923 | 6 500 / 10 315 | 6 300-6 400 / 10 247 |
| TX start delay: mean | 4 400 (W6MRR-8: 1 100) | 4 500 | 4 200-4 300 |
| TX latency: mean / max | 1 890 / 2 330 | 1 940 / 2 266 | 1 970 / 2 305 |
| Late TX (didn't fit, sent a slot later) | 36 (0.09%) | 8 (0.13%) | 495 (0.44%), 491 of them on the manager |
| Missed slots | 0 of 4 871 817 | 0 of 686 413 | 0 of 2 108 702 |
| RX guard violations (packets heard partly outside their slot) | 25 of 1 055 735 | 2 of 147 533 | 8 of 361 636 |
| Smallest room left at the slot end (packets heard) | 64 | 60 | 126 |
| Own TX still on the air at the next slot | 3 | 1 | 4 (manager) |

What it shows:

- **Clocks are well inside the budget.** On its own GPS a board's clock is within 10 us of
  the PPS 99% of the time; boards that stayed on their own GPS all day never passed 14 us.
  Following time beacons a board is within 0.2-0.5 ms (99%), at most 0.63 ms (W6MRR-2,
  beacons only: 0.37 ms). The PPS figures of about 0.5 ms come when a board switches between
  its own GPS and the net's beacons: beacon time sits about 0.5 ms from GPS time.
- **The slot start was the problem.** Every slot's retune took 6-10 ms instead of about
  1.3 ms, longer than the 2.5 ms the guard gives. So transmissions started about 4.4 ms
  late, receivers were sometimes still retuning when a packet's preamble began, and the
  longest packets ended as little as 60 us before the slot end. Likely cause, from the radio
  library's code (the 5 ms matches the measured minimum of 6.0 ms): it put
  the SX1262 in standby on its RC oscillator before each receive, which switches the TCXO off
  and then waits 5 ms for it to start again. The firmware now keeps the crystal oscillator
  running in standby (except in power save). Not yet measured after the fix.
- No slot was missed. About 2 packets in 100 000 were partly outside their slot; a few of those counts are readings across a change of time source.
- The manager (W6MRR-3) sends far more than the others (beacons every frame) and had the
  most packets that didn't fit (0.6% of its transmissions) and 4 still on the air at the next
  slot: the late slot start hits it most.
- Four boards on the PCs (W6MRR-8, -19, -44, -88) changed time source (own GPS, net beacons,
  free-running) every 10-30 minutes; the boards on the Pi stayed on their own GPS. Not
  explained yet.
- Two boards crashed and restarted: W6MRR-8 and W6MRR-19 (see the 72-hour results).

### 72 hours, ESP32-S3 + SX1262 (measured)

Run 2026-12-28 06:09 to 2026-12-31 06:06 PST, the same eleven boards and firmware as the
24-hour run (its first 24 hours are the 24-hour run). Boards logged on the PCs started 6-22
minutes after the Pi, so they have 71.4-71.8 hours. W6MRR-8 was unplugged for 21 minutes
on 12-30 and isn't logged then. Figures in microseconds.

| Figure | heltec_v3 (7 boards) | tbeam_supreme (1) | xiao_s3_wio (3) |
|---|---|---|---|
| Sync error at PPS: p99 / max | under 10 / 961 | under 20 / 911 | under 10 / 617 |
| Sync error at time beacon: p99 / max | under 200 / 967 | under 200 / 740 | under 200 / 701 |
| Retune + RX start at each slot: mean / max | 6 380-6 480 / 15 594 | 6 500 / 12 764 | 6 320-6 380 / 13 650 |
| TX start delay: mean (boards that kept one time source) | 4 400-4 480 | - | 4 160-4 220 |
| TX latency: mean / max | 1 890 / 2 336 | 1 930 / 2 352 | 1 960 / 2 305 |
| Late TX (didn't fit, sent a slot later) | 92 (0.08%) | 13 (0.08%) | 1 495 (0.44%), 1 476 of them on the manager |
| Missed slots | 0 of 14 737 252 | 0 of 2 094 710 | 0 of 6 365 336 |
| RX guard violations (packets heard partly outside their slot) | 33 of 3 189 616 | 3 of 453 032 | 10 of 1 090 062 |
| Smallest room left at the slot end (packets heard) | 44 | 52 | 42 |
| Own TX still on the air at the next slot | 9 | 2 | 14 (11 on the manager) |
| Crashes | 2 (W6MRR-8, W6MRR-19) | 0 | 0 |

What it shows:

- **The same picture as 24 hours**, with no drift over three days: no missed slot, clocks
  within 1 ms at worst (0.97 ms, W6MRR-19, at a change of time source), the slow retune at
  every slot, about 1 packet in 100 000 partly outside their slot.
- **Three crashes, all from one cause.** W6MRR-8 (12-28 18:42), W6MRR-19 (12-29 05:00) and
  W6MRR-11 (tbeam_433, older firmware without `timing`, 12-28 06:14) restarted when the
  radio task watchdog fired, 15 seconds after the board moved the net to its own GPS time
  (`Time step (handover to GPS time)` in the log). That move resets the clock from the main
  loop. If it lands while the radio task is working out its next wake-up, the wake-up time is
  read on the new clock as years away, and nothing wakes the task again before the 15 s
  watchdog. 3 of the 23 handovers in the logs crashed. The boards on the Pi stayed on their own
  GPS, never handed over and never crashed. The radio task now wakes at least every two
  slots, so a clock reset can't leave it asleep. Not yet measured after the fix.

### Every combination

| Processor + radio | Board types (envs) | 24 h | 72 h |
|---|---|---|---|
| ESP32-S3 + SX1262 | heltec_v3, tbeam_supreme, xiao_s3_wio, xiao_s3_wio_voice | measured (above), before the retune fix | measured (above), before the retune fix |
| ESP32 + SX1276 / SX1278 | lora32_v21, heltec_v2, tbeam, tbeam_433 | not logged (W6MRR-11, tbeam_433, ran older firmware without `timing`) | not run |
| ESP32 + SX1262 / SX1268 | tbeam_sx1262, tbeam_sx1262_433, e22_400m_esp32 | not run | not run |
| nRF52840 + SX1262 | rak4631, rak3401_1w | not logged (the Windows logger got no output from the RAK) | not run |
