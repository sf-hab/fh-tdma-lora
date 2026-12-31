#!/usr/bin/env python3
"""Slot timing report from long logged runs (24 h, 72 h).

Reads the $TM lines that boards print for `timing csv` (log_all.sh -t / log_all.ps1
-TimingMin) and prints, per board and per board type, the distributions and worst
cases over the run: sync error, slot start and TX start delay, TX latency, where
packets heard from the net sit in the slot, late transmissions, missed slots and
guard violations. See docs/timing.md for what each figure means and the budget it
is measured against.

  python3 tools/timing_report.py logs/2026-12-28_090000
  python3 tools/timing_report.py logs/run1 logs/pc_run1 --hours 24
  python3 tools/timing_report.py logs/run1 --md report.md --series series.csv

A folder is read through its all.log (or every *.log in it when there is no all.log).
Logs from the Pi and from a PC can be given together. A board that reboots during
the run is counted from its reboot on (its counters start again at zero), and the
reboot is listed. Windows: py tools\\timing_report.py logs\\<folder>
"""
import argparse
import csv
import datetime
import glob
import os
import re
import sys

EDGES = [0, 10, 20, 50, 100, 200, 500, 1000, 1500, 2000, 2500, 5000, 10000]
HALF = len(EDGES)
BINS = 2 * HALF
HISTS = ["syncpps", "syncbcn", "wake", "retune", "txstart", "txlat", "rxarr"]
MARGINS = ["txtail", "rxlead", "rxtail"]
FIXED = ["fw", "env", "cpu", "name", "uptime", "src", "quality", "txlatnow", "slots", "txok", "txlate", "overrun",
         "retunefail", "skipped", "outliers", "steps"]
JUMPY = ("wake", "txstart", "rxarr")  # figures in network time: a time jump lands in their sum
JUMP_US = 1000000  # a reading over 1 s is a jump of network time, not slot timing
TS_RE = re.compile(r"^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d(?:\.\d+)?)\s")


def parse_tm(text):
    i = text.find("$TM,")
    if i < 0:
        return None
    parts = text[i:].strip().split(",")
    if len(parts) < 2 or parts[1] != "1" or len(parts) < 2 + len(FIXED):
        return None
    rec = dict(zip(FIXED, parts[2:2 + len(FIXED)]))
    for k in FIXED[4:]:
        if k not in ("src", "quality"):
            try:
                rec[k] = int(rec[k])
            except ValueError:
                return None
    rec["h"], rec["m"] = {}, {}
    for p in parts[2 + len(FIXED):]:
        f = p.split(":")
        try:
            if f[0] == "H" and len(f) == 8:
                bins = [int(x) for x in f[7].split(".")]
                if len(bins) != BINS:
                    return None
                rec["h"][f[1]] = dict(n=int(f[2]), sum=int(f[3]), min=int(f[4]), max=int(f[5]), iv=int(f[6]), bins=bins)
            elif f[0] == "M" and len(f) == 7:
                rec["m"][f[1]] = dict(n=int(f[2]), min=int(f[3]), iv=None if f[4] == "-" else int(f[4]),
                                      below0=int(f[5]), halfg=int(f[6]))
        except ValueError:
            return None
    if set(rec["h"]) != set(HISTS) or set(rec["m"]) != set(MARGINS):
        return None
    return rec


def read_inputs(paths):
    files = []
    for p in paths:
        if os.path.isdir(p):
            a = os.path.join(p, "all.log")
            files += [a] if os.path.exists(a) else sorted(glob.glob(os.path.join(p, "*.log")))
        else:
            files.append(p)
    out = []  # (time, rec)
    for f in files:
        with open(f, encoding="utf-8", errors="replace") as fh:
            for line in fh:
                if "$TM," not in line:
                    continue
                m = TS_RE.match(line)
                rec = parse_tm(line)
                if not m or not rec:
                    continue
                ts = datetime.datetime.fromisoformat(m.group(1))
                out.append((ts, rec))
    out.sort(key=lambda x: x[0])
    return out


