# Setup utility (Windows and Linux)

[Back to the README](../README.md)

`FH-TDMA-Setup.exe` (Windows) and `FH-TDMA-Setup-linux-x86_64.tar.gz` /
`FH-TDMA-Setup-linux-arm64.tar.gz` (Linux PC / 64-bit Raspberry Pi) flash a board and set it
up for a net in one window, with no PlatformIO, Python or terminal program needed. They carry
this firmware for every board. On Linux, see [Linux and Raspberry Pi](linux.md) first (the
`dialout` group).
Download, instructions and source: https://github.com/sf-hab/fhtdma-install

A new release of the utility appears there within about 6 hours of a new firmware
version (`FW_VERSION` in `include/config.h`) reaching `main`; the release notes name the
firmware version it carries.

The utility flashes the ESP32 boards it lists: Heltec V3 and V2, LilyGO T3 and T-Beam (915 and
433 MHz), XIAO ESP32-S3 + Wio-SX1262 and the E22 board. The T-Beam Supreme and the RAK boards
are not in it yet: flash those with PlatformIO or `upload_all` (see the README and
[Other boards](boards.md)).
