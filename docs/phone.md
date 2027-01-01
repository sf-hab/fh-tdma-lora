# Phone terminal

[Back to the README](../README.md)

`web/phone.html` is a one-file web page that talks to a node over a USB cable or
Bluetooth from Chrome on an Android phone (or Chrome/Edge on a PC). It is laid out for a narrow
screen: big buttons instead of typing commands, a parsed node list, a text box, and a
log you can save.

![The phone page on an Android phone, plugged by USB into a DIY Heltec board, with a T-Beam Supreme beside it](phone-and-radios.jpg)

The phone page on Texts, plugged by USB into the board on the left. Left: a DIY radio, a
Heltec V3.2 on a prototyping board with a separate GPS module and its antenna on a
copper-clad square. Right: a ready-made radio with GPS built in, the LilyGO T-Beam
Supreme (indoors here, so no fix yet; it takes its time from the net). The page shows the
board on the net, its time locked, 12 of 12 boards online, and a "Hello world" text heard
by 11 of them.

## What you need

- An Android phone and a USB cable from the phone to the board. A phone with a USB-C
  port takes a plain USB-C cable (USB-C to USB-C, or USB-C to the board's micro-USB). An
  older phone with a micro-USB port needs an OTG cable or adapter.
- Chrome on the phone.
- Or, without a cable: Bluetooth on the phone and `set ble on` on the node (below).
- The page opened over **https** (USB and Bluetooth are refused on plain http). See
  "Opening the page" below.

Tried so far: Chrome on a Samsung Galaxy S23 over USB and Bluetooth, Chrome on a Windows PC
over Web Serial, and an old Samsung Galaxy S7 (micro-USB) with an OTG cable. Over a cable the
phone powers the board, so an older phone may slow down, warm up or drain quickly; Bluetooth,
or a board with its own battery, takes that load off the phone.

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

Bluetooth is off on a new board. Turn it on once, over the USB cable:

1. Plug the board into the phone, tap **Connect**, then **USB cable**.
2. Tap **Tools** at the bottom, then **Bluetooth**, then **Turn on and reboot**. (In
   technician mode it is Commands > Diagnostics > **Bluetooth**.) The board restarts
   with Bluetooth on, and stays that way: the setting is saved.
3. Unplug the cable. On the phone, turn Bluetooth on. Tap **Connect**, then
   **Bluetooth**, and pick **FH-<mycall>** (for example FH-W6MRR-9) in Chrome's list.
   No pairing, no PIN.

From a PC terminal (PuTTY or `send_all.bat`) step 2 is `set ble on`, then `reboot`.
The Connect menu has the same steps under **Bluetooth: how to turn it on**. The same
**Bluetooth** button turns it off again.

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
| Texts | While this tab is open the node is in text mode; every other tab puts it back in command mode, so you never type `text` or `exit`. Texts heard on the net and your own, with the delivery result (`heard by`, `delivered to`, `not acknowledged`). Pick a call in the **All** list, or **Text** on a node's detail screen, to send an `@CALL` direct text. Up to 200 characters. |
| Map | OpenStreetMap with a pin per node from position reports (`[POS]` lines, `pos`, and this node's `gps` fix), tracks as they move, grey after 10 min unheard. Tap a pin for altitude, speed, age and distance from the phone, and **Text** it. **My phone** adds the phone's own position (allow location), **Ask pos** runs `pos`, **Every 60 s** keeps asking. Map tiles need internet on the phone. |
| Range | Drive and walk tests. Watches one node (the net manager unless you pick another) and shows its **margin** big: SNR above the decode limit (SF7 −7.5 dB), green 10 dB or more, amber 4–10, red under 4, black **LOST** when nothing has come for 3 frames (6 s at least). Under it: RSSI, SNR, the power that node sends with, distance and the farthest point it was heard. A strip of the last 60 manager beacons (green heard, red missed), tiles for how that node hears this one (from its link report, about once a minute), both ends' power, position (board GPS, else the phone) and the noise level here. A graph of SNR over 5 min, 15 min, 1 h or by distance; the list of every node heard with its margin. **Sound** beeps for each packet from the watched node, higher when stronger, and gives a low tone every 4 s while it is lost, so you can drive without looking. **Start on connect** (on by default) starts it whenever the page connects. Connect and start before you drive off: the page only sees what happens while it is connected. **Save CSV** writes every packet, frame and report with time and position; the log survives a page reload. The Map tab shows the **Signal track**, a dot every 15 m coloured by margin, black where it was lost. Needs firmware 0.36.1 or later on the board the phone is connected to (`range on`); with older firmware it runs in a basic mode from `stats` every 5 s. Nothing changes on the other boards. |
| Tools / Commands | Operator mode (**Tools**): Refresh net, Positions, Bluetooth on/off, GPS, Save log, Screen on. Technician mode (**Commands**, the switch at the top): every command in five groups, Network, Radio, Messaging, GPS and tracking, Diagnostics, each with buttons for the read commands and setting buttons that put `set ...` in the command box to finish; a box for any command and the reply under it. The switch is remembered on the phone. |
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

The bottom tabs set the node's mode: **Texts** is text mode (labelled under the tab),
every other tab is command mode. The auto refresh on the Texts tab steps out to command
mode for its commands and back; those switches are hidden in the log view like the
refresh itself. Received texts show in either mode.

### Not on a net: Rejoin and Scout

When the node isn't on a net (searching, joining, not synced), or hears no other node
(a net of its own), a strip under the coloured band says so, with **Rejoin** and, when
the node is synced and hopping, **Scout**. It goes away once the node is on a net with
others again.

- **Rejoin** (`rejoin`): drop this node's time and net, listen up to about 2 minutes,
  join the net it hears. For a board stuck on a net of its own.
- **Scout** (`scout`): listen on the acquisition channel for 17 s and list other nets'
  time sources; a better one is joined on its own.

## Opening the page

Open **https://sf-hab.github.io/fhtdma-web/** in Chrome on the phone, or scan this code.
Every board also prints the address when it starts and at the end of `help`.

![QR code for https://sf-hab.github.io/fhtdma-web/](phone-page-qr.png)

Install it to get an icon on the home screen: in Chrome, menu (⋮) > **Add to home screen**
(or **Install app**); on an iPhone in Bluefy, Share > **Add to Home Screen**. Once opened
online, the page also works with no signal, which is what you want in the field. It keeps a
copy of itself and fetches a new version whenever the phone is online. The map needs a
signal for its tiles.

The page is served by
GitHub Pages from the public repository github.com/sf-hab/fhtdma-web, whose
`index.html` is a copy of `web/phone.html`; `manifest.webmanifest`, `sw.js` and the icons in
`web/` are copied as they are. After changing `web/phone.html` here, copy it over that
`index.html` and push; Pages republishes it in about a minute.

USB and Bluetooth access need an https page, so opening the file from the phone's storage won't
work. On a PC, Chrome also allows `http://localhost` (`python -m http.server` in `web/`).

Chrome on Android only got Web Serial recently (Chrome 148, and only on phones that
expose serial ports), so the page uses WebUSB on the phone, which every Android Chrome
has.

## Firmware update

Over Bluetooth, Tools (Technician mode), **Firmware update** sends a new firmware file
to the board. See [Firmware update over Bluetooth](firmware-update.md).
