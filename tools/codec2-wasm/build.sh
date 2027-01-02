#!/bin/sh
# Builds Codec2 for the browser and writes web/voice-test.html.
# Uses the same pinned Codec2 source as the firmware (platformio.ini).
# Needs emsdk (https://github.com/emscripten-core/emsdk) activated: emcc on PATH.
set -e
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
curl -sL -o "$work/c2.zip" https://github.com/meshtastic/ESP32_Codec2/archive/633326c78ac251c059ab3a8c430fcdf25b41672f.zip
unzip -q "$work/c2.zip" -d "$work"
S=$(echo "$work"/ESP32_Codec2-*/src)
emcc -O3 -I"$S" "$here/wrap.c" "$S"/*.c -o "$work/codec2.js" \
  -sSINGLE_FILE=1 -sMODULARIZE=1 -sEXPORT_NAME=Codec2Module -sENVIRONMENT=web,node \
  -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=262144 \
  -sEXPORTED_FUNCTIONS=_malloc,_free -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAP16
python3 - "$here/voice-test.template.html" "$work/codec2.js" "$here/../../web/voice-test.html" <<'PY'
import sys
page = open(sys.argv[1]).read(); js = open(sys.argv[2]).read()
open(sys.argv[3], 'w').write(page.replace('/*CODEC2_JS*/', js))
PY
echo "wrote web/voice-test.html"
