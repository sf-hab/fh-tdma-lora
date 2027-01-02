# Other boards

[Back to the README](../README.md)

LilyGO T-Beam, LilyGO T-Beam Supreme, Seeed XIAO ESP32-S3 + Wio-SX1262, Ebyte E22-400M22S, RAK WisBlock,
Ebyte E77: building and setting them up. Pins for every board are in [Wiring](wiring.md).

## LilyGO T-Beam

Build `tbeam` for the SX1276 radio or `tbeam_sx1262` for the SX1262 (the radio module's
shield or LilyGO's label says which). Flash all T-Beams at once with
`.\upload_all.ps1 -Env tbeam`.

Pins: [Wiring, T-Beam](wiring.md#lilygo-t-beam-v10--v11--v12-915-and-433-mhz) (nothing to wire).

At boot it prints `boot: pmu AXP192` (or AXP2101). "PMU not found" means the radio and
GPS may be unpowered. No audio pins are assigned on the T-Beam yet, so voice is off.

**433 MHz T-Beams** (70cm, Part 97): build `tbeam_433` (SX1276/SX1278 radio) or
`tbeam_sx1262_433` (SX1262). Same pins; the build starts on `band 70cm` and refuses 915 and
33cm, since the board's RF filter only passes 433 MHz. On each node:

```
set mycall <CALL>    your own call sign: no transmitting on 70cm without it
set call <NETCALL>   net call sign, the same on every node of the net
set time auto        (default: uses the built-in GPS when it has a fix)
set power 10         or what you need; 70cm is not limited to 15.247 power
```

70cm uses 10 channels (433.1-434.9 MHz, 200 kHz apart; `set base70` moves them), CW/RTTY ID on 433.7 MHz, and no
adaptive hop set (too few channels). All nodes of a 70cm net, including an E22 board, must
be on 70cm. A 915 MHz T-Beam can't join it.

Tested: four 433 MHz T-Beams (`tbeam_433`, SX1276/SX1278, AXP192 and AXP2101 versions) run a
70cm net, with GPS time from the one that has a fix. A Pi bridge with one 70cm node and one
915 node passes texts between that net and a 915 MHz net; give the two nets different net
calls (for example `W6MRR` and `W6MRR70`), since the bridge tells nets apart by their net call.

Opening a T-Beam's USB port can restart the board, depending on how the terminal program
sets the DTR and RTS lines. Settings are kept; it only costs the time to rejoin.

## LilyGO T-Beam Supreme

The ESP32-S3 T-Beam, with an SX1262, an AXP2101 power chip, an SH1106 OLED and a built-in
GPS (L76K or u-blox MAX-M10S, both read at 9600 baud with PPS wired). Build
`tbeam_supreme` (915 MHz; the 433 MHz and LR1121 versions are not supported yet).
Pins: [Wiring, T-Beam Supreme](wiring.md#lilygo-t-beam-supreme-915-mhz) (nothing to wire).

The terminal is the S3's own USB port, like the XIAO. Flash it with
`pio run -e tbeam_supreme -t upload`. `upload_all` takes any native-USB board for a XIAO,
so give the Supreme a line in `boards.txt` (`COM14 tbeam_supreme`). If the upload doesn't
start, hold BOOT, press and release RST, let go of BOOT, and upload again. After an upload
started that way, the board stays in the bootloader: press RST once to start the firmware.

At boot it prints `boot: pmu AXP2101`. Then set it up like any node (`set call`, `set name`,
and `set time auto` is already the default). `gps` should show data within a few seconds and
PPS once it has a fix. The board has no user LED, no slot timing pulse and no voice.

Tested on one 915 MHz Supreme: the power chip, radio, OLED, GPS fix and PPS work, and it
joins a net of Heltecs. It has also been the board in the car on drive tests.

## Seeed XIAO ESP32-S3 + Wio-SX1262

Build `xiao_s3_wio`. The terminal is the XIAO's own USB port. The radio pins are fixed by the kit; only
the GPS is wired: see [Wiring, XIAO](wiring.md#seeed-xiao-esp32-s3--wio-sx1262).
For voice, build `xiao_s3_wio_voice` instead (`upload_all.bat` picks it for a XIAO by default): it adds
the mic, amp and PTT on D1-D5 and drops the OLED and slot timing pulse.

## Ebyte E22-400M22S on an ESP32 DevKitC

Build `e22_400m_esp32`. The E22-400M22S is a 410-493 MHz module, so this build is 70cm
Part 97 only: it starts on `band 70cm`, refuses the other bands, and won't transmit until
`set mycall` holds your call sign.

Wire the module, GPS and optional OLED as in
[Wiring, E22](wiring.md#ebyte-e22-400m22s-on-an-esp32-devkitc-70-cm-only).
Use a 70 cm antenna; never transmit without one.

## RAK WisBlock (RAK4631, RAK 1 W kit)

These have an nRF52840 processor instead of an ESP32, with the same SX1262 radio, so they join
a net of Heltecs, T-Beams and XIAOs like any other node. Two builds:

| Build | Hardware |
|-------|----------|
| `rak4631` | RAK4631 / RAK4630 core on a RAK19007 or RAK19003 base, 915 MHz |
| `rak3401_1w` | RAK 1 W kit (RAK10724): RAK3401 core, RAK13302 module (SX1262 + SKY66122 amplifier) in the IO slot, 915 MHz only |

**GPS:** a RAK12501 (L76K) or RAK1910 in sensor slot A works with no setup: GPS TX on UART1
RX (P0.15), PPS on WB_IO1 (P0.17), read at 9600 baud. The firmware switches on the slots' 3V3_S
supply (WB_IO2) at boot. A GPS in another slot needs `set gps <rx> <tx> <pps>` with its nRF52840
pin numbers (P0.n = n, P1.n = 32 + n); `pinscan` finds the GPS TX line.

**Flashing:** plug in USB and run `pio run -e rak4631 -t upload` (or `rak3401_1w`). The board
restarts into its bootloader and takes the new firmware over USB; the COM port number can change
while it does. `upload_all` picks `rak4631` for any RAK on USB; list a 1 W kit in `boards.txt`
(`COM67 rak3401_1w`). Flashing replaces Meshtastic or any other firmware, but not RAK's
bootloader, so the old firmware can go back on later. If an upload doesn't start, double-press
the reset button: the board shows up as a USB drive, and the upload can be run again.

**1 W kit power:** `set power` is the power at the antenna socket, -1 to 30 dBm. The amplifier
adds about 8 dB to the radio's setting (RAK's table: 9 dBm out at radio setting 1, 30 dBm at 22).
RAK publishes nothing below 9 dBm, so check low settings with a meter before bench tests. 30 dBm
is the Part 15.247 limit with an antenna of up to 6 dBi. Never transmit without an antenna.

**Not on these builds yet:** voice, an OLED (RAK1921), firmware update over Bluetooth (update over
USB instead), light sleep (`set lightsleep`; the nRF52840 sleeps between interrupts by itself).
The Bluetooth terminal works (`set ble on` and reboot), and the phone page connects as it does to
an ESP32 board. The terminal is the nRF52840's own USB port: no safe mode button.

Tested: a RAK4630 on a RAK19007-type base with an L76K GPS in slot A (replacing Meshtastic) gets
a GPS fix with PPS, joins a net of Heltecs, T-Beams and XIAOs, and keeps its settings over a
reboot. The 1 W kit (`rak3401_1w`) has not been run on hardware yet.

## Ebyte E77-400M22S (E77-400MBL-01 board, 70 cm only)

Build `e77_400m`. The E77 is not an ESP32: it is an STM32WLE5 processor with the radio
inside the same chip (the same radio as an SX1262), 410-510 MHz, up to 22 dBm. It joins a
70 cm net of T-Beams and E22 boards like any other node. Like the E22 build it starts on
`band 70cm`, refuses the other bands, and won't transmit until `set mycall` holds your call sign.

The chip has 256 KB of flash and 64 KB of RAM, so this build leaves out voice, an OLED,
Bluetooth (the chip has none, so no phone page except over USB) and firmware update over
Bluetooth. The per-node tables behind `stats`, `pos`, `links` and adaptive power keep the 32
most recently heard nodes; the net directory holds 120. Slots, hopping, time sync, texts and
the manager role are the same as on every board.

**Older and newer modules.** Ebyte changed the E77 around the start of 2024: newer modules
(serial number 3202995 and up) have a TCXO, older ones a plain crystal. The firmware tries the
TCXO first and then the crystal, and prints which one it found at boot
(`boot: 32 MHz clock TCXO`). `none` means neither started: the board then runs on its internal
clock, which is too loose to keep slot time.

**Terminal:** the board's USB port, 115200 baud, as on the other boards. No safe-mode button.

**GPS:** wire it as in [Wiring, E77](wiring.md#ebyte-e77-400m22s-on-the-e77-400mbl-01-board-70-cm-only).
`set gps` takes the STM32 pin names (`set gps PB7 PB6 PB12` is the default).

### Flashing

The E77-400MBL-01 has no BOOT button (its buttons are 复位 = reset, 按键1 and 按键2), and the
module doesn't bring out the chip's BOOT0 pin, so the very first flash goes in over SWD: the
RST, SWC, SWD and GND pins at the left end of the top header. A Raspberry Pi 4 can do that with
OpenOCD (no ST-Link needed), or an ST-LINK such as the one on an STM32F4-Discovery. After that, new
versions go in over the USB cable with the `bootloader` command (below). Flashing replaces
Ebyte's factory program for good.

**First flash, with the ST-LINK on an STM32F4-Discovery (or any ST-LINK/V2 or V3).** The
ST-LINK/V2 built into the Discovery board programs STM32WL chips with STM32CubeProgrammer
(free from st.com), once its own firmware is brought up to date by the programmer.

1. Take **both** jumpers off CN3 (ST-LINK/DISCOVERY, upper right). That cuts the Discovery's own
   chip off, so the ST-LINK drives the SWD header instead. Keep them: putting them back makes it
   a normal Discovery again.
2. Wire the 6-pin SWD header CN2 (upper left; pin 1 is marked with a dot or square pad):

   | Discovery CN2 | E77-400MBL-01 |
   |---|---|
   | pin 1 VDD_TARGET | VCC (bottom header, 2nd pin; only senses the voltage) |
   | pin 2 SWCLK | SWC (top header, 2nd pin) |
   | pin 3 GND | GND (top header, 4th pin) |
   | pin 4 SWDIO | SWD (top header, 3rd pin) |
   | pin 5 NRST | RST (top header, 1st pin) |
   | pin 6 SWO | not used |

3. Power: the Discovery's mini-USB to the PC, and the E77 on its own USB cable (it is not powered
   from the Discovery). Antenna on.
4. In STM32CubeProgrammer pick **ST-LINK**, Mode **Under reset**, Reset mode **Hardware reset**.
   If it offers a firmware upgrade for the ST-LINK, take it (*Firmware upgrade* button), then
   replug the Discovery.

From the command line (`STM32_Programmer_CLI` is in the programmer's `bin` folder):

    # 1. check the wiring, and read the read-protection level (RDP)
    STM32_Programmer_CLI -c port=SWD mode=UR reset=HWrst -ob displ
    # 2. only if RDP is not 0xAA: clear Ebyte's read protection. This ERASES THE WHOLE CHIP,
    #    including Ebyte's factory program, which cannot be put back. Then replug the E77's USB.
    STM32_Programmer_CLI -c port=SWD mode=UR reset=HWrst -ob RDP=0xAA
    # 3. flash
    STM32_Programmer_CLI -c port=SWD mode=UR reset=HWrst -w fh-tdma-e77_400m.bin 0x08000000 -v -rst

**First flash, from a Raspberry Pi 4.** Wire four jumper wires, the E77 board powered from its
own USB cable, its antenna on:

| E77 top header (left end, next to the 3V3/VCC jumper) | Pi 4 header |
|---|---|
| RST (1st pin) | pin 18 (GPIO24) |
| SWC (2nd pin) | pin 23 (GPIO11) |
| SWD (3rd pin) | pin 22 (GPIO25) |
| GND (4th pin) | pin 20 (GND) |

Then on the Pi (nothing here stops other programs or needs a reboot):

    sudo apt install -y openocd
    git clone https://github.com/sf-hab/fh-tdma-lora ~/fh-e77
    cd ~/fh-e77 && pio run -e e77_400m
    # 1. check the wiring: should report an STM32WLE/WL5x
    sudo openocd -f tools/e77-swd-pi4.cfg -c "init; exit"
    # 2. clear Ebyte's read protection, if any (erases the whole chip), then unplug and
    #    replug the E77's USB cable
    sudo openocd -f tools/e77-swd-pi4.cfg -c "init; reset halt; stm32l4x unlock 0; exit"
    # 3. flash
    sudo openocd -f tools/e77-swd-pi4.cfg -c "program .pio/build/e77_400m/firmware.bin 0x08000000 verify reset exit"

The terminal on the E77's USB port (115200) then shows `FH-TDMA ... starting`. The wires can come
off afterwards.

**Later versions, over USB.** Type `bootloader` in the E77's terminal: it restarts into the
STM32's serial bootloader on the same USB port. Close the terminal and write the new file with
either tool (both need the bootloader's even parity, which they set themselves):
- **STM32CubeProgrammer** (free from st.com):
  `STM32_Programmer_CLI -c port=COM72 br=115200 -w .pio\build\e77_400m\firmware.bin 0x08000000 -v -g 0x08000000`
- **stm32flash** 0.7 or later: `stm32flash -b 115200 -w .pio\build\e77_400m\firmware.bin -v -g 0x0 COM72`

Press 复位 (reset) to leave the bootloader without flashing. If the firmware ever doesn't start,
flash it over SWD again as above.

Saved settings live in the last 4 KB of flash. Both tools normally erase only the pages they
write, so a new version keeps them; a full chip erase (or an unlock) clears them.

Not run on hardware yet.
