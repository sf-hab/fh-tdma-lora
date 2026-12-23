# Phone terminal

[Back to the README](../README.md)

`web/phone.html` is a one-file web page that talks to a node over a USB cable or
Bluetooth from Chrome on an Android phone (or Chrome/Edge on a PC). It is laid out for a narrow
screen: big buttons instead of typing commands, a parsed node list, a text box, and a
log you can save.

## What you need

- An Android phone with USB host (OTG): nearly all current phones. A USB-C to USB-C
  cable, or an OTG adapter for a USB-A cable.
- Chrome on the phone.
- Or, without a cable: Bluetooth on the phone and `set ble on` on the node (below).
- The page opened over **https** (USB and Bluetooth are refused on plain http). See
  "Opening the page" below.

## Connecting

1. Plug the board into the phone. If Android offers to open another app for the
   device, say no (and close any serial terminal app: only one app can have the port).
2. Tap **Connect**, then **USB cable**, pick the board in Chrome's list and allow it.
3. The status line shows the USB chip and the node's mode (command or text mode).

The page sets 115200 baud and leaves DTR and RTS off, so connecting does not reset
the board. Chips it drives: CP210x (Heltec V3, most LilyGO boards), CH340, and CDC-ACM
(CH9102, ESP32-S3 native USB such as the XIAO). On a PC, choose **Web Serial port**:
Windows keeps the CP210x for its own driver, which Web Serial uses.

**Demo node** tries the page without a board.

## Bluetooth

The node can also offer its terminal over Bluetooth LE, so the phone needs no cable
and the board can sit in a box or on a mast.

1. Once, over USB (this page, PuTTY or `send_all.bat`): `set ble on`, then `reboot`.
   On this page: Commands > **Bluetooth** does both. The setting is saved.
2. On the phone, turn Bluetooth on. Tap **Connect**, then **Bluetooth**, and pick
   **FH-<mycall>** (for example FH-W6MRR-9) in Chrome's list. No pairing, no PIN.

Everything works as over USB: the same output goes to USB and Bluetooth, and you can
type on either. One phone at a time; the node advertises again when it disconnects.
`status` shows the Bluetooth line (connected or advertising, MTU, bytes dropped).

- Range is a room or two, more in the open.
- Anyone in range with a BLE app can connect and type commands: there is no PIN (no
  authentication in this project for now). Turn it off with `set ble off` + reboot
  where that matters.
- Bluetooth keeps the ESP32 from light sleep (`set lightsleep`) and draws a few mA
  more; leave it off on trackers running on batteries.
- The node uses the Nordic UART Service, so BLE serial apps (Serial Bluetooth
  Terminal, nRF Toolbox UART) work with it too.

### iPhone and iPad

Safari and Chrome on iPhone have no Web Bluetooth (and no USB serial), so the page
can't reach the node from them. Use the free **Bluefy** web browser from the App
Store instead:

1. Install Bluefy, open https://sf-hab.github.io/fhtdma-web/ in it.
2. Tap **Connect**, then **Bluetooth**, allow Bluetooth for Bluefy when iOS asks,
   and pick **FH-<mycall>**.

Don't pair the node in iOS Settings > Bluetooth: it has no pairing and won't show up
there. The connection is made from inside Bluefy (or a BLE app) each time.

Without Bluefy, a BLE UART app gives a plain terminal: **nRF Connect** or
**Bluefruit Connect** (UART mode), connecting to FH-<mycall>. Commands and output
are the same; there are no buttons, node list or map.

## Status band

The coloured band under the title is the net at a glance, on every tab:

- **Green**: on a net, synced, every node heard lately.
- **Amber**: something to check: a node offline or quiet, a weak link, holdover
  (no time beacon lately), missed manager beacons, or a status reading over 2 min old.
- **Red**: not on a net (searching, not slotted) or not synced.
- **Grey**: not connected, or still reading the node.

