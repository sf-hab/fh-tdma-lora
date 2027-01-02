# Linux and Raspberry Pi

Everything needed to set up and run a net works from Linux: a Linux PC or a Raspberry Pi with
the boards on its USB hub. The commands here are for Debian, Ubuntu and Raspberry Pi OS.

## One-time setup

**Let your user open the boards' ports.** USB serial ports belong to the `dialout` group,
and a new Linux user isn't in it. Without it every tool fails with "Permission denied":

```
sudo usermod -aG dialout $USER
```

Then log out and back in (on a Pi, `sudo reboot`): a new group only counts from the next
login. `groups` must list `dialout`. The setup utility and the scripts say so when this is
missing.

**Python's serial library** for the scripts: `sudo apt install python3-serial git`.

**The scripts:** `git clone https://github.com/sf-hab/fh-tdma-lora` and `cd fh-tdma-lora`
(later `git pull` updates them).

Boards appear as `/dev/ttyUSB0`, `/dev/ttyUSB1`... (Heltec, LilyGO, T-Beam: CP210x, CH9102
or CH340 USB chip) or `/dev/ttyACM0`... (XIAO ESP32-S3, its own USB). If a board doesn't
appear, run `dmesg | tail` just after plugging it in. On Ubuntu, a board with a CH340 or
CH9102 chip can be grabbed by `brltty` (a Braille display driver): `sudo apt remove brltty`.

## Flash and set up boards

- **Setup utility** (one board at a time, in a window): download
  `FH-TDMA-Setup-linux-x86_64.tar.gz` (PC) or `FH-TDMA-Setup-linux-arm64.tar.gz` (Pi with
  64-bit Raspberry Pi OS) from the
  [releases](https://github.com/sf-hab/fhtdma-install/releases), then
  `tar xzf FH-TDMA-Setup-linux-*.tar.gz` and `./FH-TDMA-Setup`. It needs a desktop; on a Pi
  without one, or with 32-bit Raspberry Pi OS, use the scripts below (or run the utility from
  source, see its README). Same steps as on Windows: [setup utility](setup-utility.md).
- **`./upload_all.sh`** builds the firmware and flashes every board at once (installs
  PlatformIO the first time). See Build and flash in the [README](../README.md). If one
  board type's build fails, its boards are left out and the rest are still flashed; the
  end of the run lists the boards that were NOT flashed.

**RAK boards on a Raspberry Pi.** PlatformIO's nRF52 platform asks for a GCC ARM toolchain
(7.2) that has no package for ARM Linux, so a plain `pio run -e rak4631` on a Pi stops with
"Could not find the package with 'platformio/toolchain-gccarmnoneeabi' requirements".
`upload_all.sh` works round it on a Pi by taking the newer GCC 9.3 toolchain for RAK builds
(the PC builds keep 7.2). To do the same by hand:
`export FHTDMA_NRF52_TOOLCHAIN=platformio/toolchain-gccarmnoneeabi@~1.90301.0` before
`pio run`. This needs 64-bit Raspberry Pi OS. If the RAK build still fails on the Pi, flash
RAK boards from a PC with the setup utility or `upload_all.ps1`, and leave them out on the Pi
with `-p` for the other ports.

## Run the net from the command line

| Script | What it does |
|--------|--------------|
| `./boards.sh` | Lists every board: port, stable `/dev/serial/by-path` name, call, net, firmware, bridge mode |
| `./send_all.sh <command>` | Types one command into every board and prints each reply, e.g. `./send_all.sh status` |
| `./send_all.sh -f net.txt` | Every line of a file to every board, in order (same file format as `send_all.bat -File`, see the README) |
| `./log_all.sh` | Logs every board's terminal with timestamps, asks `who` and `status` every 5 minutes |
| `./upload_all.sh` | Builds and flashes every board |

Options: `-p /dev/ttyUSB0,/dev/ttyUSB2` limits `send_all.sh` and `log_all.sh` to those ports;
`./send_all.sh -w 3000 scan` waits 3 s for each reply (default 1.5 s); `./log_all.sh -t 10` also asks `timing csv`
every 10 minutes for a timing run ([Slot timing](timing.md)); `./log_all.sh -e 2`
asks every 2 minutes (`-e 0` never), `-a who,status,gps` changes what it asks. `-h` on each
shows the rest.

**log_all.sh** writes `logs/<date>_<time>/`: one file per board, named after its USB socket
(`usb-0-1.2.log`), and `all.log` with every board in time order, each line tagged with the
socket and the board's call sign. Lines starting with `*` or `!`, and ports coming and
going, also show on screen. It keeps running when boards lose power: the log notes when a
port went and when it came back, then asks that board for `status`. That makes it the tool
for power-cycle and cold-start tests. A board plugged in later is picked up too. Ctrl+C
stops it; send the folder when reporting a problem.

None of the scripts resets a board by opening its port, so a running net isn't disturbed. `send_all` and `log_all` (Linux and Windows) send Ctrl-C before every command: it takes a
board out of text mode without transmitting anything, so a board left in text mode (by the
phone page, say) never sends the commands to the net as messages. It does put that board
back in command mode, and the log notes it.

## With the Pi bridge running

Only one program can use a port at a time. While `fhbridge` runs, `send_all.sh` and
`log_all.sh` leave its board out (the bridge logs that one itself), `boards.sh` warns, and
`upload_all.sh` stops the bridge for the flash and starts it again. To reach the bridge's
board yourself: `sudo systemctl stop fhbridge`, do the work, `sudo systemctl start fhbridge`.

Terminals on Linux: `pio device monitor -p /dev/ttyUSB0 -b 115200` (Ctrl+C quits),
`screen /dev/ttyUSB0 115200` (Ctrl+A then K quits) or `minicom -D /dev/ttyUSB0 -b 115200`.
Close them before running a script on the same board.

## Phone page and link page

The [phone page](phone.md) works in Chrome or Chromium on Linux over USB (Web Serial); it may
also need the `dialout` group. The bridge's link page is a web page: open
`http://<pi address>:8080` in any browser.
