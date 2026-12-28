#!/usr/bin/env bash
# Log every connected board's terminal to its own file, with timestamps, and ask
# each board for `who` and `status` every few minutes (Linux / Raspberry Pi). The
# Linux twin of log_all.ps1. Leave it running during a bench or field test.
#
#   ./log_all.sh                      all boards found, who/status every 5 min
#   ./log_all.sh -e 2                 ask every 2 minutes (0 = never ask)
#   ./log_all.sh -p /dev/ttyUSB0 -p /dev/ttyUSB2    only these boards
#   ./log_all.sh -a "who,status,gps"  what to ask
#   ./log_all.sh -t 10                also `timing csv` every 10 minutes (24 h / 72 h
#                                     timing runs: tools/timing_report.py, docs/timing.md)
#
# Files: logs/<date>_<time>/<board>.log, one per board, named after the USB socket
# (its /dev/serial/by-path name, so a board keeps its file when it comes back as a
# different ttyUSB), plus all.log with every board's lines in time order, each tagged
# with its port and call sign. Lines starting with * or ! also show on screen.
#
# Boards that lose power are picked up again when they come back (power-cycle and
# cold-start tests): the log notes when each port went and came back, then asks the
# board for `status`. Boards plugged in later are added too. The board fhbridge uses is
# left out while the bridge runs (the bridge logs it). Opening a port doesn't reset the
# board. Each command goes after a Ctrl-C, which takes a board out of text mode, so a
# board left in text mode never sends the commands to the net as messages. Ctrl+C stops it. Needs python3-serial and the dialout group (docs/linux.md).
cd "$(dirname "$0")" || exit 1
exec python3 - "$@" <<'PY'
import argparse, datetime, glob, os, re, subprocess, sys, time
try:
    import serial
    import serial.tools.list_ports
except ImportError:
    sys.exit("python3-serial missing: sudo apt install python3-serial")

CHIPS = ("10c4:ea60", "1a86:55d4", "1a86:7523")   # CP210x, CH9102, CH340
NATIVE = ("303a", "2886", "239a")                 # Espressif, Seeed (XIAO), Adafruit (RAK4631) native USB

ap = argparse.ArgumentParser(prog="log_all.sh", description="Log every board's terminal.")
ap.add_argument("-e", "--every-min", type=float, default=5, help="ask every N minutes (0 = never)")
ap.add_argument("-p", "--ports", action="append", default=[], help="only these port(s), comma separated or repeated")
ap.add_argument("-a", "--ask", default="who,status", help="commands to ask, comma separated")
ap.add_argument("-t", "--timing-min", type=float, default=0, help="also ask `timing csv` every N minutes (0 = never)")
ap.add_argument("-d", "--dir", default="logs", help="parent folder for the logs (default logs/)")
a = ap.parse_args()
ASK = [c.strip() for c in a.ask.split(",") if c.strip()]

def by_path():
    """real tty path -> its /dev/serial/by-path name (stable per USB socket)."""
    out = {}
    for p in sorted(glob.glob("/dev/serial/by-path/*")):
        out.setdefault(os.path.realpath(p), p)
    return out

def key_of(dev, paths):
    """Stable name for a board: its USB socket, else its tty name."""
    bp = paths.get(os.path.realpath(dev))
    if bp:
        m = re.search(r"usb(?:v\d)?-(\d+:[\d.]+)", os.path.basename(bp))
        tag = m.group(1).replace(":", "-") if m else os.path.basename(bp)
        return "usb-" + tag, bp
    return os.path.basename(dev), dev

def bridge_ports():
    if subprocess.run(["systemctl", "is-active", "--quiet", "fhbridge"], capture_output=True).returncode:
        return set()
    try:
        conf = open("/etc/fhbridge.conf", encoding="utf-8").read()
    except OSError:
        return set()
    return {os.path.realpath(p) for p in re.findall(r"/dev/[\w./:+@-]+", conf) if os.path.exists(p)}

GIVEN = [p for arg in a.ports for p in arg.split(",") if p]
WANT_KEYS = None   # -p boards: their stable names, from the first scan, followed after that

def open_elsewhere(dev):
    """Another process has this tty open (as far as /proc lets us see)."""
    real, me = os.path.realpath(dev), str(os.getpid())
    for fd in glob.glob("/proc/[0-9]*/fd/*"):
        if fd.split("/")[2] == me:
            continue
        try:
            if os.readlink(fd) == real:
                return True
        except OSError:
            pass
    return False

def scan():
    """[(key, tty, stable name)] of the boards present now."""
    global WANT_KEYS
    paths = by_path()
    out = []
    if GIVEN:
        devs = [p.device for p in serial.tools.list_ports.comports()] + [p for p in GIVEN if os.path.exists(p)]
        for dev in dict.fromkeys(devs):
            k, stable = key_of(dev, paths)
            if WANT_KEYS is None:
                if not any(os.path.realpath(g) == os.path.realpath(dev) or g == stable for g in GIVEN):
                    continue
            elif k not in WANT_KEYS:
                continue
            out.append((k, dev, stable))
        if WANT_KEYS is None:
            WANT_KEYS = {k for k, _, _ in out}
    else:
        for p in serial.tools.list_ports.comports():
            if p.vid is None or not ("%04x:%04x" % (p.vid, p.pid) in CHIPS or "%04x" % p.vid in NATIVE):
                continue
            k, stable = key_of(p.device, paths)
            out.append((k, p.device, stable))
    seen, uniq = {}, []
    for k, dev, stable in sorted(out):
        if k in seen and seen[k] != stable:   # same socket name on two USB controllers
            k = os.path.basename(stable)
        if k not in seen:
            seen[k] = stable
            uniq.append((k, dev, stable))
    return uniq

