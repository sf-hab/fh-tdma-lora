# Wiring

[Back to the README](../README.md)

Everything you wire yourself, board by board: GPS (with PPS), voice (mic, amp and PTT on
the Heltec V3 and the XIAO voice build), the E22 module on a DevKitC, and the Pi bridge. The radio and OLED are
built into most boards; their pins are listed for reference only.

**Rules for every board**

- Pin numbers are **GPIO numbers**, not header positions. Board silkscreens and pin
  cards don't always print GPIO numbers (see the Heltec V3 section).
- ESP32 pins are **3.3 V only**. Never put 5 V on a GPIO. Power 3.3 V parts from 3V3.
- Connect GND between the board and every module.
- Pins are defaults. The GPS pins can be changed at run time (`set gps <rx> [tx] [pps]`,
  then `reboot`); pins the radio, OLED, USB, LED or audio use are refused. Other pins are
  set in `include/config.h` and need a rebuild.
- Never transmit without an antenna for the band (915/33 cm or 70 cm).

## At a glance: what to wire on each board

| Board (env) | GPS TX → ESP32 | ESP32 → GPS RX | GPS PPS | Other things to wire |
|---|---|---|---|---|
| Heltec V3 / V3.2 (`heltec_v3`) | GPIO1 | not wired | GPIO7 | mic, amp, PTT ([Voice wiring](#voice-wiring-microphone-amplifier-and-push-to-talk)) |
| Heltec V2 (`heltec_v2`) | GPIO23 | GPIO17 | GPIO39 | none |
| LilyGO T3 LoRa32 V2.1_1.6 (`lora32_v21`) | GPIO34 | GPIO4 | GPIO39 | none |
| LilyGO T-Beam, all variants (`tbeam`, `tbeam_sx1262`, `tbeam_433`, `tbeam_sx1262_433`) | built in (34) | built in (12) | built in (37) | none: GPS, radio and OLED are on the board |
| LilyGO T-Beam Supreme (`tbeam_supreme`) | built in (9) | built in (8) | built in (6) | none: GPS, radio and OLED are on the board |
| Seeed XIAO ESP32-S3 + Wio-SX1262 (`xiao_s3_wio`) | GPIO44 (D7) | GPIO43 (D6) | GPIO1 (D0) | none: the radio is on the kit |
| Seeed XIAO ESP32-S3 + Wio-SX1262, voice (`xiao_s3_wio_voice`) | GPIO44 (D7) | GPIO43 (D6) | GPIO1 (D0) | mic, amp, PTT on D1-D5 ([Voice wiring](#voice-wiring-microphone-amplifier-and-push-to-talk)) |
| Ebyte E22-400M22S + ESP32 DevKitC (`e22_400m_esp32`) | GPIO16 | GPIO17 | GPIO4 | the whole E22 module (below) |
| RAK WisBlock RAK4631 or 1 W kit (`rak4631`, `rak3401_1w`) | slot A (P0.15) | slot A (P0.16) | slot A (P0.17) | none: plug the GPS module into sensor slot A |
| Ebyte E77-400M22S on E77-400MBL-01 (`e77_400m`) | PB7 | PB6 | PB12 | none: the radio is in the module |

"ESP32 → GPS RX" is only needed for GPS power save (`set powersave on`); time and
position work without it. PPS is needed for `set time gps`.

## The GPS module (u-blox NEO-6M or similar)

| GPS pin | Wire to |
|---|---|
| VCC | 3V3 of the board, or Ve on a Heltec (see [Power and ground pins](#power-and-ground-pins); GY-GPS6MV2 style breakouts also take 5 V on VCC; their TX is still 3.3 V) |
| GND | GND |
| TX | the board's "GPS TX → ESP32" pin |
| RX | the board's "ESP32 → GPS RX" pin, or leave open |
| PPS | the board's PPS pin. Many breakouts have no PPS pad: it is the pin that drives the blinking fix LED; solder a wire to the LED's resistor on the module side |

`gps` on the terminal shows whether NMEA is arriving, the fix, satellites and PPS
pulses. No NMEA at all usually means TX and RX are swapped. The PPS only pulses once
the GPS has a fix (the LED blinks once a second then).

## Power and ground pins

Power a GPS, microphone or OLED from the board's **3.3 V** pin and connect its GND to the
board's GND. 5 V pins carry the USB supply: use them only for parts that take 5 V (such as
the MAX98357A amplifier), and never connect them to a GPIO. Positions are from the makers'
own pin maps; where a position couldn't be confirmed, go by the label printed on the board.

| Board | 3.3 V out | GND | 5 V (from USB) |
|---|---|---|---|
| Heltec V3 / V3.2 | **3V3**: header J3 pins 2 and 3 (500 mA). **Ve**: header J2 pins 3 and 4, a switched 3.3 V (350 mA) that the firmware turns on at boot because it also powers the OLED | J2 pin 1, J3 pin 1 | J2 pin 2 (only when on USB) |
| Heltec V2 | **3V3**: pins 2 and 3 of the header that starts GND, 3V3, 3V3. **Vext**: pins 3 and 4 of the other header, switched 3.3 V, turned on at boot | pin 1 of both headers | pin 2 of the header with Vext |
| LilyGO T3 LoRa32 V2.1_1.6 | the pin labelled **3V3** | pins labelled **GND** | the pin labelled **5V** |
| LilyGO T-Beam, T-Beam Supreme | nothing to wire. For an extra part, use the header pins labelled **3V3** and **GND** | | |
| Seeed XIAO ESP32-S3 + Wio-SX1262 | **3V3** pad (up to 700 mA), the third pad down on the side with D7-D10, USB at the top | **GND**, the second pad on that side | **5V**, the top pad on that side (no voltage when running on battery) |
| ESP32-DevKitC V4 (for the E22) | **3V3**: J2 pin 1, next to EN | J2 pin 14, J3 pins 1 and 7 | J2 pin 19 |
| RAK WisBlock | nothing to wire: the base board powers the slot modules | | |
| Ebyte E77-400MBL-01 | **VCC**: the bottom header's 2nd pin (3.3 V while the 3V3-VCC jumper is fitted) | bottom header 1st pin, top header 4th pin | none on the headers |

Pin 1 of a header is the end pin marked with a square pad or a "1"; on the Heltec boards GND
is at the same end of both headers. Heltec's [V3.2 pin map](https://resource.heltec.cn/download/WiFi_LoRa_32_V3/Wi-Fi_LoRa32_V3.2_Pinmap.png)
shows every position. A battery connects to the battery socket (JST), not to a header pin.

## Voice wiring: microphone, amplifier and push-to-talk

Two builds have voice: the **Heltec V3 / V3.2** (`heltec_v3`, always) and the **XIAO
ESP32-S3 + Wio-SX1262 voice build** (`xiao_s3_wio_voice`). Each needs three parts: an I2S
microphone (INMP441 or SPH0645), a MAX98357A I2S amplifier with a 4-8 ohm speaker, and a
push button for push-to-talk. Run on hardware so far: XIAO voice boards with an SPH0645 and
a MAX98357A, talking to each other over the air, and Heltec V3 boards with an INMP441.

The mic and the amp share one I2S bus: the same bit clock and word select wires go to both,
and each has its own data wire.

| Part and pin | Heltec V3 / V3.2 | XIAO voice build |
|---|---|---|
| Mic power (INMP441 VDD, SPH0645 3V) | 3V3 | 3V3 |
| Mic GND | GND | GND |
| Mic bit clock (INMP441 SCK, SPH0645 BCLK) | GPIO4 | GPIO4 (D3) |
| Mic word select (INMP441 WS, SPH0645 LRCL) | GPIO5 | GPIO5 (D4) |
| Mic data (INMP441 SD, SPH0645 DOUT) | GPIO2 | GPIO2 (D1) |
| Mic channel (INMP441 L/R, SPH0645 SEL) | GND (left channel) | GND (left channel) |
| Amp VIN | 5V (louder) or 3V3 | 5V (louder) or 3V3 |
| Amp GND | GND | GND |
| Amp BCLK | GPIO4, shared with the mic | GPIO4 (D3), shared with the mic |
| Amp LRC | GPIO5, shared with the mic | GPIO5 (D4), shared with the mic |
| Amp DIN | GPIO6 | GPIO6 (D5) |
| Amp SD and GAIN | leave unconnected (on, 9 dB gain) | leave unconnected (on, 9 dB gain) |
| Speaker | amp + and - only, neither to GND | amp + and - only, neither to GND |
| PTT button | GPIO20 and GND | GPIO3 (D2) and GND |

Where the 3V3, 5V and GND pins are on each board: [Power and ground pins](#power-and-ground-pins).
On the XIAO the voice parts take the last five free pads, so the voice build has no OLED and
no slot timing pulse; the GPS stays on D7, D6 and D0. GPIO3 (D2) is a strapping pin that only
counts at power-up with a special eFuse set, so a PTT button there is safe; just don't hold
PTT while plugging in. PTT has an internal pull-up and a 20 ms debounce. Never wire PTT to 5 V.

With an SPH0645, type `audio mictype sph0645` once (saved); the INMP441 is the default.

**Tips from building the voice boards**

- **Push button:** on a 4-leg tactile switch, the two legs on each side are always joined.
  Wire the GPIO and GND to diagonally opposite legs, or PTT reads as held all the time
  (`audio` shows the PTT state).
- **Shared clocks:** a bad joint on the bit clock (or word select) silences the mic and the
  amp together. If both are dead, check those two wires first.
- **Amp ground and SD:** the amp needs its own good GND. Its SD pin must not go to GND
  (that switches it off).
- **Breadboards:** a loose XIAO or radio board on a breadboard gives "Radio init failed"
  or no USB. Press the Wio-SX1262 board firmly onto the XIAO.
- **Volume:** start quiet. `audio gain -30` before `audio tone on`, then raise it.
- Keep the mic leads under about 10 cm.

**Bench checks**

1. `audio meter on`, then talk: the level should rise from about -70 dBFS to -30 or
   higher. If it stays near -120 or never moves, try `audio mic right`. With an SPH0645,
   check `audio mictype sph0645` first and the `mic data` line in `audio`.
2. `audio tone on`: a 1 kHz tone on the output. `audio tone off` to stop.
3. `audio loop ptt`: hold PTT and talk to hear yourself (keep the speaker away from
   the mic). `[PTT down]` / `[PTT up]` print on the terminal and PTT shows on the OLED (Heltec).

### How the firmware drives the mic and amp

The SPH0645 goes to sleep with a slow bit clock, so with it the I2S bus runs at 32 kHz (2.048 MHz bit clock) instead of 8 kHz,
and the firmware filters the audio down to 8 kHz for Codec2 and back up to 32 kHz for
the amp, which shares the clocks. The INMP441 runs at 8 kHz.

The SPH0645 is known to change its data line right at the clock edge where the ESP32
reads it, which can shift every sample by one bit. At start the firmware tries the
ESP32-S3's three SD input delay settings and keeps one that reads clean 18-bit samples;
`audio` shows the result on the `mic data` line (`ok (18 bits)`, or `one bit late
(corrected)`, which is also fine). If it says `one bit early (sign bit lost)` the audio
will be harsh: try `audio sdelay 0`, `1` and `2` by hand, and `audio sdelay auto` to go
back. Its DC offset is removed in software; `audio` shows it as `DC offset`.

I2S runs as master at 8 kHz (32 kHz with the SPH0645) with 32-bit slots, both directions
on one port. The mic sample is shifted right 14 bits to 16-bit PCM with the DC removed. Each output sample
goes in both slots, so the amp plays it whatever its SD pin selects. Amp gain: GAIN
unconnected = 9 dB, to GND = 12 dB, 100k to GND = 15 dB, to VIN = 6 dB, 100k to VIN = 3 dB.
`audio gain <dB>` sets the output level for the tone and loopback, -40 to +30 dB,
default -12, saved in flash.

Without an amp board, set `AUDIO_OUT_I2S 0` in `include/config.h`: GPIO6 then puts out
8-bit sigma-delta at 312 kHz for a 1k/10nF RC low-pass into a small powered speaker.

## Heltec WiFi LoRa 32 V3 / V3.2

Radio (SX1262) and OLED are built in. Heltec's pin map shows where each GPIO is on the
headers: https://resource.heltec.cn/download/WiFi_LoRa_32_V3/Wi-Fi_LoRa32_V3.2_Pinmap.png

| GPIO | Used for | Wire to | On a printed Heltec **V2** pin card it is labelled |
|---|---|---|---|
| 1 | GPS in (ESP32 RX) | GPS TX | "33" (the first 33, between 26 and 32) |
| 7 | GPS PPS | GPS PPS | "21" |
| 4 | I2S bit clock | INMP441 SCK and MAX98357A BCLK | "14" |
| 5 | I2S word select | INMP441 WS and MAX98357A LRC | "12" |
| 2 | mic data | INMP441 SD | "26" |
| 6 | audio out | MAX98357A DIN | "13" |
| 20 | PTT | push button to GND | "17" |
| 19 | slot timing pulse (optional) | scope probe | "16" |
| 47, 48 | free | e.g. `set gps 1 48 7` to wire GPS RX for power save | "5", "15" |

The V2 card column is for people holding the V2 card next to a V3 board (the header
positions match; the printed numbers are V2 GPIOs). Check against the V3.2 pin map above.

Don't wire anything to GPIO43/44 (USB serial, the header pins labelled U0TXD/U0RXD),
GPIO26 or 33-38 (flash), GPIO0, 3, 45 or 46 (boot strapping), or RST.
Built in: LoRa SCK 9, MISO 11, MOSI 10, CS 8, RST 12, BUSY 13, DIO1 14; OLED SDA 17,
SCL 18, RST 21, Vext 36 (low powers the OLED); LED 35.

Voice (mic, amp, push-to-talk): see [Voice wiring](#voice-wiring-microphone-amplifier-and-push-to-talk).

## Heltec WiFi LoRa 32 V2

Radio (SX1276) and OLED are built in.

| GPIO | Used for | Wire to |
|---|---|---|
| 23 | GPS in (ESP32 RX) | GPS TX |
| 17 | GPS out (ESP32 TX) | GPS RX (optional) |
| 39 | GPS PPS (input only pin) | GPS PPS |
| 13 | slot timing pulse (optional) | scope probe |

Built in: LoRa SCK 5, MISO 19, MOSI 27, CS 18, RST 14, DIO0 26, DIO1 35; OLED SDA 4,
SCL 15, RST 16, Vext 21; LED 25. No audio on this board.

## LilyGO T3 LoRa32 V2.1_1.6

Radio (SX1276) and OLED are built in.

| GPIO | Used for | Wire to |
|---|---|---|
| 34 | GPS in (ESP32 RX, input only pin) | GPS TX |
| 4 | GPS out (ESP32 TX) | GPS RX (optional) |
| 39 | GPS PPS (input only pin) | GPS PPS |
| 12 | slot timing pulse (optional) | scope probe |

Built in: LoRa SCK 5, MISO 19, MOSI 27, CS 18, RST 23, DIO0 26, DIO1 33; OLED SDA 21,
SCL 22; LED 25. No audio on this board.

## LilyGO T-Beam (v1.0 / v1.1 / v1.2, 915 and 433 MHz)

Nothing to wire: GPS, radio, OLED and the power chip are on the board. Fit the LoRa
antenna (915 or 433 MHz to match the board) and the GPS antenna before powering it.

| Function | GPIO |
|---|---|
| GPS TX → ESP32 / ESP32 → GPS RX / PPS | 34 / 12 / 37 |
| LoRa SCK / MISO / MOSI / CS / RST | 5 / 19 / 27 / 18 / 23 |
| LoRa DIO0 / DIO1 (SX1276 or SX1278: `tbeam`, `tbeam_433`) | 26 / 33 |
| LoRa DIO1 / BUSY (SX1262, TCXO 1.8 V: `tbeam_sx1262`, `tbeam_sx1262_433`) | 33 / 32 |
| OLED + power chip (AXP192 or AXP2101) I2C SDA / SCL | 21 / 22 |
| LED | 4 |
| Slot timing pulse (optional, header pin) | 25 |

At boot it prints `boot: pmu AXP192` (or AXP2101): the power chip switches the radio and
GPS on. "PMU not found" means they may be unpowered. The radio module's shield or label
says SX1276/SX1278 or SX1262, which picks the env.

## LilyGO T-Beam Supreme (915 MHz)

Nothing to wire: GPS, radio, OLED and the power chip are on the board. Fit the 915 MHz
LoRa antenna and the GPS antenna before powering it. Pins are from LilyGO's own examples.

| Function | GPIO |
|---|---|
| GPS TX → ESP32 / ESP32 → GPS RX / PPS / GPS wake (held high) | 9 / 8 / 6 / 7 |
| LoRa SCK / MISO / MOSI / CS / RST | 12 / 13 / 11 / 10 / 5 |
| LoRa DIO1 / BUSY (SX1262, TCXO 1.8 V, DIO2 drives the RF switch) | 1 / 4 |
| OLED (SH1106) I2C SDA / SCL | 17 / 18 |
| Power chip (AXP2101) and RTC I2C SDA / SCL | 42 / 41 |
| LED, slot timing pulse | none |

The terminal is the ESP32-S3's own USB port. At boot it prints `boot: pmu AXP2101`: the
power chip switches the radio (ALDO3) and GPS (ALDO4) on. "PMU not found" means they
may be unpowered.

## Seeed XIAO ESP32-S3 + Wio-SX1262

The radio board plugs onto the XIAO; only the GPS is wired. Pad names in brackets.

| GPIO | Used for | Wire to |
|---|---|---|
| 44 (D7) | GPS in (ESP32 RX) | GPS TX |
| 43 (D6) | GPS out (ESP32 TX) | GPS RX (optional) |
| 1 (D0) | GPS PPS | GPS PPS |
| 2 (D1) | slot timing pulse (optional) | scope probe |
| 5 (D4) / 6 (D5) | OLED SDA / SCL | the expansion board's SSD1306, if fitted |

**Voice build (`xiao_s3_wio_voice`):** mic, amp and PTT on D1-D5, see [Voice wiring](#voice-wiring-microphone-amplifier-and-push-to-talk). That build has no OLED and no slot timing pulse.

The terminal is the XIAO's own USB-C port (GPIO19/20). Built in (kit): LoRa SCK 7 (D8),
MISO 8 (D9), MOSI 9 (D10), NSS 41, RST 42, BUSY 40, DIO1 39, RX enable 38, DIO2 drives
the TX switch, TCXO 1.8 V; LED 21 (on when low). The Wio-SX1262 covers 862-930 MHz only.

## RAK WisBlock: RAK4631 and the RAK 1 W kit (915 MHz)

Nothing to wire: plug the GPS module (RAK12501 L76K or RAK1910) into sensor slot A of the
RAK19007/19003 base, next to the core, and the 1 W kit's RAK13302 into the IO slot. Fit the
915 MHz antenna before powering it. Pin numbers are the nRF52840's: P0.n = n, P1.n = 32 + n.

| Function | RAK4631 | RAK 1 W kit (RAK3401 + RAK13302) |
|---|---|---|
| GPS TX → nRF / nRF → GPS RX / PPS (slot A) | 15 / 16 / 17 | 15 / 16 / 17 |
| Slot 3V3_S supply on (WB_IO2, held high) | 34 | 34 |
| LoRa SCK / MISO / MOSI / CS / RST | 43 / 45 / 44 / 42 / 38 | 3 / 29 / 30 / 26 / 4 |
| LoRa DIO1 / BUSY (SX1262, TCXO 1.8 V, DIO2 drives the RF switch) | 47 / 46 | 10 / 9 |
| LoRa power on (held high) | 37 | 21 (WB_IO3, also the amplifier) |
| LED | 35 (green) | 35 (green) |

The terminal is the nRF52840's own USB port. See [Other boards](boards.md#rak-wisblock-rak4631-rak-1-w-kit)
for flashing and the 1 W kit's power settings.

## Ebyte E22-400M22S on an ESP32 DevKitC (70 cm only)

The module is wired by hand. Keep the SPI wires short (under about 10 cm).

| E22-400M22S pin | ESP32 DevKitC GPIO |
|---|---|
| VCC | 3.3 V (the module draws about 110 mA at 22 dBm: use the DevKitC's 3V3, not a weak regulator) |
| GND (all of them) | GND |
| SCK | 18 |
| MISO | 19 |
| MOSI | 23 |
| NSS | 5 |
| NRST | 27 |
| BUSY | 26 |
| DIO1 | 33 |
| RXEN | 14 |
| TXEN | 13 |
| DIO2 | not connected |
| ANT | 70 cm antenna (SMA pigtail or u.FL); never transmit without it |

| Also on the DevKitC | GPIO |
|---|---|
| GPS TX → ESP32 / ESP32 → GPS RX / PPS | 16 / 17 / 4 |
| Optional SSD1306 OLED SDA / SCL (3V3, GND) | 21 / 22 |
| Slot timing pulse (optional) | 25 |
| LED (on the DevKitC) | 2 |

The firmware tries the module's TCXO at 1.8 V and falls back to a crystal. The ESP32
drives RXEN/TXEN itself, so DIO2 stays open.

## Ebyte E77-400M22S on the E77-400MBL-01 board (70 cm only)

The radio is inside the E77 module, so only the GPS is wired, to the board's pin headers.
The STM32 pins are named PA0, PB7 and so on; `set gps` takes these names.

| GPS pin | E77 board pin |
|---|---|
| VCC | 3.3 V |
| GND | GND |
| TX | PB7 (USART1 RX; PA10 is the only other pin that can take it) |
| RX | PB6 (optional, GPS power save only) |
| PPS | PB12 (any free header pin works: `set gps PB7 PB6 <pin>`) |

Used on the board, not free: PA2/PA3 (USB serial, the terminal), PA6/PA7 (the module's RF
switch), PA13/PA14 (SWD), PB0 (TCXO supply), PB3/PB4 (LEDs), PC14/PC15 (32 kHz crystal).
`pinscan` watches the free header pins for the GPS TX line.

Fit the 70 cm antenna before power-up and never transmit without it. Some of these boards
ship without the 0 ohm resistor that connects the SMA socket: check next to the socket.

## The Pi bridge

A node at a Pi needs only its USB cable to the Pi (power and serial in one). Use a
short, good cable; for a remote site, a powered hub if the Pi also feeds other loads.
On a hub, keep each board in the same socket: the bridge finds it by its
`/dev/serial/by-path` name, which belongs to the socket (`./boards.sh` lists them).
Set it up as in [fhtdma-pi](https://github.com/sf-hab/fhtdma-pi).

## Slot timing pulse

Every board puts out a short pulse at the start of each slot on its "slot timing pulse"
pin. Two boards' pulses on a two-channel scope show how well their clocks agree (the
time beacon sync is normally within a few hundred microseconds). It's optional; leave it
unconnected otherwise.
