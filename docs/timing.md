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

With a TX latency of about 2 ms and a retune of a few hundred microseconds that is about
**4 ms**. The 6-symbol preamble (6 ms at SF7) gives a little more, but the budget does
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

Not measured yet. Results from real 24-hour and 72-hour runs go here, one row per
processor and radio combination.

| Processor + radio | Board types (envs) | 24 h | 72 h |
|---|---|---|---|
| ESP32-S3 + SX1262 | heltec_v3, tbeam_supreme, xiao_s3_wio, xiao_s3_wio_voice | not run | not run |
| ESP32 + SX1276 / SX1278 | lora32_v21, heltec_v2, tbeam, tbeam_433 | not run | not run |
| ESP32 + SX1262 / SX1268 | tbeam_sx1262, tbeam_sx1262_433, e22_400m_esp32 | not run | not run |
| nRF52840 + SX1262 | rak4631, rak3401_1w | not run | not run |

For each one the table will give: maximum sync error, late transmissions, missed slots
and guard violations, and the p99 of each distribution, with the report file linked.
