# Quick start: from boards in hand to a working net

[Back to the README](../README.md)

This page takes two or more boards to a net that passes text messages, on the 915 MHz
band, which needs no license in the US.

## 1. What you need

- **Two or more boards** from the list in the [README](../README.md). Easiest is a board
  with GPS built in, such as the **LilyGO T-Beam Supreme** or the **LilyGO T-Beam** (915 MHz
  version): the GPS and its timing pulse are already wired, so there is nothing to solder and
  every board keeps time on its own. On a classic T-Beam, check which radio it has (SX1276 or
  SX1262, printed on the radio module), because the setup utility lists the two separately.
  The Supreme has run on a net; the 915 MHz classic T-Beam hasn't yet, though its 433 MHz
  twin with the same pins has. A Heltec WiFi LoRa 32 V3 / V3.2 costs less and works too, but
  has no GPS (see "GPS is optional" below). The setup utility doesn't flash RAK boards: for those, see
  [Other boards](boards.md).
- **A 915 MHz antenna on every board, screwed on before the board gets power.** A LoRa
  radio that transmits without an antenna can damage itself.
- **A USB data cable** for each board (some cables carry power only), and a Windows or
  Linux computer.
- **GPS is optional.** Boards without one take their time from the net. To add one later,
  see [Wiring](wiring.md).

## 2. Get the setup utility

Download `FH-TDMA-Setup.exe` from the newest release at
https://github.com/sf-hab/fhtdma-install/releases and run it. Windows may say "Windows
protected your PC" because the program isn't code-signed: **More info > Run anyway**.
Heltec and LilyGO boards need the CP210x USB driver from Silicon Labs if Windows doesn't
find the board.

On Linux, the [setup utility](setup-utility.md) page says which download to use, and
[Linux](linux.md) has the one-time `dialout` step.

## 3. Flash and set up each board

Plug in one board, close any terminal program, and in the utility:

1. **Select hardware.** Pick the board's port, and check that the board type is right
   (**Identify** helps).
2. **Configure network.** Network call sign: make one up, or use your own call sign. It
   must be **the same on every board** of the net: it picks the hop sequence. Band: **915**.
3. **Configure node.** The node call sign must be **different on every board**:
   **Suggest** gives the next free one, such as `W6MRR-1`, `W6MRR-2`. GPS: leave it on
   *Automatic detection*.
4. **Program device.** Press **Flash firmware** and wait for it to finish.

Unplug the board, plug in the next one, press **Refresh** and repeat. Use the same network
call sign each time.

If a flash stops at "Connecting...", hold the board's PRG (or BOOT) button until it starts.
More detail on each step: the [setup utility](https://github.com/sf-hab/fhtdma-install#using-it)
instructions.

## 4. Power them up and wait

Put the boards anywhere in the same room and give each one power. A USB charger is fine for all but the one you type on.

The first board looks for a net, finds none, and starts one: give it **2 to 3 minutes**.
The others join it within about a minute. Nothing needs to be set for this: boards with a
GPS fix share GPS time, and the rest follow them or one of the boards.

## 5. Open a terminal and check the net

Connect to one board at **115200 baud**, any of these ways:

- **Phone or PC browser:** the [phone page](https://sf-hab.github.io/fhtdma-web/) in
  Chrome on Android, or Chrome or Edge on a PC. Tap **Connect**, then **USB cable** (on a
  PC, **Web Serial port**). See [Phone terminal](phone.md).
- **Bluetooth, no cable (Android or iPhone):** turn Bluetooth on once over USB (phone page
  **Tools > Bluetooth > Turn on and reboot**, or type `set ble on`, then `reboot`). It stays
  on. Then open the phone page in Chrome on Android, or on an iPhone in the free
  [Bluefy – Web BLE Browser](https://apps.apple.com/app/id1492822055) app (Safari and Chrome
  on iPhone can't do Bluetooth or USB), tap **Connect**, then **Bluetooth**, and pick
  **FH-** and the board's call sign. No pairing or PIN.
- **Windows:** PuTTY, Connection type *Serial*, the board's COM port, speed 115200.
- **Linux:** `screen /dev/ttyUSB0 115200` (a XIAO is `/dev/ttyACM0`).

Type `status` and press Enter. A board that's on the net shows `synced` on the
`Time mode:` line and `member` or `net manager` on the `Net role:` line. Then type `who`:
it lists every board on the net by its call sign, and the list is the same on every board.

## 6. Send a message

Type `text` to enter text mode, then type a line and press Enter. It goes to every board
on the net. A moment later your board says who heard it, for example
`[heard by 2: W6MRR-2, W6MRR-3] "hello"`, and the other boards print it as
`[W6MRR-1] hello`. Start a line with `@` and a call sign (`@W6MRR-2 meet at 5`) to send to
one board only. Type `exit` to leave text mode. On the phone page, the **Texts** tab does
all this for you.

That's a working net.

## If something's wrong

| What you see | What to do |
|---|---|
| The utility doesn't list the board | Try another USB cable (data, not charge-only). Windows: install the CP210x driver. Linux: the `dialout` step in [Linux](linux.md). |
| "Access is denied" or the port is busy | Close PuTTY, the phone page or any other program that has the port open. |
| `who` lists only the board itself, or differs between boards | Check that every board has the same network call sign and band (`set` lists the settings). Then type `rejoin` on the board that's alone. More in [Time, GPS and a bench test](time-and-gps.md). |
| Texts say `[not acknowledged]` | Check that every board has its antenna on. `links` shows what each board hears from the others. |

## Next steps

- **More range:** boards start at 2 dBm, which is right for a bench. For outdoor use,
  `set power 14` (up to 22 on SX1262 boards, 17 on SX1276 boards); the board still uses
  less when it can.
- **GPS, audio and push-to-talk wiring:** [Wiring](wiring.md).
- **Position reports, voice, busy channels and more:** [Using the net](using-the-net.md).
- **Every command:** [Terminal commands](commands.md), or `help` on a board.
- **Which rules apply:** [Rules for using the radios](regulatory.md) (Part 15 on 915, Part 97
  on the amateur bands).
- **Amateur bands (33 cm, 70 cm):** [Part 97](part97.md). Each node call sign must then be
  your amateur call sign, such as W6MRR or W6MRR-2.
