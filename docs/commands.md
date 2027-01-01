# Terminal commands

[Back to the README](../README.md)

Commands are in five groups, the same as on the phone page's Commands tab. `help` on a node prints a shorter version, `help <group>` one group. Defaults in brackets. `set name` is the same as `set mycall`.

```
-- Network --
status               firmware, net role, power, board, band, radio, time sync and source,
                     hopping, texts, voice
who                  nodes on the net: call sign, address, slot, role, last heard, distance
                     (a member drops nodes the manager's directory no longer lists)
links [call]         link matrix: what every node hears from every other node (RSSI/SNR/% heard)
rejoin               drop this node's time and net and listen again (about 2 min at most),
                     joining the net it hears; for a board stuck on a net of its own
scout                listen on the acquisition channel now for one epoch (17 s) and list
                     other nets' time sources and how far their time is from ours
set call <CALL>      net call sign: seeds the hops, keeps nets apart (same on every node)
set mycall <CALL>    own call sign, 1-8 characters, unique on the net (needed on ham bands)
set group <CALL>|off orthogonal nets, 33cm only: shared group call seeds the hops [off]
set netnum <0-9>     orthogonal nets: this net's number in the group [0]
set netmode <mode>   managed | static [managed]
set listen <s>       how long to listen for a manager before starting a net [20]
set n <2-256>        starting N if this node starts the net (static mode: N for all) [8]
set id <0..N-1>      static mode only: node ID = slot, unique per node
set time <mode>      auto (GPS, else follow or be the time source) | gps | local (ham bands) [auto]
set netmove on|off   fixed frequency: manager moves the net off a busy channel [on]
set portable on|off  a board that travels: never a deputy, hands the net to a home board, yields to a home manager [off]
set bridge on|off    node at a Pi bridge: $FHB lines on USB, no echo or prompt [off]

-- Radio --
scan [all|reset]     channel survey: busy channels, other LoRa nets, hop set, blocks
survey on [s] [chan] drive survey: noise on every channel + GPS position as CSV, no TX [5 s]
survey off           end the drive survey (docs/noise-survey.md)
set band <band>      915 (Part 15) | 33cm | 70cm (Part 97), reboot to apply [915]
set power <dBm>      maximum TX power: 2..17 (SX1276/78) or -9..22 (SX1262) [2];
                     RAK 1 W kit -1..30 at the antenna
set apc on|off       adaptive TX power, never above set power [on]; full power while any
                     node of the net has not been heard for 60 s (it may have moved away)
set apcmargin <dB>   adaptive power: margin above sensitivity, 5-40 [15]
set sf 7|6|5         spreading factor; 6/5 SX1262 boards only, shorter range [7]
set bw 125|62.5      bandwidth kHz; 62.5 only at sf 5 (about 3 dB more range) [125]
set hop on|off       TDMA + hopping, needs time auto or gps [on]
set ch <0-126>       fixed channel (hop off, ham bands) and time acquisition channel [63]
set freq <MHz>|hop   ham bands: TDMA on one channel (the home channel), no hopping [hop]
set base70 <MHz>     70cm: first of the 10 channels, 420.1-448.1 [433.1]
set block <MHz>[-<MHz>]    leave a known transmitter's channels out of the hop set
set unblock <MHz>[-<MHz>]  put them back; set block clear removes all
set hopadapt on|off  skip channels the survey finds busy [on]
set hopbusy <pct>    busy in this % of quiet slots counts as busy, 5-90 [20]
set lbt <dBm>|off    listen before talk: hold a packet if the channel is above this [-90]
set survey on|off    measure idle channels for scan [on]
set stationid <how>  ham bands: both (CW + RTTY) | cw | fsk | lora [both]
set idfreq <MHz>     CW/RTTY ID frequency, or default (the fixed channel)

-- Messaging --
text                 text mode: up to 200 chars per line, @KD2ABC hello for one node; exit leaves
set monitor on|off   also show @CALL texts addressed to other nodes [off]
set retries <0-5>    resend an unacknowledged text up to n times [2]
set voice on|off     PTT sends Codec2 voice [on]
set codec <rate>     Codec2 2400, 1600 or 1200 [2400]
audio                mic type, level, PTT state, audio test status (Heltec V3, XIAO voice)
audio loop on|off|ptt  mic to speaker: always, off, or only while PTT is held
audio loop codec     while PTT is held: mic -> Codec2 -> speaker, no radio
audio micgain <dB>   mic gain -10..30 dB [12]; aim for speech peaks near -12 dBFS
audio gain <dB>      output level -40..30 dB [-12]
audio tone on|off    1 kHz test tone on the audio output
audio meter on|off   print the mic level twice a second
audio mic left|right I2S channel for the mic (L/R to GND = left)
audio mictype inmp441|sph0645  which I2S mic is wired [inmp441]; SPH0645 runs I2S at 32 kHz
audio sdelay auto|0|1|2  mic data timing [auto]; auto finds a setting that reads the SPH0645 clean

-- GPS and tracking --
gps                  GPS time, fix, satellites, PPS
gps trace            when each GPS sentence arrives against the PPS pulses, for 3 s
pos                  my position and every position report heard
set posint <s>       position report at least every s seconds, 10-3600, 0 = off [120]
set posecho <how>    received reports print as line | csv | off [line]
set pos <lat> <lon> [alt]  fixed position for a node without GPS; set pos gps to undo
set gps <rx> [tx] [pps]  GPS pins on the board's processor (reboot to apply)
pinscan              find which GPIO a signal (e.g. GPS TX) is wired to

-- Diagnostics --
help [group]         command list; help network|radio|messaging|gps|diagnostics for one group
set                  all current settings
stats [reset]        per-node packet counts, loss, RSSI, time error; failed retunes; packets by type
timing [csv|reset]   slot timing: sync error, slot and TX start delay, guard margins, late TX, missed slots (docs/timing.md)
test on|off          ping in every own slot (hop on) or every interval (hop off)
range on|off         range test feed for the phone page's Range tab (not saved, off at boot):
                     $RX,<call>,<type>,<rssi>,<snr>,<its dBm>,<channel>  every packet heard
                     $BY,<call>,<rssi>,<snr>,<pct>  a link report says how <call> hears us
                     $FR,<role>,<beacon 1|0|->,<missed>,<my dBm>,<lat>,<lon>,<km/h>,<sats>,<manager>  each frame
set interval <ms>    test ping interval when hop is off
set powersave on|off tracker: radio sleeps in unneeded slots, CPU 80 MHz, OLED off,
                     GPS power save (not in time mode gps) [off]
set lightsleep on|off with powersave: ESP32 light sleep in those slots; not in time mode
                     gps; waits 2 min after boot or typing [off]
set ble on|off       Bluetooth LE terminal as FH-<mycall> for the phone page or a BLE serial
                     app; no pairing PIN; reboot to apply [off]
update               firmware update over Bluetooth: version, board type, key, last result
update abort         stop an update that is being received (docs/firmware-update.md)
reboot
```

Settings are saved to flash when changed. Numbers must be whole numbers in range
(`set ch 5x` is refused rather than read as 5). Changing `call`, `netmode`, `time`
or `hop` makes the node rejoin the net. `set mycall` on the manager renames it in place;
on a member it rejoins so the manager can check the name. `set n` and `set id` only
cause a rejoin in static mode.
