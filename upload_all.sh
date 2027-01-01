#!/usr/bin/env bash
# Build the firmware and flash every connected board, on Linux (a Raspberry Pi with
# the boards on its USB hub, for example). The Linux twin of upload_all.ps1.
#
#   ./upload_all.sh                       every board found, each with its build
#   ./upload_all.sh -e lora32_v21         build for USB-serial boards (default heltec_v3)
#   ./upload_all.sh -x xiao_s3_wio        build for native-USB XIAO boards (default xiao_s3_wio_voice)
#   ./upload_all.sh -r rak3401_1w         build for RAK WisBlock boards (default rak4631)
#   ./upload_all.sh -p /dev/ttyUSB0 -p /dev/ttyUSB2    only these ports
#   ./upload_all.sh -1                    flash one board at a time instead of all at once
#
# Boards are found by USB chip: CP210x / CH9102 / CH340 (Heltec, LilyGO, T-Beam) get -e,
# the ESP32-S3's own USB (XIAO) gets -x, a RAK WisBlock (nRF52840) gets -r. boards.txt next to this script overrides that:
# one "<port> <env>" per line, the port as /dev/ttyUSBn or its /dev/serial/by-id/ name.
#
# If fhbridge.service is running it is stopped for the flash (it holds one of the ports)
# and started again at the end, even if something fails. PlatformIO is installed into
# ~/.platformio the first time if it isn't there. Needs: python3, curl, membership of
# the dialout group (sudo usermod -aG dialout $USER, then log out and in).

set -u
cd "$(dirname "$0")" || exit 1

ENV=heltec_v3
XIAO_ENV=xiao_s3_wio_voice
RAK_ENV=rak4631
PORTS=()
PARALLEL=1
while getopts "e:x:r:p:1h" o; do
  case $o in
    e) ENV=$OPTARG ;;
    x) XIAO_ENV=$OPTARG ;;
    r) RAK_ENV=$OPTARG ;;
    p) PORTS+=("$OPTARG") ;;
    1) PARALLEL=0 ;;
    *) sed -n '2,20p' "$0"; exit 1 ;;
  esac
done

# ---- PlatformIO ----
PIO=$(command -v pio || true)
[ -z "$PIO" ] && [ -x "$HOME/.platformio/penv/bin/pio" ] && PIO=$HOME/.platformio/penv/bin/pio
if [ -z "$PIO" ]; then
  echo "PlatformIO not found: installing it into ~/.platformio (one time, a few minutes) ..."
  tmp=$(mktemp -d)
  curl -fsSL -o "$tmp/get-platformio.py" \
    https://raw.githubusercontent.com/platformio/platformio-core-installer/master/get-platformio.py &&
    python3 "$tmp/get-platformio.py" || { echo "PlatformIO install failed."; exit 1; }
  rm -rf "$tmp"
  PIO=$HOME/.platformio/penv/bin/pio
fi

