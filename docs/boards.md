# Other boards

[Back to the README](../README.md)

LilyGO T-Beam, LilyGO T-Beam Supreme, Seeed XIAO ESP32-S3 + Wio-SX1262, Ebyte E22-400M22S: building and setting
them up. Pins for every board are in [Wiring](wiring.md).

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

Tested on one 915 MHz Supreme: the power chip, radio, OLED and GPS data work and it joins a
net of Heltecs. PPS has not been checked yet (no fix indoors).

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
