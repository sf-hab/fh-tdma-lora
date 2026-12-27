# Firmware update over Bluetooth

[Back to the README](../README.md)

A board can take new firmware from the [phone page](phone.md) over Bluetooth, with no
cable and without taking it off the mast. The board checks the file before it uses it,
and goes back to its old firmware by itself if the new one doesn't start properly.

## What you need

- An ESP32 board (not a RAK) on firmware 0.36.0 or later, with Bluetooth on (`set ble on`, then
  `reboot`). Older firmware has no Bluetooth update: update it once over USB with the
  [setup utility](setup-utility.md).
- Firmware with a signing key built in. The key in this repository's
  `include/update_key.h` is still all zeros, which means no key: boards built from it refuse
  every Bluetooth update, and releases carry no update files, until whoever signs the
  releases makes a key (see "For whoever signs the releases" below). Until then, update over
  USB.
- The update file for the board's type, from the
  [release page](https://github.com/sf-hab/fhtdma-install/releases/latest):
  `FH-TDMA-<version>-<board>.fhu`, for example `FH-TDMA-0.36.0-heltec_v3.fhu`. The
  board type is on the phone page (Tools, Firmware update, "This board"), and in the
  `status` and `update` commands. Download it on the phone.

## Updating

1. Connect the phone page over **Bluetooth**.
2. Tools, turn on Technician mode, open **Firmware update**.
3. **Choose file** and pick the `.fhu` file. The page shows its version and board type.
4. **Update**, then confirm. Keep the phone near the board and the page open. It takes
   about one to three minutes, depending on the phone.
5. The board restarts and Bluetooth drops. Connect again after about 15 seconds;
   `status` shows the new version.

While the file comes over, the board stays off the air: it leaves the net and joins
again after the restart, like any board that was switched off for a few minutes. A
net manager's deputy takes over in the meantime.

**Cancel** stops at any time; the board keeps its old firmware. So does a lost
Bluetooth connection, or a phone that stops sending for 30 seconds.

## What the board checks

- **Signature.** Release files are signed. A board takes only files signed with the
  key its firmware was built with, so a file from someone else's build, or a damaged
  one, is refused before anything is written.
- **Board type.** A file made for another board type is refused (for example a
  `tbeam` file on a `heltec_v3`).
- **Size and checksum.** The whole file must arrive intact (SHA-256), and the ESP32
  must accept the new image, before the board switches to it.

The new firmware goes into the spare half of the board's flash. The old firmware stays
where it is until the next update.

## Going back by itself

After the restart the new firmware is **on trial**. It is kept once it has run for one
minute with the radio working. If the board resets or crashes before then, or the
radio isn't found (a file for the wrong variant of a board, say), the board starts its
old firmware again. `update` then says so:

```
Last update: update to 0.36.1 did not start properly: back on 0.36.0
```

So don't power the board off in its first minute after an update, or it goes back to
the old firmware; just update again.

## The `update` command

```
update          firmware version, board type, running slot, spare slot, update key, last result
update abort    stop an update that is being received
```

## For whoever signs the releases

The signing key is an ECDSA P-256 key pair. Its public half is built into the firmware
(`include/update_key.h`); its private half signs the update files and is **never**
committed. Firmware built with the all-zero placeholder key refuses every Bluetooth
update.

Make a key pair once, on your own computer:

```
pip install cryptography
python tools/fhupdate.py keygen --out update-key.pem
```

It writes the private key to `update-key.pem` and prints the new
`include/update_key.h`. Or open `web/update-key.html` in Chrome or Edge: it makes the
pair in the browser, with nothing sent anywhere.

- Keep `update-key.pem` somewhere safe (a password manager). Anyone with it can make
  files your boards accept. If it is lost, boards can still be updated over USB, and a
  new key can be built in.
- For release builds to be signed, add it as the repository secret `FH_UPDATE_KEY` of
  [sf-hab/fhtdma-install](https://github.com/sf-hab/fhtdma-install) (Settings, Secrets
  and variables, Actions). The release workflow then signs every board's file and
  attaches them to the release. Without the secret, releases have no `.fhu` files.
- Commit the printed `include/update_key.h`. Boards take signed updates once they run
  firmware with that key, flashed over USB the first time.

To sign a build by hand:

```
python tools/fhupdate.py make --key update-key.pem --env heltec_v3 .pio/build/heltec_v3/firmware.bin FH-TDMA-0.36.0-heltec_v3.fhu
python tools/fhupdate.py info FH-TDMA-0.36.0-heltec_v3.fhu --pubkey include/update_key.h
```

The file layout is described in `src/fwfile.h`. Over Bluetooth, the page writes the
file to the board's update service in numbered pieces; the board acknowledges every
4 KB and asks again for anything lost (`src/update.cpp`).