# ---- Find the boards ----
declare -A MAP
if [ -f boards.txt ]; then
  while read -r port env _; do
    port=${port%%#*}
    [ -z "$port" ] || [ -z "${env:-}" ] && continue
    MAP[$(readlink -f "$port" 2>/dev/null || echo "$port")]=$env
  done < <(sed 's/#.*//' boards.txt)
fi

chip_of() {  # vendor:product of a tty, lower case
  udevadm info -q property -n "$1" 2>/dev/null |
    awk -F= '/^ID_VENDOR_ID=/{v=$2} /^ID_MODEL_ID=/{m=$2} END{print tolower(v ":" m)}'
}

if [ ${#PORTS[@]} -eq 0 ]; then
  for dev in /dev/ttyUSB* /dev/ttyACM*; do
    [ -e "$dev" ] || continue
    case $(chip_of "$dev") in
      10c4:ea60|1a86:55d4|1a86:7523|303a:*|239a:*) PORTS+=("$dev") ;;
      *) [ -n "${MAP[$dev]:-}" ] && PORTS+=("$dev") ;;
    esac
  done
fi
if [ ${#PORTS[@]} -eq 0 ]; then
  echo "No boards found. Serial ports present:"
  ls -l /dev/serial/by-id/ 2>/dev/null || ls /dev/ttyUSB* /dev/ttyACM* 2>/dev/null
  echo "Run again with -p /dev/ttyUSBn, or list them in boards.txt."
  exit 1
fi

declare -A ENV_OF
echo "Boards:"
for p in "${PORTS[@]}"; do
  real=$(readlink -f "$p")
  if [ -n "${MAP[$real]:-}" ]; then e=${MAP[$real]}
  elif [[ $(chip_of "$real") == 303a:* ]]; then e=$XIAO_ENV
  elif [[ $(chip_of "$real") == 239a:* ]]; then e=$RAK_ENV
  else e=$ENV; fi
  ENV_OF[$real]=$e
  printf "  %-14s %s\n" "$real" "$e"
done
if ! id -nG | grep -qw dialout && [ "$(id -u)" != 0 ]; then
  echo "Note: you're not in the dialout group, so the ports may refuse access:"
  echo "  sudo usermod -aG dialout $USER   (then log out and back in)"
fi

# ---- Stop the bridge while flashing ----
BRIDGE_STOPPED=0
restart_bridge() {
  if [ $BRIDGE_STOPPED = 1 ]; then
    echo "Starting fhbridge again ..."
    sudo systemctl start fhbridge
    BRIDGE_STOPPED=0
  fi
}
trap restart_bridge EXIT
trap 'restart_bridge; exit 130' INT TERM
if systemctl is-active --quiet fhbridge 2>/dev/null; then
  echo "Stopping fhbridge for the flash (started again at the end) ..."
  sudo systemctl stop fhbridge && BRIDGE_STOPPED=1
fi

# ---- Build each env once ----
# A build that fails leaves out only the boards that need it; the rest are still flashed.
# The Pi (ARM Linux): PlatformIO's nRF52 platform asks for a GCC ARM toolchain that has no
# ARM Linux package, so RAK builds take a newer one there (platformio.ini, nrf52_base).
case $(uname -m) in
  aarch64|arm64|armv7l|armv6l)
    export FHTDMA_NRF52_TOOLCHAIN=${FHTDMA_NRF52_TOOLCHAIN:-platformio/toolchain-gccarmnoneeabi@~1.90301.0} ;;
esac
BAD_ENVS=()
for e in $(printf "%s\n" "${ENV_OF[@]}" | sort -u); do
  echo; echo "Building $e ..."
  "$PIO" run -e "$e" || { echo "Build $e failed: its boards are left out, the rest are flashed."; BAD_ENVS+=("$e"); }
done
SKIPPED=()
for p in "${!ENV_OF[@]}"; do
  for e in ${BAD_ENVS[@]+"${BAD_ENVS[@]}"}; do
    if [ "${ENV_OF[$p]}" = "$e" ]; then SKIPPED+=("$p (${ENV_OF[$p]})"); unset "ENV_OF[$p]"; break; fi
  done
done

# ---- Flash (nobuild: parallel uploads don't race on the build folder) ----
LOGS=.pio/upload_logs
mkdir -p "$LOGS"
OK=(); FAILED=()
flash() {  # port -> log file; exit code of the upload
  "$PIO" run -e "${ENV_OF[$1]}" -t nobuild -t upload --upload-port "$1" > "$LOGS/$(basename "$1").log" 2>&1
}
if [ ${#ENV_OF[@]} -eq 0 ]; then
  echo; echo "Nothing to flash."
elif [ $PARALLEL = 1 ]; then
  echo; echo "Flashing ${#ENV_OF[@]} boards at once (logs in $LOGS) ..."
  declare -A PID
  for p in "${!ENV_OF[@]}"; do flash "$p" & PID[$p]=$!; done
  for p in "${!PID[@]}"; do
    if wait "${PID[$p]}"; then OK+=("$p"); echo "  $p done"
    else FAILED+=("$p"); echo "  $p FAILED, end of its log:"; tail -n 8 "$LOGS/$(basename "$p").log" | sed 's/^/      /'; fi
  done
else
  for p in "${!ENV_OF[@]}"; do
    echo; echo "=== Uploading ${ENV_OF[$p]} to $p ==="
    if flash "$p"; then OK+=("$p"); echo "  done"
    else FAILED+=("$p"); tail -n 8 "$LOGS/$(basename "$p").log"; fi
  done
fi

echo
[ ${#OK[@]} -gt 0 ] && echo "Uploaded:  ${OK[*]}"
RC=0
if [ ${#FAILED[@]} -gt 0 ]; then
  echo "Failed:    ${FAILED[*]}"
  echo "For a failed port: run again with -p <port> -1, or hold PRG/BOOT while the upload starts."
  RC=1
fi
if [ ${#SKIPPED[@]} -gt 0 ]; then
  echo "NOT FLASHED, their build failed (${BAD_ENVS[*]}); they still run their old firmware:"
  printf "  %s\n" "${SKIPPED[@]}"
  echo "The build's errors are above. Once it builds, flash just those with -p <port>."
  case " ${BAD_ENVS[*]} " in *" rak"*)
    [ -n "${FHTDMA_NRF52_TOOLCHAIN:-}" ] && echo "RAK boards: if the build can't run on this Pi, flash them from a PC (docs/linux.md)." ;;
  esac
  RC=1
fi
[ $RC = 0 ] || exit $RC
echo "Open a terminal with:  $PIO device monitor -p /dev/ttyUSBn -b 115200"