First line: role and net call (and this node's call and role). Second line: sync
quality with the last clock correction, and where the time comes from (for example
`W6MRR-9 (GPS)`, or `own GPS`). Third line: how many nodes are online, which are
offline, and the first thing to check. Tap the band for the Net tab.

The page keeps this current by running `status`, `who`, `stats` and `links` every
30 s (and `pos` and `gps` less often) while the node is in command mode. The replies go
to the log, hidden from view unless you untick **Hide auto refresh** (Save keeps them).
Untick **Refresh every 30 s** on the Net tab to stop it.

## Tabs

| Tab | What it does |
|---|---|
| Net | Net health: a summary with what to check, and tiles for the net, sync quality, time source, nodes online, packet delivery, radio errors, this node's GPS and its board (chip temperature, battery). Below, every node the page has heard of: green dot online, amber quiet for a while, red ring offline, with link quality, delivery %, RSSI, battery and temperature where known. Tap a node for its detail screen. **Forget offline** clears nodes that are gone for good. |
| Texts | Texts heard on the net and your own, with the delivery result (`heard by`, `delivered to`, `not acknowledged`). Pick a call in the **All** list, or **Text** on a node's detail screen, to send an `@CALL` direct text. Up to 200 characters. |
| Map | OpenStreetMap with a pin per node from position reports (`[POS]` lines, `pos`, and this node's `gps` fix), tracks as they move, grey after 10 min unheard. Tap a pin for altitude, speed, age and distance from the phone, and **Text** it. **My phone** adds the phone's own position (allow location), **Ask pos** runs `pos`, **Every 60 s** keeps asking. Map tiles need internet on the phone. |
| Tools / Commands | Operator mode (**Tools**): Refresh net, Positions, Rejoin net, GPS, Save log, Screen on. Technician mode (**Commands**, the switch at the top): every command in five groups, Network, Radio, Messaging, GPS and tracking, Diagnostics, each with buttons for the read commands and setting buttons that put `set ...` in the command box to finish; a box for any command and the reply under it. The switch is remembered on the phone. |
| Log | Everything the node printed, with phone times. **Save** writes a .txt file to Downloads, **Copy** puts it on the clipboard, **Screen on** keeps the phone awake during a test. |

### Node detail

Tap a node on the Net tab:

- **Status**: online, quiet or offline, last heard (time on the phone), role (manager,
  deputy, time source), address and slot.
- **Link**: link quality (Good, Fair, Poor), packet delivery, RSSI and SNR both ways
  (this node hears it, it hears this node) from the link reports every node sends about
  once a minute, how well the rest of the net hears it, average RSSI, last SNR,
  packets heard and missed since `stats reset`, and its timing error.
- **GPS and position**: when its last position report came, position, distance.
- **Board**: battery voltage and chip temperature.
- Buttons: **Text** it, show it **On map**, **Refresh**.

How the page judges:

- **Online / quiet / offline**: heard within 15 frames (at least 30 s), within 30 frames
  (at least 60 s), or longer. A node the net manager freed (`silent for 45 frames, slot
  freed`), or that the latest `who` no longer lists, is offline at once. The page
  remembers nodes per net call on the phone, so offline ones stay listed after a reload.
- **Link quality**: Good is 90 % or more of packets heard both ways and SNR 0 dB or
  better; Poor is under 60 % or SNR below -7 dB (SF7 decodes down to about -7.5 dB);
  Fair is in between.
- **Sync**: Reference (this node's GPS PPS), Locked (last correction within 1 ms),
  Locked loose, Acquiring, Holdover, Lost, Not synced.

Battery and temperature come from position reports and the `Board:` line of `status`,
firmware 0.34.0 and later. Temperature is the ESP32-S3 chip's own (Heltec V3, XIAO
ESP32-S3), a few degrees above the air. Battery voltage is read on the T-Beam
(AXP192/AXP2101 power chip) only: on the Heltec V3 the battery divider is on GPIO1,
which carries the GPS. On older firmware those fields say not reported; everything else
works on 0.33.3.

You don't have to enter text mode to send: the page enters text mode, sends the text
and leaves again. Command buttons leave text mode first, since in text mode every line
is sent as a text. Received texts show in either mode.

## Opening the page

Open **https://sf-hab.github.io/fhtdma-web/** in Chrome on the phone. It's served by
GitHub Pages from the public repository github.com/sf-hab/fhtdma-web, whose
`index.html` is a copy of `web/phone.html`. After changing `web/phone.html` here, copy
it over that `index.html` and push; Pages republishes it in about a minute.

USB and Bluetooth access need an https page, so opening the file from the phone's storage won't
work. On a PC, Chrome also allows `http://localhost` (`python -m http.server` in `web/`).

Chrome on Android only got Web Serial recently (Chrome 148, and only on phones that
expose serial ports), so the page uses WebUSB on the phone, which every Android Chrome
has.
