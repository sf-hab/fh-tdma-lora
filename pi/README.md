# Raspberry Pi bridge

The Pi bridge software (`fhbridge.py`, its test, installer, service, link page and setup
guide) lives in its own repository:

**https://github.com/sf-hab/fhtdma-pi**

The node side (`set bridge on`) is here in the firmware: `src/bridge.h` and
`src/bridgeframe.h`. Bridging needs firmware 0.25.0 or later on the bridge node; the link
page (`--web`) needs firmware 0.33.0 or later on the nodes, since it shows their link reports.

What users can type once nets are bridged: `@CALL text` reaches a call on another net,
`@ALL text` goes to every net, `#NETB text` (or `#NETB,NETC text`) goes to the named nets.

Two scripts in this repository's top folder run on the Pi itself, for the boards on its hub:

- `./upload_all.sh` flashes every board (stops `fhbridge` for the flash and starts it again).
- `./boards.sh` lists every board: port, `/dev/serial/by-path` name, call, net, firmware,
  bridge mode. Use its by-path name for `--node`.

## Contact

- Martin, W6MRR: W6MRR@ARRL.net
- SF-HAB: https://SF-HAB.org
