# Rules for using the radios (FCC Part 15 and Part 97)

[Back to the README](../README.md)

This page is for anyone setting up a node in the United States. It says which FCC rules
apply on each band, what the firmware does about them, what it leaves to you, and what
nobody has measured yet. It is the project's reading of the rules, not legal advice. The
rules change: check the current text at [ecfr.gov](https://www.ecfr.gov/current/title-47)
(47 CFR Part 15 and Part 97) before relying on any of it. Outside the US, none of this
applies; use your own country's rules.

**In short:**

- `set band 915` (the default) runs under **Part 15.247**, licence-free, as a frequency
  hopping system. Anyone may use it, for any lawful purpose, but the equipment rules are
  strict and these boards have not been tested against them (see
  [Equipment and authorization](#equipment-and-authorization)).
- `set band 33cm` and `set band 70cm` run under **Part 97**, the amateur service. Every
  node needs a licensed amateur as its control operator and that person's call sign as
  `mycall`. No business traffic, no encryption, station ID every 10 minutes. No equipment
  authorization is needed.
- The 33 cm band uses the same 127 channels as 915. A licensed operator who wants out of
  the Part 15 equipment questions can run the same net on `33cm`.

## Which band, which rules

| | 915 (Part 15) | 33cm (Part 97) | 70cm (Part 97) |
|---|---|---|---|
| Frequencies | 127 channels, 902.3-927.5 MHz, 200 kHz apart | same 127 channels | 10 channels, 433.1-434.9 MHz (movable with `set base70`) |
| Who may operate | anyone | licensed amateurs (Technician or higher) | licensed amateurs (Technician or higher) |
| Licence | none | yes, each node's `mycall` | yes, each node's `mycall` |
| Power limit | 1 W conducted (30 dBm), 6 dBi antenna, 15.247(b) | 10 W PEP for spread spectrum, 97.313(j) | 10 W PEP for spread spectrum, 97.313(j); 50 W PEP near some radar sites, 97.313(f) |
| Station ID | none | call sign every 10 min and at the end, 97.119 | same |
| Hopping | required (at least 50 channels, 400 ms dwell in 20 s) | optional; `set freq` runs on one channel | optional; `set freq` runs on one channel |
| Equipment authorization | required for marketed devices; 15.23 home-built exemption (see below) | none | none |
| Encryption | allowed (the firmware uses none) | not allowed, 97.113(a)(4) | not allowed |
| Status | secondary to licensed users; must accept interference, 15.5 | secondary to federal radar and to ISM devices, 97.303(b), (e) | secondary to federal radar, 97.303(b) |

`set band <band>` then `reboot` changes the band. All nodes of a net use the same band.
`status` shows the band and the rules it is running under.

## Part 15: the 915 band

The rules are 47 CFR 15.247 (frequency hopping in 902-928 MHz), 15.205 and 15.209
(restricted bands and the general emission limits), 15.5 (general conditions), 15.23
(home-built devices) and 15.203 (antennas).

### Hopping (15.247(a)(1))

| Rule | What it requires | What the firmware does |
|------|------------------|------------------------|
| Channel spacing | at least 25 kHz or the 20 dB bandwidth, whichever is greater | 200 kHz apart; a 125 kHz LoRa signal's 20 dB bandwidth should be about 125-140 kHz (**not measured**) |
| Number of channels | at least 50 when the 20 dB bandwidth is under 250 kHz | 127. The adaptive hop set and `set block` leave out at most 31, so at least 96 stay |
| Dwell | no more than 0.4 s on one channel in any 20 s | 120 ms slots; no channel is used more than 3 times in 20 s (317 ms of air time at most, even with voice). `test/host/test_hopseq.cpp` checks this over a million slots |
| Pseudo-random, equal use | channels from a pseudo-random list, each used equally on average | SHA-256 of the net call seeds a shuffle of all 127 channels every 127-slot epoch; substitutes for left-out channels rotate so use stays equal (within 0.3% in the host test) |
| Receivers follow | receivers match the hopping bandwidth and hop in step | every node hops on the same schedule from GPS or the net's time source |
| Continuous data (15.247(g)) | must still meet the rules when sending all the time | a node sends only in its own slots; a voice talker gets every slot but still follows the hop schedule and dwell limit |
| No fixed channel | a single channel isn't a hopping system | on 915, `set freq`, `hop off` and `time local` leave the node receive only. The CW/RTTY ID is never sent on 915 |

### Adapting and coordinating (15.247(h))

A hopping system may recognise busy channels
and leave them out of its own hop set by itself. That is what the adaptive hop set and
`set block` do, and the manager shares the result only with its own net. What 15.247(h)
does not allow is coordinating separate hopping systems "for the express purpose of
avoiding the simultaneous occupancy of individual hopping frequencies."

That rule is why independent hopping (each net seeded from its own net call) is the
default. **Orthogonal nets (`set group` with `set netnum`) are exactly that kind of
coordination: several nets share one seed and stay 12 channels apart so they never land
on the same channel. The firmware currently allows it on 915.** Our reading is that it
should not be used on 915 unless the nets together count as one system run by one
operator, and nobody has asked the FCC whether they do. Use orthogonal nets on 33cm, where
Part 97 has no such rule.

### Power and antennas (15.247(b), 15.203)

- **Conducted power:** at most 1 W (30 dBm) at the antenna connector with 50 or more
  hopping channels (15.247(b)(2)). The SX1276 boards top out at 17 dBm and the SX1262
  boards at 22 dBm, well under it. The RAK 1 W kit reaches 30 dBm at the antenna socket:
  that is the limit, not a margin.
- **Antenna gain:** the 1 W figure assumes an antenna of at most 6 dBi. For each dB of
  gain above 6 dBi, lower `set power` by the same dB (15.247(b)(4)). So a 9 dBi antenna on
  the 1 W kit means `set power 27` at most. The firmware doesn't know your antenna; it caps
  power only at the radio's own maximum.
- **The firmware does not limit power by band.** `set power` and adaptive power
  (`set apc on`, the default, which sends with the least power the farthest node needs)
  apply on every band.
- **Antenna connector (15.203):** a Part 15 transmitter must have a permanently attached
  antenna or a non-standard connector. These dev boards have SMA or U.FL connectors. Under
  the home-built exemption the rule is "as close as practicable" (15.23(b)); don't fit
  an antenna with more gain than the power allows.

### Emissions and band edges (15.247(d), 15.205, 15.209)

- **Outside 902-928 MHz:** in any 100 kHz outside the band, emissions must be at least
  20 dB below the strongest 100 kHz inside it (30 dB if measured as an average).
- **Band edges:** the lowest channel is at 902.3 MHz and the highest at 927.5 MHz. A
  125 kHz LoRa signal spans ±62.5 kHz, so the edges of the signal are about 240 kHz above
  902 MHz and 440 kHz below 928 MHz. That should leave room for the 20 dB rule, but the
  signal's skirts at 902.0 MHz have **not been measured** on any board.
- **Harmonics fall in restricted bands.** The 3rd harmonic of 902-928 MHz lands at
  2706-2784 MHz (restricted band 2690-2900 MHz), the 4th at 3608-3712 MHz (3600-4400 MHz)
  and the 5th at 4510-4640 MHz (4500-5150 MHz). In restricted bands emissions must meet the
  15.209 limit: 500 µV/m at 3 m (54 dBµV/m, averaged) above 960 MHz. A 30 dBm signal into a
  2 dBi antenna is about 127 dBµV/m at 3 m, so the 3rd harmonic must be about 73 dB down.
  The radio chips and the boards' output filters are designed for this, but **no board has
  been measured with this firmware**, and an external amplifier (the RAK 1 W kit) adds its
  own harmonics.
- **CW and RTTY ID:** only on the amateur bands, never on 915.

### Equipment and authorization

A Part 15 transmitter that is sold, or offered for sale, needs FCC certification
(15.201). These boards are dev boards, and certification, where a board or its radio module
has one, covers the device with the firmware and settings it was tested with. Loading this
firmware changes the hopping, timing and power, so a module's FCC ID does not by itself
show that a node running this firmware complies. Whether it does for a given board is an
open question.

What lets an individual run them is the **home-built exemption (15.23):** a device that
isn't marketed and isn't built from a kit, built in **quantities of five or fewer for
personal use**, needs no authorization. The builder must still meet the technical rules as
closely as practicable, using good engineering practice where they can't measure, and
15.5 still applies. Two consequences:

- **More than five nodes** is outside the plain words of 15.23. Whether a dev board plus
  this firmware counts as "home-built" at all is also unsettled.
- **Nobody may sell or give out ready-made Part 15 nodes** running this firmware without
  certification.

If you hold an amateur licence, `set band 33cm` uses the same channels and hardware under
Part 97, which has no equipment authorization. You then follow the Part 97 rules below,
and only licensed amateurs may operate those nodes.

### General conditions (15.5)

A Part 15 device may not cause harmful interference, must accept any interference it
receives, and must stop if the FCC says it causes harmful interference. The 902-928 MHz
band is shared with federal radar, ISM equipment, location services, amateurs and many
other Part 15 devices. Listen before talk (`set lbt on`, the default) holds a packet if
its channel is busy, and the adaptive hop set moves off busy channels.

### Who may use a 915 net

Anyone, licensed or not, for any lawful purpose, including business traffic. No call sign
or station ID is required. The firmware still uses each node's call sign as its address
in the net.

## Part 97: the 33 cm and 70 cm bands

The rules are 47 CFR 97.305 and 97.311 (spread spectrum), 97.307 (emissions), 97.309
(digital codes), 97.313 (power), 97.303 (band sharing), 97.119 (station ID), 97.113
(prohibited traffic), 97.115 (third-party traffic), 97.221 (automatic control) and
97.13 (RF exposure). [part97.md](part97.md) has the firmware settings: station ID modes,
`set base70`, orthogonal nets and how many nets fit.

### Who may use an amateur net

- Every transmitting node is an amateur station. It needs a **control operator** who holds
  an amateur licence (Technician or higher covers all of 33 cm and 70 cm), and its `mycall`
  must be that licensee's call sign, with an optional suffix such as W6MRR-2. The radio
  refuses to transmit on 33cm or 70cm until `mycall` looks like a call sign. It can't check
  that the call sign is yours.
- **No business traffic** and nothing for pay (97.113(a)(2), (3)). No obscene or indecent
  words, no false identification and no messages encoded to obscure their meaning
  (97.113(a)(4)). The
  firmware uses no encryption, and the packet format is documented in the source.
- **Unattended nodes, relays and the net manager** transmit by themselves. Automatic
  control of data emissions is allowed on 6 m and shorter wavelengths (97.221(b)), which
  covers both bands. The licensee remains responsible for every node with their call sign.
- **Voice** (Codec2) is sent as LoRa data under the control operator's push-to-talk, not
  automatically.
- **Unlicensed people** may pass messages over an amateur net only as third-party traffic
  under a licensee's supervision (97.115). A text typed on someone's phone by a non-ham is
  third-party traffic, so the licensee is responsible for what goes out.
- **Bridges between nets** (the Raspberry Pi bridge, and `#NET` texts that cross nets):
  a text from a 915 net, typed by anyone, retransmitted on a 33cm or 70cm net becomes
  third-party traffic on an amateur station. Under automatic control that is allowed only
  for data (97.115(c)), and the bridge's licensee is responsible for it (97.219 covers
  message forwarding). Business traffic from the 915 side must not cross. The bridge does
  not filter content today.

### Spread spectrum (97.305, 97.311)

Spread spectrum is authorized on the whole of both bands (97.305(c)). The hopping nets are
spread spectrum. A single-frequency net (`set freq <MHz>`) is a LoRa chirp signal on one
channel: whether that counts as spread spectrum or as a data emission is not settled. As
data it falls under 97.307(f)(6) on 70 cm, which allows unspecified digital codes only up
to 100 kHz bandwidth. LoRa at 125 kHz is wider. On 70 cm, `set sf 5` with `set bw 62.5`
fits inside 100 kHz either way. 33 cm (97.307(f)(7)) sets no such bandwidth.

Spread spectrum stations (97.311):

- may communicate only within FCC-regulated areas, or with stations in countries that
  allow it;
- may not use spread spectrum to obscure the meaning of a communication;
- must not cause harmful interference to other stations and must accept interference
  from them;
- must stop, or keep records of all spread spectrum traffic, if an FCC Regional Director
  asks.

The hop sequence is public: the net call, SHA-256, SipHash and a Fisher-Yates shuffle per
127-slot epoch, as written in `src/hopseq.h` and the design doc. Anyone with an SDR and the
net call can follow a net.

### Power (97.313)

- **Use the least power needed** (97.313(a)). Adaptive power (`set apc on`, the default)
  does that: each node sends with just enough for its farthest net member plus
  `set apcmargin`.
- **Spread spectrum: at most 10 W PEP** (97.313(j)). The boards top out at 22 dBm
  (160 mW), the 1 W kit at 30 dBm.
- **70 cm near some military radar sites:** at most 50 W PEP from the areas listed in
  47 CFR 2.106 (97.313(f)). These boards are far below that.

### Station ID (97.119)

Every station sends its call sign at least every 10 minutes during a communication and at
the end. An automatic CW ID may be no faster than 20 wpm.

The firmware does this on a **fixed frequency**, in the clear, so anyone can identify the
station without following the hops: `DE <mycall>` in CW at 20 wpm, then RTTY (45 baud,
170 Hz shift, ITA2; Baudot is a specified code under 97.309(a)). It sends the ID every
9 minutes while the node keeps transmitting and 20 s after it stops. Defaults: 914.9 MHz on
33 cm and 433.7 MHz on 70 cm; `set idfreq <MHz>` moves it. `set stationid lora` instead puts
the call sign only in LoRa packets, which identifies by data emission but only to a
receiver that hops with the net. A talker holding push-to-talk for more than 10 minutes goes
past the 10-minute ID; release it at least that often.

### Band edges and sharing (97.303, 97.307(b))

Emissions must stay inside the band (97.307(b)).

- **33 cm:** channels at 902.3-927.5 MHz sit well inside 902-928 MHz.
- **70 cm:** `set base70` accepts a first channel of 420.0-448.2 MHz. At the ends of that
  range a channel's centre sits exactly on 420.0 or 450.0 MHz, so half the 125 kHz signal
  falls outside the band. **Keep `base70` between 420.1 and 448.1 MHz.** The firmware does
  not check this yet. `set idfreq` accepts 420.0-450.0 and 902.0-928.0 MHz; keep the ID at
  least a few kHz inside the band.
- **33 cm, Colorado and Wyoming** (39°-42° N, 103°-108° W): no amateur transmissions on
  902.4-902.6, 904.3-904.7, 925.3-925.7 and 927.3-927.7 MHz (97.303(n)(3)). The firmware
  doesn't know where it is. In that area, block them on every node of the net:

  ```
  set block 902.4-902.6
  set block 904.3-904.7
  set block 925.3-925.7
  set block 927.3-927.7
  ```

  That is 8 channels; they then count against the 31 the net can leave out.
- **33 cm, parts of Texas and New Mexico** (31°41'-34°30' N, 104°11'-107°30' W): no 33 cm
  amateur transmissions at all (97.303(n)(2)). Use 915 or 70 cm there.
- **70 cm, north of Line A** (near the Canadian border): no transmissions in 420-430 MHz
  (97.303(m)(1)). The default plan at 433.1-434.9 MHz is fine; don't move `base70` below
  430 there.
- **Both bands** are shared with federal radiolocation, which has priority
  (97.303(b)). 33 cm amateurs must also accept interference from ISM devices and Part 15
  users (97.303(e)), including 915 nets of this firmware.
- **Band plans:** the 433-435 MHz default stays clear of the 432-433 MHz weak-signal and
  435-438 MHz satellite segments, but some areas use it for links or ATV. Check with your
  regional frequency coordinator (for example NARCC in Northern California) before regular
  use.

### Emissions and spurious signals (97.307)

Emissions may use no more bandwidth than needed (97.307(a)), must not splatter onto
adjacent frequencies (97.307(b)), and spurious emissions must be reduced as far as
practicable (97.307(c)). Above 225 MHz Part 97 sets no number in dB; if a spurious signal
causes harmful interference, the licensee must fix it. The CW ID keys the radio's carrier
on and off; its key clicks have **not been measured**. 70 cm needs the 433 MHz version of a
board: a 915 MHz board's output filter isn't made for 433 MHz, and the reverse.

## RF exposure (15.247(i), 97.13(c))

Both services require that people near the antenna stay within the FCC exposure limits
(47 CFR 1.1310). For the general public the limit is f/1500 mW/cm² (0.61 mW/cm² at
915 MHz, 0.29 mW/cm² at 433 MHz). Rough distances at which a node sending all the time
would reach that limit, before the TDMA duty cycle lowers the average further:

| Setup | Peak EIRP | Distance |
|-------|-----------|----------|
| 22 dBm, 2 dBi antenna, 915 MHz | 0.25 W | about 6 cm |
| 22 dBm, 2 dBi antenna, 433 MHz | 0.25 W | about 8 cm |
| 30 dBm (1 W kit), 6 dBi antenna, 915 MHz | 4 W | about 23 cm |

Amateur licensees must evaluate their station under 97.13(c). With these powers that is
quick, but keep high-gain antennas on the 1 W kit away from people.

## What has not been measured

None of the following has been checked with test equipment on any board running this
firmware. Until it has, the claims above are design intent:

- the 20 dB bandwidth of a channel, and the spacing it needs;
- out-of-band emissions at 902 and 928 MHz, and at the 70 cm band edges;
- harmonics and spurious emissions in the restricted bands, with and without the 1 W kit;
- conducted power against the `set power` setting on each board (the 1 W kit below 9 dBm
  in particular);
- key clicks of the CW ID;
- on-air dwell time per channel (the host test checks the schedule, not the radio).

## Points that are unsettled

- Whether orthogonal nets (`set group`) on 915 are allowed under 15.247(h). Our reading:
  not between separately run nets.
- Whether a dev board with this firmware counts as home-built under 15.23, and how the
  five-device limit applies to a bench of more nodes.
- Whether a single-frequency LoRa net on 70 cm counts as spread spectrum or as data with a
  100 kHz limit.
- How a Pi bridge should handle third-party and business traffic crossing from a Part 15
  net into an amateur net.
