#!/usr/bin/env bash
# Send terminal commands to every connected board and show each reply (Linux /
# Raspberry Pi). The Linux twin of send_all.ps1.
#
#   ./send_all.sh set netmode managed           all boards found
#   ./send_all.sh -p /dev/ttyUSB0,/dev/ttyUSB2 status    only these ports
#   ./send_all.sh -f net.txt                    every line of a text file, in order
#   ./send_all.sh -w 3000 scan                  wait 3 s for each reply (default 1.5 s)
#
# With -f, each line is one terminal command. Blank lines and anything after a #
# are skipped. A line that is only a frequency or a range (927.5 or 903.0-903.6)
# is sent as "set block <line>", so a plain list of frequencies works as a
# blocklist file.
#
# Boards are found by USB chip: CP210x / CH9102 / CH340 (Heltec, LilyGO, T-Beam)
# and the ESP32-S3's own USB (XIAO). The board fhbridge uses is skipped while the
# bridge runs, unless you name its port with -p (then stop the bridge first:
# sudo systemctl stop fhbridge). Opening a port doesn't reset the board.
# Needs python3-serial and the dialout group (see docs/linux.md).
exec python3 - "$@" <<'PY'
import argparse, glob, os, re, subprocess, sys, time
try:
    import serial
    import serial.tools.list_ports
except ImportError:
    sys.exit("python3-serial missing: sudo apt install python3-serial")

CHIPS = ("10c4:ea60", "1a86:55d4", "1a86:7523")   # CP210x, CH9102, CH340
NATIVE = ("303a", "2886")                         # Espressif, Seeed (XIAO native USB)

ap = argparse.ArgumentParser(prog="send_all.sh", description="Send terminal commands to every board.")
ap.add_argument("-p", "--ports", action="append", default=[], help="port(s), comma separated or repeated")
ap.add_argument("-f", "--file", help="text file, one command (or block frequency) per line")
ap.add_argument("-w", "--wait-ms", type=int, default=1500, help="how long to collect each reply")
ap.add_argument("command", nargs=argparse.REMAINDER)
a = ap.parse_args()

lines = []
if a.file:
    try:
        text = open(a.file, encoding="utf-8").read()
    except OSError as e:
        sys.exit("Can't read %s: %s" % (a.file, e))
    for l in text.splitlines():
        t = re.sub(r"#.*$", "", l).strip()
        if not t:
            continue
        if re.fullmatch(r"[0-9]+(\.[0-9]+)?(\s*-\s*[0-9]+(\.[0-9]+)?)?", t):
            t = "set block " + re.sub(r"\s", "", t)
        lines.append(t)
    if not lines:
        sys.exit("No commands in %s" % a.file)
elif " ".join(a.command).strip():
    lines = [" ".join(a.command).strip()]
if not lines:
    ap.print_usage()
    sys.exit("Usage: ./send_all.sh <command>    or    ./send_all.sh -f <file>")

def bridge_ports():
    """Ports the running Pi bridge uses (from /etc/fhbridge.conf), as real paths."""
    if subprocess.run(["systemctl", "is-active", "--quiet", "fhbridge"], capture_output=True).returncode:
        return set()
    try:
        conf = open("/etc/fhbridge.conf", encoding="utf-8").read()
    except OSError:
        return set()
    return {os.path.realpath(p) for p in re.findall(r"/dev/[\w./:+@-]+", conf) if os.path.exists(p)}

ports = [p for arg in a.ports for p in arg.split(",") if p]
held = bridge_ports()
if not ports:
    for p in serial.tools.list_ports.comports():
        if p.vid is None:
            continue
        vp = "%04x:%04x" % (p.vid, p.pid)
        if vp in CHIPS or vp[:4] in NATIVE:
            ports.append(p.device)
    ports.sort(key=lambda d: (re.sub(r"\d+$", "", d), int(re.search(r"(\d*)$", d).group(1) or 0)))
    def open_elsewhere(dev):
        real, me = os.path.realpath(dev), str(os.getpid())
        for fd in glob.glob("/proc/[0-9]*/fd/*"):
            try:
                if fd.split("/")[2] != me and os.readlink(fd) == real:
                    return True
            except OSError:
                pass
        return False
    skipped = [p for p in ports if os.path.realpath(p) in held or open_elsewhere(p)]
    ports = [p for p in ports if p not in skipped]
    for p in skipped:
        print("Skipping %s: another program has it open (fhbridge or a terminal); close it, or stop "
              "the bridge, and name the port with -p to include it" % p)
    if not ports:
        print("No boards found. Serial ports present:")
        for p in sorted(glob.glob("/dev/ttyUSB*") + glob.glob("/dev/ttyACM*")):
            print("  " + p)
        sys.exit("Run again with -p /dev/ttyUSBn to pick them yourself.")

what = ("%d commands from %s" % (len(lines), a.file)) if a.file else lines[0]
print("Sending '%s' to: %s" % (what, ", ".join(ports)))

def read_for(s, ms):
    buf, end = b"", time.time() + ms / 1000.0
    while time.time() < end:
        buf += s.read(4096)
    return buf.decode("utf-8", "replace")

def access_hint(port):
    if os.path.exists(port) and not os.access(port, os.R_OK | os.W_OK):
        return (" (no permission: sudo usermod -aG dialout $USER, then log out and back in;"
                " if you did that already, log out and back in)")
    return ""

ok, failed = [], []
for port in ports:
    print("\n=== %s ===" % port)
    try:
        # pyserial's default leaves DTR and RTS both on, which holds the ESP32's
        # auto-reset circuit still: the board keeps running. exclusive: refuse a port
        # another program (a terminal, the bridge) has locked.
        s = serial.Serial(port, 115200, timeout=0.02, exclusive=True)
    except (serial.SerialException, OSError) as e:
        msg = str(e)
        hint = access_hint(port) or (" (busy: close screen/minicom/pio device monitor, or stop fhbridge)"
                                     if re.search(r"busy|lock|resource temporarily", msg, re.I) else "")
        print("  can't open %s: %s%s" % (port, msg, hint))
        failed.append(port)
        continue
    try:
        s.reset_input_buffer()
        # A board left in text mode (by the phone page, say) would send each command to
        # the whole net as a text message. Ctrl-C leaves text mode and clears any
        # half-typed line, and never transmits, so every command goes after one.
        s.write(b"\x03")
        if "Back to command mode" in read_for(s, 400):
            print("  (was in text mode: left it)")
        for cmd in lines:
            if len(lines) > 1:
                print("  > " + cmd)
            s.write(b"\x03" + (cmd + "\r").encode())
            text = re.sub(r"[\x00-\x08\x0b-\x1f\x7f]", "", read_for(s, a.wait_ms))
            reply = [re.sub(r"^(text)?> ?", "", l) for l in text.split("\n")]
            reply = [l.rstrip() for l in reply if l.strip() and l.strip() not in (">", cmd)]
            print("\n".join("  " + l for l in reply) if reply else "  (no reply)")
        ok.append(port)
    except (serial.SerialException, OSError) as e:
        print("  lost %s: %s" % (port, e))
        failed.append(port)
    finally:
        s.close()

print()
if ok:
    print("Sent:   " + ", ".join(ok))
if failed:
    print("Failed: " + ", ".join(failed))
    sys.exit(1)
PY
