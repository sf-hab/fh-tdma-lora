# Security policy

## Reporting a problem

Please report security problems privately, not in a public issue: on this repository's
**Security** tab, choose **Report a vulnerability** (GitHub's private reporting). Only the
maintainers see the report. You should hear back within two weeks.

## What counts

FH-TDMA LoRa has **no encryption and no authentication by design**: anyone with the firmware
and a net call can join or listen to that net, and the Pi-to-Pi link trusts its peers. That
is known and not a vulnerability. Problems worth reporting include:

- a packet heard over the air that crashes, hangs or takes over a node;
- getting firmware past the signature check of the Bluetooth firmware update, or onto
  the wrong board type;
- anything that makes a node transmit outside its band, power or duty limits, or without
  station identification on the amateur bands.

## Supported versions

Only the newest version is supported: `main` of each repository, and the newest
[setup utility release](https://github.com/sf-hab/fhtdma-install/releases). Fixes are not
backported.
