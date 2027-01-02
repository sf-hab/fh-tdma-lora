# Setup utility (Windows and Linux)

[Back to the README](../README.md)

`FH-TDMA-Setup.exe` (Windows) and `FH-TDMA-Setup-linux-x86_64.tar.gz` /
`FH-TDMA-Setup-linux-arm64.tar.gz` (Linux PC / 64-bit Raspberry Pi) flash a board and set it
up for a net in one window, with no PlatformIO, Python or terminal program needed. They carry
this firmware for every board. On Linux, see [Linux and Raspberry Pi](linux.md) first (the
`dialout` group).
Download, instructions and source: https://github.com/sf-hab/fhtdma-install

A new firmware version (`FW_VERSION` in `include/config.h`) reaching `main` does not make a
release by itself: a release of the utility is made only for a version the maintainer has
tested and marked ready, so the newest firmware on `main` may not have one yet. The release
notes name the firmware version and commit it carries.

The utility flashes the ESP32 boards it lists: Heltec V3 and V2, LilyGO T3 and T-Beam (915 and
433 MHz), XIAO ESP32-S3 + Wio-SX1262, the E22 board and, from release setup-0.38.0 on, the
T-Beam Supreme (flashing a Supreme through the utility hasn't been tried yet; after a manual
bootloader upload, press RST). The RAK boards are not in it: they have an nRF52840, which the
utility can't flash, so flash those with PlatformIO (see [Other boards](boards.md)).