class Acc:
    """Sums over a run for one board (or one board type)."""

    def __init__(self):
        self.h = {k: dict(n=0, sum=0, bins=[0] * BINS, maxabs=None, min=None, max=None) for k in HISTS}
        self.m = {k: dict(n=0, min=None, below0=0, halfg=0) for k in MARGINS}
        self.c = dict(slots=0, txok=0, txlate=0, overrun=0, retunefail=0, skipped=0, outliers=0, steps=0)
        self.hours = 0.0
        self.reboots = []
        self.jumps = 0  # interval worst values left out: network time jumped (older firmware)
        self.envs, self.names, self.fws, self.srcs = set(), set(), set(), {}

    def add_delta(self, cur, prev, interval_h):
        """prev None: counters since boot (first record after a reboot)."""
        self.hours += interval_h
        self.envs.add(cur["env"])
        self.names.add(cur["name"])
        self.fws.add(cur["fw"])
        self.srcs[cur["src"]] = self.srcs.get(cur["src"], 0) + 1
        for k in self.c:
            self.c[k] += cur[k] - (prev[k] if prev else 0)
        for k in HISTS:
            a, h = self.h[k], cur["h"][k]
            p = prev["h"][k] if prev else None
            dn = h["n"] - (p["n"] if p else 0)
            a["n"] += dn
            a["sum"] += h["sum"] - (p["sum"] if p else 0)
            for b in range(BINS):
                a["bins"][b] += h["bins"][b] - (p["bins"][b] if p else 0)
            if dn > 0:
                # Interval max covers exactly this interval; since boot, min/max too.
                mx = h["iv"] if p else max(h["iv"], abs(h["min"]), abs(h["max"]))
                if mx > JUMP_US:  # older firmware: a reading across a jump of network time
                    self.jumps += 1
                    mx = None
                if mx is not None:
                    a["maxabs"] = mx if a["maxabs"] is None else max(a["maxabs"], mx)
                if not p:
                    a["min"] = h["min"] if a["min"] is None else min(a["min"], h["min"])
                    a["max"] = h["max"] if a["max"] is None else max(a["max"], h["max"])
        for k in MARGINS:
            a, m = self.m[k], cur["m"][k]
            p = prev["m"][k] if prev else None
            dn = m["n"] - (p["n"] if p else 0)
            a["n"] += dn
            a["below0"] += m["below0"] - (p["below0"] if p else 0)
            a["halfg"] += m["halfg"] - (p["halfg"] if p else 0)
            if dn > 0:
                v = m["iv"] if p else (m["min"] if m["iv"] is None else min(m["min"], m["iv"]))
                if v is not None and v < -JUMP_US:  # across a jump of network time
                    self.jumps += 1
                    v = None
                if v is not None:
                    a["min"] = v if a["min"] is None else min(a["min"], v)

    def merge(self, o):
        self.hours += o.hours
        self.reboots += o.reboots
        self.jumps += o.jumps
        self.envs |= o.envs
        self.names |= o.names
        self.fws |= o.fws
        for k, v in o.srcs.items():
            self.srcs[k] = self.srcs.get(k, 0) + v
        for k in self.c:
            self.c[k] += o.c[k]
        for k in HISTS:
            a, b = self.h[k], o.h[k]
            a["n"] += b["n"]
            a["sum"] += b["sum"]
            a["bins"] = [x + y for x, y in zip(a["bins"], b["bins"])]
            for f, fn in (("maxabs", max), ("min", min), ("max", max)):
                if b[f] is not None:
                    a[f] = b[f] if a[f] is None else fn(a[f], b[f])
        for k in MARGINS:
            a, b = self.m[k], o.m[k]
            a["n"] += b["n"]
            a["below0"] += b["below0"]
            a["halfg"] += b["halfg"]
            if b["min"] is not None:
                a["min"] = b["min"] if a["min"] is None else min(a["min"], b["min"])


def abs_pct(bins, q):
    """|value| below which a share q of the samples lie: the upper edge of that bin."""
    ab = [0] * HALF
    for b in range(BINS):
        k = b - HALF if b >= HALF else HALF - 1 - b
        ab[k] += bins[b]
    n = sum(ab)
    if not n:
        return None
    need, run = q * n, 0
    for k in range(HALF):
        run += ab[k]
        if run >= need:
            return EDGES[k + 1] if k + 1 < HALF else None  # None: above the last edge
    return None


def fmt_pct(bins, q, maxabs):
    v = abs_pct(bins, q)
    if v is None:
        return "-" if not sum(bins) else ">%d" % EDGES[-1]
    return "<%d" % v


def share_at_or_above(bins, edge):
    n = sum(bins)
    k = EDGES.index(edge)
    hi = sum(bins[HALF + k:]) + sum(bins[:HALF - k])
    return hi, n