stamp = datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S")
LOGDIR = os.path.join(a.dir, stamp)
os.makedirs(LOGDIR, exist_ok=True)
ALL = open(os.path.join(LOGDIR, "all.log"), "a", encoding="utf-8", buffering=1)

def clean(raw):
    """One line of a board's output, without carriage returns and other control characters
    (in a terminal a stray CR hides the timestamp and board name in front of it)."""
    return re.sub(r"[\x00-\x08\x0a-\x1f\x7f]", "", raw.decode("utf-8", "replace")).rstrip()

class Board:
    def __init__(self, key, stable):
        self.key, self.stable = key, stable
        self.dev, self.ser, self.buf, self.call = "", None, b"", "?"
        self.f = open(os.path.join(LOGDIR, key + ".log"), "a", encoding="utf-8", buffering=1)
        self.ask_at = 0          # ask for status this soon after (re)opening
        self.note = ""           # last open failure, to log it once

    def line(self, text, show=False):
        ts = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S.%f")[:-3]
        m = re.search(r"net \S+, (\S+) \(ID", text) or re.search(r"Net role:.*call (\S+)", text)
        if m:
            self.call = m.group(1)
        if "Back to command mode" in text:
            text += "   [was in text mode; log_all left it with Ctrl-C before asking]"
            show = True
        self.f.write("%s  %s\n" % (ts, text))
        ALL.write("%s  %-12s %-9s %s\n" % (ts, self.key, self.call, text))
        if show or re.match(r"(?:>\s*)?\s*[*!]", text):
            print("%s %-12s %-9s %s" % (ts[11:], self.key, self.call, text), flush=True)

    def open(self, dev):
        try:
            # pyserial's default leaves DTR and RTS both on: no reset pulse on the ESP32.
            s = serial.Serial(dev, 115200, timeout=0, exclusive=True)
        except (serial.SerialException, OSError) as e:
            msg = str(e)
            if os.path.exists(dev) and not os.access(dev, os.R_OK | os.W_OK):
                msg = "no permission (sudo usermod -aG dialout $USER, then log out and back in)"
            elif re.search(r"busy|lock|resource temporarily", msg, re.I):
                msg = "busy (a terminal or the bridge has it)"
            if msg != self.note:
                self.line("*** can't open %s: %s" % (dev, msg), show=True)
                self.note = msg
            return False
        first = self.dev == ""
        self.dev, self.ser, self.buf, self.note = dev, s, b"", ""
        self.line("*** %s %s (%s)" % ("logging" if first else "port back:", dev, self.stable), show=True)
        self.ask_at = time.time() + (1 if first else 6)   # a board that just powered up is still booting
        return True

    def lost(self, why):
        try:
            self.ser.close()
        except Exception:
            pass
        self.ser = None
        self.buf = b""
        self.line("*** port gone (%s): board unplugged, lost power or reset" % why, show=True)

    def send(self, cmd):
        if not self.ser:
            return
        try:
            # Ctrl-C first: it leaves text mode and clears any half-typed line, and never
            # transmits. Without it, a board left in text mode (by the phone page, say)
            # would send the command to the whole net as a text message.
            self.ser.write(b"\x03" + (cmd + "\r").encode())
            self.line("<<< " + cmd)
        except (serial.SerialException, OSError) as e:
            self.lost(e)

    def poll(self):
        if not self.ser:
            return
        try:
            chunk = self.ser.read(4096)
        except (serial.SerialException, OSError) as e:
            self.lost(e)
            return
        if not chunk:
            return
        self.buf += chunk
        while b"\n" in self.buf:
            raw, self.buf = self.buf.split(b"\n", 1)
            self.line(clean(raw))

boards = {}      # key -> Board
said_bridge = set()
print("Logging to %s  (Ctrl+C stops)" % LOGDIR, flush=True)
next_ask = time.time() + 2
next_timing = time.time() + 30
next_scan = 0
try:
    while True:
        now = time.time()
        if now >= next_scan:
            next_scan = now + 1.0
            held = bridge_ports()
            for key, dev, stable in scan():
                if os.path.realpath(dev) in held:
                    if key not in said_bridge:
                        print("Leaving out %s (%s): fhbridge uses it" % (dev, stable), flush=True)
                        said_bridge.add(key)
                    continue
                b = boards.get(key)
                if b is None:
                    b = boards[key] = Board(key, stable)
                if b.ser is None:
                    if open_elsewhere(dev):
                        if b.note != "elsewhere":
                            b.line("*** %s is open in another program (terminal or bridge): waiting for it" % dev, show=True)
                            b.note = "elsewhere"
                        continue
                    b.open(dev)
            if not boards and now > 5 and not getattr(sys, "_warned", False):
                print("No boards found yet: plug them in, or name ports with -p. Still watching.", flush=True)
                sys._warned = True
        for b in boards.values():
            b.poll()
            if b.ser and b.ask_at and now >= b.ask_at:
                b.ask_at = 0
                b.send("status")
        if a.every_min > 0 and ASK and now >= next_ask:
            for c in ASK:
                for b in boards.values():
                    b.send(c)
                end = time.time() + 0.7
                while time.time() < end:          # keep reading while the replies come
                    for b in boards.values():
                        b.poll()
                    time.sleep(0.02)
            next_ask = time.time() + a.every_min * 60
        if a.timing_min > 0 and now >= next_timing:
            for b in boards.values():
                b.send("timing csv")
            next_timing = time.time() + a.timing_min * 60
        time.sleep(0.02)
except KeyboardInterrupt:
    pass
finally:
    for b in boards.values():
        if b.ser:
            try:
                b.ser.close()
            except Exception:
                pass
    print("\nLogs in %s" % LOGDIR)
PY
