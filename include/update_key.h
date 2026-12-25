#pragma once
// Public half of the key that signs firmware update files (.fhu). A board takes an
// update over Bluetooth only if its file is signed with the matching private key.
// The private key never goes in this repository: it is kept by whoever signs the
// releases (see docs/firmware-update.md). All zeros = no key: Bluetooth updates are
// refused and the board is updated over USB as before.
//
// Make a key pair: python tools/fhupdate.py keygen   (or web/update-key.html)
// then paste the public key it prints here.
#include <stdint.h>

static const uint8_t UPDATE_PUBKEY[65] = {0};