def collect(records, hours):
    boards = {}
    if not records:
        return boards, None, None
    t0 = records[0][0]
    t_end = t0 + datetime.timedelta(hours=hours) if hours else None
    last = {}
    for ts, rec in records:
        if t_end and ts > t_end:
            break
        key = (rec["name"], rec["env"])
        acc = boards.setdefault(key, Acc())
        prev = last.get(key)
        if prev is None:
            last[key] = (ts, rec)  # the run starts at the first line seen
            continue
        pts, prec = prev
        rebooted = rec["uptime"] < prec["uptime"] or rec["fw"] != prec["fw"] or rec["slots"] < prec["slots"]
        if rebooted:
            acc.reboots.append(ts)
            acc.add_delta(rec, None, rec["uptime"] / 3600.0)
        else:
            acc.add_delta(rec, prec, (ts - pts).total_seconds() / 3600.0)
        last[key] = (ts, rec)
    t_last = max(ts for ts, _ in last.values()) if last else t0
    return boards, t0, t_last


def row(label, a):
    def hs(k):
        return a.h[k]
    late_pct = 100.0 * a.c["txlate"] / (a.c["txok"] + a.c["txlate"]) if a.c["txok"] + a.c["txlate"] else 0
    rx = a.m["rxtail"]
    viol = a.m["rxlead"]["below0"] + a.m["rxtail"]["below0"]
    cells = [label, "%.1f" % a.hours]
    for k in ("syncpps", "syncbcn"):
        h = hs(k)
        cells.append("-" if not h["n"] else "%s / %s" % (fmt_pct(h["bins"], 0.99, h["maxabs"]), h["maxabs"]))
    for k in ("wake", "txstart"):
        h = hs(k)
        cells.append("-" if not h["n"] else "%s / %s" % (fmt_pct(h["bins"], 0.99, h["maxabs"]), h["maxabs"]))
    h = hs("txlat")
    cells.append("-" if not h["n"] else "%d / %s" % (h["sum"] // h["n"], h["maxabs"]))
    h = hs("rxarr")
    # A reading across a jump of network time (older firmware) is in the sum: no mean then.
    mean = "?" if a.jumps else "%d" % (h["sum"] // h["n"]) if h["n"] else "-"
    cells.append("-" if not h["n"] else "%s / %s" % (mean, h["maxabs"]))
    cells.append("%d (%.3f%%)" % (a.c["txlate"], late_pct))
    cells.append("%d of %d" % (a.c["skipped"] + a.c["retunefail"], a.c["slots"]))
    cells.append("%d of %d" % (viol, rx["n"]))
    cells.append("%d" % a.c["overrun"])
    cells.append("%d" % len(a.reboots))
    return cells


HEAD = ["board", "hours", "sync err PPS p99 / max (us)", "sync err beacon p99 / max (us)", "slot start p99 / max (us)",
        "TX start delay p99 / max (us)", "TX latency mean / max (us)", "RX arrival mean / max |x| (us)",
        "late TX", "missed slots", "RX guard violations (packets)", "own TX past slot end", "reboots"]


def md_table(rows):
    out = ["| " + " | ".join(HEAD) + " |", "|" + "---|" * len(HEAD)]
    out += ["| " + " | ".join(r) + " |" for r in rows]
    return "\n".join(out)


def detail(label, a):
    lines = ["#### %s" % label, ""]
    lines.append("Firmware %s, board type %s, time source %s." % (
        ", ".join(sorted(a.fws)), ", ".join(sorted(a.envs)),
        ", ".join("%s (%d%%)" % (k, round(100 * v / max(1, sum(a.srcs.values())))) for k, v in sorted(a.srcs.items()))))
    lines.append("")
    lines.append("| figure | samples | mean | p50 | p99 | p99.9 | max abs | >=1 ms | >=2.5 ms |")
    lines.append("|---|---|---|---|---|---|---|---|---|")
    names = dict(syncpps="sync error at PPS", syncbcn="sync error at time beacon", wake="slot start delay",
                 retune="retune + RX start", txstart="TX start delay", txlat="TX latency", rxarr="RX arrival offset")
    for k in HISTS:
        h = a.h[k]
        if not h["n"]:
            lines.append("| %s | 0 | | | | | | | |" % names[k])
            continue
        g1, n = share_at_or_above(h["bins"], 1000)
        g25, _ = share_at_or_above(h["bins"], 2500)
        lines.append("| %s | %d | %s | %s | %s | %s | %s | %d | %d |" % (
            names[k], h["n"], ("?" if a.jumps and k in JUMPY else "%d" % (h["sum"] // h["n"])), fmt_pct(h["bins"], 0.5, h["maxabs"]), fmt_pct(h["bins"], 0.99, h["maxabs"]),
            fmt_pct(h["bins"], 0.999, h["maxabs"]), h["maxabs"], g1, g25))
    lines.append("")
    lines.append("| guard margin | samples | smallest (us) | outside the slot | inside G/2 |")
    lines.append("|---|---|---|---|---|")
    mn = dict(txtail="own TX end to slot end", rxlead="slot start to RX start", rxtail="RX end to slot end")
    for k in MARGINS:
        m = a.m[k]
        lines.append("| %s | %d | %s | %d | %d |" % (mn[k], m["n"], "-" if m["min"] is None else m["min"], m["below0"], m["halfg"]))
    lines.append("")
    c = a.c
    lines.append("Slots %d, missed %d (task late %d, retune failed %d); TX %d, late %d, past slot end %d; "
                 "sync glitches ignored %d, clock steps %d; reboots %d%s." % (
                     c["slots"], c["skipped"] + c["retunefail"], c["skipped"], c["retunefail"], c["txok"], c["txlate"],
                     c["overrun"], c["outliers"], c["steps"], len(a.reboots),
                     (" at " + ", ".join(t.strftime("%m-%d %H:%M") for t in a.reboots)) if a.reboots else ""))
    if a.jumps:
        lines.append("")
        lines.append("%d interval worst values over 1 s left out: readings across a jump of network time "
                     "(time source changed), not slot timing. Their samples stay in the counts, and the means "
                     "they could distort are shown as ?." % a.jumps)
    lines.append("")
    return "\n".join(lines)


def write_series(path, records, hours):
    t0 = records[0][0] if records else None
    t_end = t0 + datetime.timedelta(hours=hours) if (hours and t0) else None
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["time", "board", "env", "uptime_s", "src", "quality"] + ["%s_ivmax" % k for k in HISTS] +
                   ["%s_ivmin" % k for k in MARGINS] + ["txlate", "skipped", "retunefail", "overrun"])
        for ts, r in records:
            if t_end and ts > t_end:
                break
            w.writerow([ts.isoformat(sep=" "), r["name"], r["env"], r["uptime"], r["src"], r["quality"]] +
                       [r["h"][k]["iv"] for k in HISTS] + ["" if r["m"][k]["iv"] is None else r["m"][k]["iv"] for k in MARGINS] +
                       [r["txlate"], r["skipped"], r["retunefail"], r["overrun"]])


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("logs", nargs="+", help="log folders (logs/<date_time>) or log files")
    ap.add_argument("--hours", type=float, default=0, help="only the first N hours of the run (default: all of it)")
    ap.add_argument("--md", help="also write the report to this Markdown file")
    ap.add_argument("--series", help="write each interval's worst values to this CSV file (for graphs)")
    a = ap.parse_args()
    records = read_inputs(a.logs)
    if not records:
        sys.exit("No $TM lines found. Log with log_all.sh -t 10 (Pi) or log_all.ps1 -TimingMin 10 (PC).")
    boards, t0, t1 = collect(records, a.hours)
    by_env = {}
    for (name, env), acc in sorted(boards.items()):
        by_env.setdefault(env, Acc()).merge(acc)
    out = ["## Slot timing, measured", ""]
    out.append("Run %s to %s (%.1f h), %d boards. Figures are microseconds; p99 = 99%% of samples were "
               "below this (bin edge), max = worst seen. Measured on hardware from `timing csv`." % (
                   t0.strftime("%Y-%m-%d %H:%M"), t1.strftime("%Y-%m-%d %H:%M"), (t1 - t0).total_seconds() / 3600,
                   len(boards)))
    out.append("")
    out.append("### By board type")
    out.append("")
    out.append(md_table([row("%s (%d)" % (env, len(acc.names)), acc) for env, acc in sorted(by_env.items())]))
    out.append("")
    out.append("### By board")
    out.append("")
    out.append(md_table([row("%s %s" % (name, env), acc) for (name, env), acc in sorted(boards.items())]))
    out.append("")
    out.append("### Details")
    out.append("")
    for (name, env), acc in sorted(boards.items()):
        out.append(detail("%s (%s)" % (name, env), acc))
    text = "\n".join(out)
    print(text)
    if a.md:
        with open(a.md, "w", encoding="utf-8") as f:
            f.write(text + "\n")
    if a.series:
        write_series(a.series, records, a.hours)


if __name__ == "__main__":
    main()
