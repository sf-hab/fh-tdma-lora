#!/bin/bash
# Host test for Bluetooth firmware updates (test_update.cpp): makes test keys and
# update files with tools/fhupdate.py, builds update.cpp + fwfile.cpp against real
# mbedtls 2.28 (the version in arduino-esp32 2.0.x), and runs them.
# Needs python3 with the "cryptography" package, g++, git. Run from anywhere.
set -e
cd "$(dirname "$0")/../.."
ROOT=$PWD
MB=${MBEDTLS_DIR:-/tmp/mbedtls-2.28.8}
if [ ! -f "$MB/library/libmbedcrypto.a" ]; then
  [ -d "$MB" ] || git clone -q --depth 1 -b v2.28.8 https://github.com/Mbed-TLS/mbedtls.git "$MB"
  make -s -C "$MB/library" libmbedcrypto.a >/dev/null
fi
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
python3 tools/fhupdate.py keygen --out "$T/key.pem" > "$T/update_key.h" 2>/dev/null
python3 tools/fhupdate.py keygen --out "$T/other.pem" > "$T/other_key.h" 2>/dev/null
python3 - "$T" <<'PY'
import os, sys
t = sys.argv[1]
img = bytes([0xE9]) + os.urandom(300 * 1024 + 17)
open(os.path.join(t, "fw.bin"), "wb").write(img)
PY
python3 tools/fhupdate.py make --key "$T/key.pem" --env heltec_v3 --version 9.9.9 "$T/fw.bin" "$T/good.fhu" >/dev/null
python3 tools/fhupdate.py make --key "$T/key.pem" --env tbeam --version 9.9.9 "$T/fw.bin" "$T/tbeam.fhu" >/dev/null
python3 - "$T" <<'PY'
import sys
t = sys.argv[1]
d = bytearray(open(t + "/good.fhu", "rb").read())
d[100000] ^= 0x55   # a byte of the image: header and signature still good
open(t + "/badimg.fhu", "wb").write(d)
PY
python3 tools/fhupdate.py info "$T/good.fhu" --pubkey "$T/update_key.h" >/dev/null
! python3 tools/fhupdate.py info "$T/good.fhu" --pubkey "$T/other_key.h" >/dev/null
! python3 tools/fhupdate.py info "$T/badimg.fhu" >/dev/null
hex() { python3 -c "import re,sys;print(''.join(re.findall(r'0x([0-9a-f]{2})',open(sys.argv[1]).read().split('UPDATE_PUBKEY')[1])))" "$1"; }
cat > "$T/keyref.cpp" <<'CPP'
#include "update_key.h"
const uint8_t* testKey() { return UPDATE_PUBKEY; }
CPP
g++ -std=gnu++17 -Wall -DARDUINO -DBOARD_HELTEC_V3 -I"$T" -I"$MB/include" -Itest/host/stubs -Iinclude -Isrc \
  test/host/test_update.cpp src/update.cpp src/fwfile.cpp "$T/keyref.cpp" "$MB/library/libmbedcrypto.a" -o "$T/test_update"
"$T/test_update" "$T/good.fhu" "$T/tbeam.fhu" "$(hex "$T/update_key.h")" "$(hex "$T/other_key.h")" "$T/badimg.fhu"
