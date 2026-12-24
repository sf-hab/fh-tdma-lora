#!/usr/bin/env bash
# List every board on this computer's USB serial ports (Linux / Raspberry Pi):
# port, stable by-path / by-id name, node call, net, firmware and bridge mode.
# Ports that don't answer are flagged. Needs python3-serial.
#   ./boards.sh            all /dev/ttyUSB* and /dev/ttyACM*
#   ./boards.sh /dev/ttyUSB3
if systemctl is-active --quiet fhbridge 2>/dev/null; then
  echo "fhbridge is running and holds its board's port; stop it for a clean list: sudo systemctl stop fhbridge"
fi
exec python3 - "$@" <<'PY'
import glob, os, re, sys, time
try:
    import serial
except ImportError:
    sys.exit("python3-serial missing: sudo apt install python3-serial")

def links(d):
    out = {}
    for p in glob.glob(d + "/*"):
        out.setdefault(os.path.realpath(p), p)
    return out

by_path, by_id = links("/dev/serial/by-path"), links("/dev/serial/by-id")
ports = sys.argv[1:] or sorted(glob.glob("/dev/ttyUSB*") + glob.glob("/dev/ttyACM*"),
                               key=lambda p: (p[:-1].rstrip("0123456789"), int(re.sub(r"\D", "", p) or 0)))
if not ports:
    sys.exit("No /dev/ttyUSB* or /dev/ttyACM* ports. Check the hub, then: dmesg | tail -30")

def ask(port):
    # Open the way fhbridge does (pyserial's default: DTR and RTS both on). On
    # the boards' auto-reset circuit, both on or both off leaves the ESP32
    # running; clearing one before the other pulses reset (and the board then
    # misses the first command while it boots).
    s = serial.Serial(port, 115200, timeout=0.2, exclusive=True)
    try:
        buf, end, next_ask = b"", time.time() + 8, 0
        while time.time() < end:
            if time.time() >= next_ask:          # ask, and again every 2.5 s (board may be booting)
                # Ctrl-C first: it leaves text mode and clears any half-typed line, and
                # never transmits. A board left in text mode (by the phone page, say)
                # would otherwise send "status" to the whole net as a text message.
                s.write(b"\x03status\r\n")
                next_ask = time.time() + 2.5
            buf += s.read(4096)
            if b"Firmware:" in buf:
                t0 = time.time()                 # let the rest of status arrive
                while time.time() - t0 < 1.0:
                    buf += s.read(4096)
                break
        return buf.decode("utf-8", "replace")
    finally:
        s.close()

def grab(rx, text, default="?"):
    m = re.search(rx, text)
    return m.group(1) if m else default

bad = 0
for p in ports:
    name = by_path.get(os.path.realpath(p)) or by_id.get(os.path.realpath(p)) or ""
    try:
        t = ask(p)
    except serial.SerialException as e:
        busy = "busy" in str(e).lower() or "lock" in str(e).lower()
        print(f"{p:14} {'IN USE (fhbridge or a terminal has it)' if busy else 'CANNOT OPEN: ' + str(e)}")
        if name: print(f"{'':14} {name}")
        bad += not busy
        continue
    if "Firmware:" not in t:
        raw = re.sub(r"[^ -~]+", " ", t).strip()
        if not raw:
            print(f"{p:14} ** NO ANSWER ** (nothing at all in 8 s: board hung or unpowered; unplug/replug it, check dmesg)")
        else:
            print(f"{p:14} ** NO STATUS ** (got {len(t)} bytes but no status reply): {raw[:120]}")
        if name: print(f"{'':14} {name}")
        bad += 1
        continue
    fw = grab(r"Firmware:\s*(\S+)", t)
    net = grab(r"Net call:\s*(\S+)", t)
    call = grab(r"Net role:.*call (\S+)", t, grab(r"Node ID:.*call (\S+)", t))
    role = grab(r"Net role:\s*([^,]+)", t)
    bridge = "on" if re.search(r"Bridge:\s*on", t) else "off"
    was_text = "  (was in text mode: left it)" if "Back to command mode" in t else ""
    print(f"{p:14} {call:10} net {net:8} fw {fw:8} {role:10} bridge {bridge}{was_text}")
    if name: print(f"{'':14} {name}")
sys.exit(1 if bad else 0)
PY
