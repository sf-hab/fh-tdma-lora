<!-- project header: keep the same in fh-tdma-lora, fhtdma-install, fhtdma-pi and fhtdma-web -->
<img src="docs/logo.svg" width="48" height="48" alt="FH-TDMA LoRa logo">

**FH-TDMA LoRa**: frequency-hopping LoRa networking, licence-free or amateur.
This repository is the node firmware.

| I want to... | Go to |
|---|---|
| install a node | [Setup utility](https://github.com/sf-hab/fhtdma-install/releases/latest) (Windows, Linux) |
| use my radio | [Phone terminal](https://sf-hab.github.io/fhtdma-web/) (browser, USB or Bluetooth) |
| build or develop | [Firmware](https://github.com/sf-hab/fh-tdma-lora) and hardware documentation |
| connect networks | [Raspberry Pi bridge](https://github.com/sf-hab/fhtdma-pi) |

To send a first message you don't need to clone anything: flash two boards with the setup
utility, then open the phone terminal.

---

# FH-TDMA LoRa node firmware

Firmware for a frequency-hopped TDMA LoRa network: US 902-928 MHz under FCC Part 15.247,
or the 33 cm and 70 cm amateur bands under Part 97. Time comes from GPS (PPS) where a
node has it, and otherwise from a node the net chooses as its time source. Current
version: **0.39.0**.

| Board | Radio | PlatformIO env |
|-------|-------|----------------|
| Heltec WiFi LoRa 32 V3 / V3.2 (ESP32-S3) | SX1262 | `heltec_v3` (default; voice with a mic, amp and PTT wired) |
| LilyGO T3 LoRa32 V2.1_1.6 | SX1276 | `lora32_v21` |
| LilyGO T-Beam v1.0/1.1/1.2 (built-in GPS) | SX1276 or SX1262 | `tbeam`, `tbeam_sx1262` (433 MHz: `tbeam_433`, `tbeam_sx1262_433`) |
| LilyGO T-Beam Supreme (ESP32-S3, built-in GPS) | SX1262 | `tbeam_supreme` |
| Seeed XIAO ESP32-S3 + Wio-SX1262 | SX1262 | `xiao_s3_wio` (`xiao_s3_wio_voice` with voice) |
| Ebyte E22-400M22S on an ESP32 DevKitC | SX1262, 410-493 MHz | `e22_400m_esp32` (70 cm Part 97 only) |
| Heltec WiFi LoRa 32 V2 | SX1276 | `heltec_v2` |
| RAK WisBlock RAK4631 / RAK4630 (nRF52840) | SX1262 | `rak4631` |
| RAK 1 W kit: RAK3401 (nRF52840) + RAK13302 amplifier, up to 30 dBm | SX1262 | `rak3401_1w` |
| Ebyte E77-400M22S (STM32WLE5) on the E77-400MBL-01 board | built-in SX126x, 410-510 MHz | `e77_400m` (70 cm Part 97 only) |

All boards use the same packet format and settings, so they can share a net (on the same
band). Run on hardware so far: Heltec V3.2, XIAO ESP32-S3 + Wio-SX1262, T-Beam Supreme and
RAK4631 boards on one 915 MHz net (up to 12 boards), and four 433 MHz T-Beams (`tbeam_433`) on
a 70cm net, joined to the 915 net by a Pi bridge. Tested: static and managed slots, time with
and without GPS (nets that split find each other and join), drive tests with a board in a car,
CW/RTTY station ID, the Pi bridge, and voice (Codec2 2400 bit/s is good with good audio
hardware and the levels set right; see Getting good voice in docs/using-the-net.md). The other
builds (`lora32_v21`, `tbeam`, `tbeam_sx1262`, `tbeam_sx1262_433`, `e22_400m_esp32`,
`heltec_v2`, `rak3401_1w`) are compile-checked only.
Design doc: https://claude.ai/artifact/E8x5DL42hH3cXBXfDEWVhU

**Phone page:** https://sf-hab.github.io/fhtdma-web/ runs a node from a phone over USB or
Bluetooth, and can be installed to the home screen (docs/phone.md).

<img src="docs/phone-page-qr.png" alt="QR code for the phone page" width="140">

**In this file:** Quick start · Wiring at a glance · How it works · Build and flash · Code layout

**More in [docs/](docs/):**

| Page | What's there |
|------|--------------|
| [Quick start](docs/quick-start.md) | New here? Boards in hand to a working net with texts going through, one page |
| [Setup utility](docs/setup-utility.md) | Windows and Linux: flash a board and set its net, call sign, band and GPS pins in one window |
| [Linux and Raspberry Pi](docs/linux.md) | The `dialout` group, `send_all.sh`, `log_all.sh`, `boards.sh`, `upload_all.sh`, with the Pi bridge |
| [Wiring](docs/wiring.md) | Every board: GPS and PPS, Heltec V3 and XIAO audio and PTT (with the V2 pin-card labels), E22 module, RAK slots, slot pulse |
| [Using the net](docs/using-the-net.md) | Voice, position reports, texts, busy channels and blocks, fixed-frequency nets, adaptive power, spreading factor and bandwidth, power save |
| [Other boards](docs/boards.md) | LilyGO T-Beam and T-Beam Supreme, Seeed XIAO ESP32-S3, Ebyte E22-400M22S, RAK WisBlock, Ebyte E77 |
| [Rules for using the radios](docs/regulatory.md) | FCC Part 15 and Part 97: power, station ID, band edges, emissions, equipment, who may use a net, what hasn't been measured |
| [Amateur bands (Part 97)](docs/part97.md) | 33 cm and 70 cm, station ID, orthogonal nets, capacity |
| [Noise survey](docs/noise-survey.md) | Wardriving: map where the band is noisy, real signals or receiver overload |
| [Terminal commands](docs/commands.md) | Every command, grouped |
| [Time, GPS and a bench test](docs/time-and-gps.md) | How nodes agree on time with or without GPS, a bench test, GPS noise that prevents a fix |
| [Slot timing](docs/timing.md) | The timing budget of a slot, what `timing` measures, and how to run and report a 24-hour or 72-hour timing test |
| [Phone terminal](docs/phone.md) | Run a node from a phone over USB or Bluetooth (Android Chrome; iPhone with Bluefy): buttons, node list, map, texts, saved log |
| [Firmware update over Bluetooth](docs/firmware-update.md) | New firmware from the phone page, no cable: signed files, board type check, goes back by itself if the new firmware fails |
| [Pi bridge](https://github.com/sf-hab/fhtdma-pi) (separate repo) | Raspberry Pi at a high site joining nets: `@CALL` and `@ALL` across nets, Pi-to-Pi over Ethernet, link page in a browser |

## Quick start

New to the project? Follow [docs/quick-start.md](docs/quick-start.md) instead: the same steps
with the setup utility, one at a time, and what to check. The list below is the short version
for people who know the commands.

1. **Flash** every board: the [setup utility](docs/setup-utility.md) (Windows or Linux)
   flashes and sets up one board at a time and does steps 2 and 3 as well. On Linux, first
   `sudo usermod -aG dialout $USER` and log in again ([Linux](docs/linux.md)). Or
   `.\upload_all.bat` (Linux: `./upload_all.sh`) flashes
   them all at once (it picks each board's build; `boards.txt` for board types it can't tell
   apart; see Build and flash).
2. **Per node**, one board at a time (PuTTY or `pio device monitor`):
   `set mycall <CALL>`, a call sign of its own. Two boards must never share one (the
   manager refuses the second, and a bridge can't tell them apart). On the amateur bands
   nothing transmits without it.
3. **Same on every node**, easiest with `send_all.bat` or a settings file
   (`send_all.bat -File net.txt`; on Linux `./send_all.sh -f net.txt`):
   - `set call <NETCALL>`: the net call seeds the hop sequence.
   - `set band 915|33cm|70cm`, then `reboot`.
   - Time: keep the default `set time auto`. Nodes with a GPS fix use it, the rest follow
     a time source the net picks by itself.
   - `set power <dBm>`, the maximum. Adaptive power keeps it lower when it can.
   - Only if you use them: `set sf`, `set group` / `set netmode static`, `set block ...`.
4. **Check:** after about 30 s `status` shows "synced" and a net role, and `who` lists the
   net (the same list on every board: otherwise see `scout` and `rejoin` in
   [Time, GPS](docs/time-and-gps.md)). Then `text` sends messages, `pos` shows positions,
   `links` shows who hears whom, `scan` shows busy channels.
5. **Optional per node:** `set pos <lat> <lon>` (no GPS), `set powersave on` (trackers),
   `set voice off` (no audio hardware), `set portable on` (a board that will travel in a car
   or with a hiker: it never runs the home net, see
   [Portable boards](docs/using-the-net.md#portable-boards-set-portable-on)).

An example `net.txt` for `send_all.bat -File` (one command per line, `#` starts a comment):

```
# net settings for the bench
set call W6MRR
set band 33cm
set time auto
set power 2
903.0-903.6      # a bare frequency or range is sent as "set block ..."
```

## Wiring at a glance

GPIO numbers, 3.3 V logic only, GND common to everything. Details, built-in pins and
pins to avoid for each board: [docs/wiring.md](docs/wiring.md).

| Board | GPS TX → ESP32 | ESP32 → GPS RX | GPS PPS | Also wire |
|---|---|---|---|---|
| Heltec V3 / V3.2 | GPIO1 | (none) | GPIO7 | mic, amp, PTT: see below |
| Heltec V2 | GPIO23 | GPIO17 | GPIO39 | |
| LilyGO T3 LoRa32 V2.1 | GPIO34 | GPIO4 | GPIO39 | |
| LilyGO T-Beam (all) | built in | built in | built in | nothing |
| LilyGO T-Beam Supreme | built in | built in | built in | nothing |
| XIAO ESP32-S3 + Wio-SX1262 | GPIO44 (D7) | GPIO43 (D6) | GPIO1 (D0) | voice build: mic, amp, PTT on D1-D5, see below |
| RAK4631 / RAK 1 W kit | slot A | slot A | slot A | nothing: GPS module in sensor slot A |
| E22-400M22S + DevKitC | GPIO16 | GPIO17 | GPIO4 | E22: SCK 18, MISO 19, MOSI 23, NSS 5, NRST 27, BUSY 26, DIO1 33, RXEN 14, TXEN 13, 3.3 V |
| E77-400MBL-01 | PB7 | PB6 | PB12 | nothing: the radio is in the module |

GPS power: 3V3 and GND. "ESP32 → GPS RX" is optional (GPS power save only). Change the
GPS pins with `set gps <rx> [tx] [pps]` and `reboot`.

Heltec V3 audio (one I2S bus) and PTT. In brackets: the label at that spot on a printed
Heltec V2 pin card.

| Heltec V3 | Wire to |
|---|---|
| GPIO4 ("14") | INMP441 SCK and MAX98357A BCLK |
| GPIO5 ("12") | INMP441 WS and MAX98357A LRC |
| GPIO2 ("26") | INMP441 SD (INMP441 L/R to GND, VDD to 3V3) |
| GPIO6 ("13") | MAX98357A DIN (VIN 5V or 3V3; speaker on + and - only) |
| GPIO20 ("17") | PTT button to GND |
| GPIO1 ("33", the first one) / GPIO7 ("21") | GPS TX / GPS PPS |

XIAO voice build (`xiao_s3_wio_voice`), same parts on the same I2S bus:

| XIAO | Wire to |
|---|---|
| D3 (GPIO4) | mic SCK/BCLK and MAX98357A BCLK |
| D4 (GPIO5) | mic WS/LRCL and MAX98357A LRC |
| D1 (GPIO2) | mic SD/DOUT (L/R or SEL to GND, power from 3V3) |
| D5 (GPIO6) | MAX98357A DIN (VIN 5V or 3V3; speaker on + and - only) |
| D2 (GPIO3) | PTT button to GND |

An SPH0645 mic works on the same pins with `audio mictype sph0645`. Full table, power pins
and building tips: [Voice wiring](docs/wiring.md#voice-wiring-microphone-amplifier-and-push-to-talk).

A node at a Raspberry Pi bridge needs only its USB cable ([fhtdma-pi](https://github.com/sf-hab/fhtdma-pi)).

## How it works

- **TDMA:** slot T = 120 ms, guard G = 5 ms (TX starts 2.5 ms into the slot), N slots per
  frame (default 8, up to 256). Text packets are 48 bytes (95.5 ms at SF7/125 kHz, 42
  characters each; longer texts up to 200 characters go as several); voice packets and
  beacons are up to 57 bytes (105.7 ms).
- **Hopping:** every slot on a new channel, in an order seeded by the net call sign
  (`set call`, same on every node). 127 channels on 902.3-927.5 MHz; on 70 cm, 10
  channels on 433.1-434.9 MHz (movable, `set base70`). Worst-case dwell is 317 ms per 20 s on one channel (Part
  15 limit 400 ms).
- **Call signs:** each node has its own call sign (`set mycall`, up to 8 characters),
  shown on every received line, message and the OLED. Packets carry a 1-byte node ID.
- **Slots:** in managed mode (default) a net manager hands out slots; in static mode a
  node's slot is its `set id`.
- **Time:** `set time auto` (default): a node's own GPS (PPS) when it has a fix, else the
  time beacons of the best source heard (GPS before free-running, then the lower ID), else
  the node becomes the source itself. Time sources hand over by themselves.
- **Voice (Heltec V3, XIAO voice build):** Codec2 push-to-talk at 2400 (default), 1600 or 1200 bit/s.
  The talker gets every slot while PTT is held.
- **Bands:** `set band 915` (Part 15, default), `33cm` or `70cm` (Part 97: needs
  `set mycall`; identifies by CW and RTTY on a fixed frequency).
- **Position reports:** each node sends its GPS position (or a fixed one) in its own slot,
  more often when it moves or climbs; `pos` lists everyone's position, distance and bearing.
- **Texts:** acknowledged by the nodes that hear them and resent if nobody does; `@` and a
  call sign (e.g. `@KD2ABC meet at 5`) addresses one node; up to 200 characters.
- **Channels:** every node measures idle channels (`scan`) and holds a packet if its slot's
  channel is busy. The manager leaves busy and hand-blocked channels (`set block`) out of
  the hop set for the whole net.
- **Link reports:** every node reports what it hears from each other node (share of
  packets, RSSI, SNR) about once a minute; `links` shows the whole net as a matrix, and a Pi
  bridge shows it as a web page.
- **Power:** adaptive TX power (just enough for the farthest node; time and manager beacons
  always at `set power`, so a board that went out of range can find the net again), an
  optional faster spreading factor for close nets (`set sf`), and `set powersave` for trackers.
- **Firmware updates over Bluetooth:** signed update files sent from the phone page, with
  a board type check and automatic rollback ([docs/firmware-update.md](docs/firmware-update.md)).

### How a net forms (managed mode)

1. A node that's synced and hopping **listens** for a manager beacon (`set listen`, default 20 s).
2. If it hears none, it waits a random 1-20 frames and **starts the net as manager**
   with N = `set n` (default 8). Its beacon goes in frame position 0 of every frame.
3. Other nodes hear the beacon and **join**: they send a JOIN with their ID and call sign in
   a random free slot. The beacon says from which position on all slots are free, so one
   beacon is enough to send it. The manager gives each a short address and one slot, and
   acknowledges in its beacon and in directory packets, which it repeats during the frame
   until it hears the new node in its slot. The slot map rides in the beacon, 4 entries at a time.
4. When only an eighth of the slots are free (at least 2), the manager **doubles N**,
   announced 3 frames ahead.
5. Idle members send a small keepalive every 10 frames, and one right after a scout. A
   node silent for 45 frames (and at least 60 s) loses its slot.
6. The manager names the 3 longest-joined nodes as **deputies** (never a board with
   `set portable on`). If beacons stop,
   deputy 1 takes over after 3 frames (deputy 2 after 6, deputy 3 after 9) with the
   same slot map, so nobody has to rejoin.
7. If two managers hear each other, the one with the **bigger net** keeps the role (the
   lower ID if they are the same size) and the other rejoins. Members don't move to a net
   under half the size of their own. A manager that nobody has joined steps down as soon
   as it hears a bigger net on the same time. So that they do hear each other, a manager skips about 1 beacon
   in 8 to listen and repeats its beacon in its own slot every 2nd frame. A deputy that
   took over only because it lost the manager for a moment hands the net back and stays
   a member. A portable board that is running the net hands it to a home deputy, and a
   home manager always wins over a portable one.
8. **Call signs:** `set mycall` (up to 8 characters, default N-XXXX; `set name` still
   works). The manager refuses a duplicate and sends the directory in free slots. Messages show the sender's call sign,
   and `who` lists the net.

`set netmode static` gives fixed slots instead (slot = `set id`, no manager).

## Build and flash

Install PlatformIO (VS Code extension or `pip install platformio`), then:

```
pio run -e heltec_v3 -t upload    # build and flash (pick your board's env)
pio device monitor                # open the terminal at 115200 baud
```

**Flash every board at once (Windows):** plug all boards in, close any serial
monitors (PuTTY, `log_all`), and double-click `upload_all.bat` (or run `.\upload_all.ps1`).
It finds every board, builds each board type once and flashes all boards in parallel
(`-OneAtATime` flashes them in turn). Boards on a USB-serial chip (CP210x/CH9102/CH340:
Heltec, LilyGO, T-Beam) get `-Env` (default `heltec_v3`); boards on the ESP32-S3's own USB
(XIAO, T-Beam Supreme) get `-XiaoEnv` (default `xiao_s3_wio_voice`), so a T-Beam Supreme
needs a `boards.txt` line. For anything else, or to pin a board
to a build, list it in `boards.txt` next to the script, one `COMx env` per line:

```
COM9   xiao_s3_wio_voice
COM12  tbeam_sx1262       # the T-Beam
COM14  tbeam_supreme      # the T-Beam Supreme
```

`-Ports COM3,COM5` limits the run to those ports. A failed board prints the end of its
upload log (all logs are in `.pio\upload_logs`).

**Flash every board from Linux (a Raspberry Pi with the boards on its hub):**
`./upload_all.sh` does the same as `upload_all.bat`: finds every board under
`/dev/ttyUSB*`/`ttyACM*` by USB chip, builds each board type once and flashes all of them at
once (`-1` one at a time, `-e <env>` / `-x <env>` / `-p <port>` / `boards.txt` as on
Windows). It stops `fhbridge` while flashing and starts it again afterwards, and installs
PlatformIO into `~/.platformio` the first time. The first build on a Pi takes several
minutes (toolchain download and compile); later runs are quick.

**List the boards on a Linux / Pi hub:** `./boards.sh` prints each `/dev/ttyUSB*` with its
stable `/dev/serial/by-path` name, node call, net, firmware and bridge mode, and flags ports
that don't answer. Use the by-path name for `--node` in `/etc/fhbridge.conf`: it stays the
same across reboots as long as the board stays in the same hub socket. Don't use the by-id
name for Heltec boards: their CP2102 chips all report the same USB serial number (0001), so
several Heltecs get one by-id name between them.

Only one program can use a board's port at a time. On a Pi running the bridge, stop it
(`sudo systemctl stop fhbridge`) before opening a board with anything else (a terminal,
`pio device monitor`, a script), and start it again afterwards. `upload_all.sh` does this
by itself; `boards.sh` warns when the bridge is running.

**Open a terminal on every board (Windows):** double-click `putty_all.bat`. It opens a
PuTTY window at 115200 8N1 for each COM port it finds. Edit the `PUTTY` line if putty.exe
isn't in `C:\Program Files\PuTTY`.

**Send commands to every board (Windows):** `.\send_all.bat <command>` from PowerShell or
a Command Prompt in this folder, e.g. `.\send_all.bat set netmode managed` or
`.\send_all.bat status`. It finds the boards like `upload_all` does, types the command into
each one's terminal and prints each reply. `-Ports COM3,COM5` picks the ports yourself.
Close PuTTY first (an open port shows as busy). Settings save on each board as usual;
per-board settings such as `set mycall` still need one board at a time.
On Linux: `./send_all.sh <command>` (`-p /dev/ttyUSB0,/dev/ttyUSB2` for the ports, `-f` for
a file), see [Linux](docs/linux.md).

**Log every board (Windows):** `.\log_all.bat` records every board's terminal, with
timestamps, to `logs\<date_time>\` (one `port-COMx.log` per board plus `all.log` with all boards
in time order) and asks each board for `who` and `status` every 5 minutes
(`-EveryMin 2` to change it, `0` never). Lines starting with `*` or `!` also show on screen.
A board that reboots, loses power or is plugged in later is picked up again (on the same
`port-COMx.log`). `-TimingMin 10` adds `timing csv` every 10 minutes for a timing run
([Slot timing](docs/timing.md)). Close PuTTY first. Ctrl+C stops it; send the folder when
reporting a bench problem.
On Linux: `./log_all.sh` (one file per USB socket; keeps logging through power cuts), see
[Linux](docs/linux.md).

**Commands from a text file:** `.\send_all.bat -File net.txt` sends every line of the file
to every board, in order (one serial session per board). Blank lines and anything after `#`
are skipped. A line that is only a frequency or a range (`927.5`, `903.0-903.6`) is sent as
`set block <line>`, so a plain list of known transmitters works as a blocklist file. With one
board, pasting the same lines into its PuTTY window works too.

If an upload stalls at "Connecting...", hold the PRG/BOOT button until it starts.
On Windows the boards need the CP210x USB driver.

## Code layout

```
docs/              user documentation (wiring, using the net, boards, Part 97, commands, ...)
web/phone.html     phone terminal page (WebUSB / Web Serial / Web Bluetooth), see docs/phone.md;
                   manifest.webmanifest, sw.js and icons make it installable and work offline
web/update-key.html  make a firmware update signing key in the browser
tools/fhupdate.py  make, check and sign firmware update files (.fhu)
variants/, boards/ RAK4631 board definition for PlatformIO
pi/README.md       pointer: the Pi bridge software is in github.com/sf-hab/fhtdma-pi
include/config.h   pins, radio parameters, channel plan
src/main.cpp       setup and main loop
src/settings.*     config saved in flash (NVS), net tag
src/timebase.*     network time: clock discipline from GPS PPS or time beacons
src/timesrc.*      time mode auto: which node is the time source
src/gps.*          NMEA parsing, PPS interrupt, gps and gps trace commands
src/nmeaburst.h    which PPS edge an NMEA burst belongs to
src/radio.*        radio task: TDMA slot scheduler, retune, TX queue, RX timestamps
src/hopseq.*       call-sign hop sequence (SHA-256 key, SipHash, Fisher-Yates)
src/packet.*       packet header encode/decode
src/app.*          text, test mode, beacons, per-node stats
src/terminal.*     serial terminal
src/display.*      OLED status screen
src/audio.*        INMP441 or SPH0645 I2S mic, MAX98357A I2S out (or sigma-delta), PTT, audio tests
src/resample.h     32 kHz <-> 8 kHz filter for the SPH0645 bus
src/voice.*        Codec2 push-to-talk: encode, floor control, jitter buffer, decode
src/net.*          net manager: listen, join, slot map, N growth, call signs, failover
src/pmu.*          T-Beam / T-Beam Supreme power chip (AXP192/AXP2101): powers the radio and GPS
src/pos.*          position reports: when to send, encode/decode, pos command, distances
src/apc.*          adaptive TX power: path loss per node, power for the farthest one
src/msg.*          text acknowledgements, retries, duplicate filter, @CALL addressing, long texts
src/links.*        link reports and the links matrix (PKT_LINKS)
src/bridge.*       bridge mode: $FHB lines to a Pi over USB serial (bridgeframe.h: checksum)
src/ble.cpp, bleterm.h  Bluetooth LE terminal (Nordic UART Service); ble_nrf52.cpp on RAK
src/update.*, fwfile.*  firmware update over Bluetooth: transfer, signature check, rollback
src/rangelog.*     range test feed for the phone page ($RX/$BY/$FR)
src/survey.*       channel survey and drive survey
src/plat_nrf52.cpp, prefs_nrf52.cpp, update_nrf52.cpp  nRF52840 (RAK) platform code
src/ppspair.h      PPS edge / NMEA second pairing over a run of edges
test/host/         host test for the hop sequence:
                   g++ -std=c++17 -I. -I../../src test_hopseq.cpp ../../src/hopseq.cpp -lcrypto
test/host/test_msg.cpp  text ACK/retry logic (build line at the top of the file)
test/host/test_apc.cpp  adaptive power logic
test/host/test_resample.cpp  SPH0645 rate converter and I2S bit alignment check
test/host/test_links.cpp  link reports: share heard, parts, matrix
test/host/test_bridgeframe.cpp  $FHB frame checksum and parsing (same vector as fhtdma-pi tests/test_bridge.py)
test/host/test_timesrc.cpp  time mode auto: source choice, takeover, GPS handover
test/host/test_idtable.cpp  per-node tables (src/idtable.h), full and small (E77)
test/host/test_timebase.cpp clock discipline (PPS, holdover, glitches)
test/host/test_gps.cpp  real gps.cpp against bench NMEA/PPS timing (which second each edge gets)
test/host/test_update.sh  firmware update file: signature, header, board check (real mbedtls)
test/host/test_ppspair.cpp  which second a PPS edge marks (late NMEA, leap-second jump, missed pulse, NMEA bursts)
test/host/check_boards.sh   compile check of every board against header stubs (no PlatformIO needed)
test/host/sim/     12-node simulation of the net manager (join, growth, duplicate
                   names, failover, two nets merging, long-text slot grants, portables
                   leaving and coming back); see sim_main.cpp for the build
```

## Status

Experimental, before 1.0. The version is at the top of this file (`FW_VERSION` in
`include/config.h`); `main` is always the newest, and there are no separate firmware
releases: each [setup utility release](https://github.com/sf-hab/fhtdma-install/releases)
carries the firmware for every board, built from a named commit of this repository. Which
boards have run on hardware and which are compile-checked only is listed under the board
table above. The aim for 1.0: the net proven to stay together in field use, and easy for
someone new to set up.

## Known limitations

- Every board in a net should run the same firmware version.
- Nets of more than about 16 boards have only been simulated, and the simulator shows the
  current firmware losing hold of one net above that. A fix is drafted (pull request 9).
- No encryption and no authentication: anyone with the firmware and your net call can join
  or listen. (Encryption isn't allowed on the amateur bands anyway.)
- GPS modules are read at 9600 baud only.
- Voice needs a microphone, amplifier and PTT wired to the board, and is experimental.
- Bluetooth (`set ble on`) takes one phone at a time and has no PIN.
- The RAK (nRF52840) boards are flashed with PlatformIO, not the setup utility.

## Contributing and security

See [CONTRIBUTING.md](CONTRIBUTING.md) and [SECURITY.md](SECURITY.md) (report security problems
privately, not as an issue).

## Contact

- SF-HAB: https://SF-HAB.org

## License

GNU General Public License, version 3 or (at your option) any later version: see
[LICENSE](LICENSE). Libraries used and their licenses: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
