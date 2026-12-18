#!/usr/bin/env python3
"""Overnight battery run-down log for every controller on the Hive.

Reads BuzzAirHive straight off its own USB port, so no console page,
Bridge stream or other script can take the data away (the Bridge's
console has one live stream, and a newer page retires the older one:
that is what cut the Dec 15 test short). Commands still reach the Hive
from the Bridge as usual; this script only asks for status.

Every --every seconds it asks the Hive for status and writes one row per
controller to a CSV, flushed at once. A controller counts as dead once
it has been unheard for --dead-after seconds; the test ends when every
controller is dead, or on Ctrl+C. Run it again with the same --csv to
carry on after a crash: rows are appended and the start time is kept.

  py tools/fleet_battery_log.py --port COM29
  py tools/fleet_battery_log.py --port COM29 --meter http://192.168.1.191 --meter-board #14
  (add --meter-board-b #16 for a board on the meter's second INA228)

Opening the port does not reset the Hive (DTR and RTS are held off).
"""
import argparse
import csv
import json
import os
import sys
import time

import serial  # pyserial (PlatformIO ships it)

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from controller_baseline import Meter  # noqa: E402

FIELDS = ["time", "hours", "id", "board", "fw", "health", "battery_mv",
          "rssi", "temp_c", "uptime_s", "reboots", "reset_reason",
          "last_seen_ms", "restarts", "meter_ma", "meter_v"]


def load_tags():
    try:
        with open(os.path.join(HERE, "console_tags.json")) as f:
            return {k.upper(): v for k, v in json.load(f).items()}
    except (OSError, ValueError):
        return {}


class Hive:
    """The Hive's USB port, reopened whenever it drops."""

    def __init__(self, port):
        self.port, self.s, self.buf = port, None, b""

    def open(self):
        while self.s is None:
            try:
                s = serial.Serial()
                s.port, s.baudrate, s.timeout = self.port, 115200, 0.2
                s.dtr = s.rts = False  # don't reset the Hive
                s.open()
                self.s = s
                print("%s  Hive port %s open" % (time.strftime("%H:%M:%S"), self.port))
            except serial.SerialException as e:
                print("%s  Hive port: %s (retrying)" % (time.strftime("%H:%M:%S"), e))
                time.sleep(10)

    def status(self, wait=4.0):
        """Asks for status and returns the reply, or None."""
        self.open()
        try:
            self.s.reset_input_buffer()
            self.buf = b""
            self.s.write(b'{"buzzair":"status"}\n')
            end = time.time() + wait
            while time.time() < end:
                self.buf += self.s.read(4096)
                while b"\n" in self.buf:
                    line, self.buf = self.buf.split(b"\n", 1)
                    try:
                        obj = json.loads(line.decode(errors="replace").strip())
                    except ValueError:
                        continue
                    if isinstance(obj, dict) and obj.get("buzzair") == "status":
                        return obj
        except (serial.SerialException, OSError) as e:
            print("%s  Hive port lost: %s" % (time.strftime("%H:%M:%S"), e))
            try:
                self.s.close()
            except Exception:
                pass
            self.s = None
        return None


def stay_awake():
    if os.name == "nt":  # keep Windows from sleeping while this runs
        import ctypes
        ctypes.windll.kernel32.SetThreadExecutionState(0x80000000 | 0x00000001)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True, help="the Hive's USB port, e.g. COM29")
    ap.add_argument("--ids", help="controller ids to follow, e.g. 1,2,10 (default: all)")
    ap.add_argument("--every", type=float, default=60, help="seconds between rows")
    ap.add_argument("--dead-after", type=float, default=600,
                    help="seconds unheard before a controller counts as dead")
    ap.add_argument("--meter", help="AirMeter URL, e.g. http://192.168.1.191")
    ap.add_argument("--meter-board", help="board on the meter (channel A), e.g. #14")
    ap.add_argument("--meter-board-b",
                    help="board on the meter's second INA228 (channel B, fw 3.1+), e.g. #16")
    ap.add_argument("--csv", help="log file (default docs/test-reports/fleet-battery-<time>.csv)")
    a = ap.parse_args()

    path = os.path.normpath(a.csv or os.path.join(
        HERE, "..", "docs", "test-reports", time.strftime("fleet-battery-%Y-%m-%d-%H%M.csv")))
    want = set(a.ids.split(",")) if a.ids else None
    tags = load_tags()
    stay_awake()
    hive = Hive(a.port)
    meter = Meter(a.meter) if a.meter else None
    meter_b = Meter(a.meter, "b") if a.meter and a.meter_board_b else None

    start = time.time()
    resumed = os.path.exists(path) and os.path.getsize(path) > 0
    if resumed:  # carry on: keep the first row's start time
        with open(path, newline="") as f:
            first = next(csv.DictReader(f), None)
        if first:
            start = time.mktime(time.strptime(first["time"], "%Y-%m-%d %H:%M:%S")) \
                - float(first["hours"]) * 3600
    track = {}  # id -> dict(first_mv, last_mv, last_alive, uptime, restarts, dead)

    print("Logging to %s%s. Ctrl+C stops." % (path, " (resumed)" if resumed else ""))
    f = open(path, "a", newline="")
    out = csv.DictWriter(f, FIELDS, extrasaction="ignore")
    if not resumed:
        out.writeheader()
        f.flush()
    misses = 0
    try:
        while True:
            t_next = time.time() + a.every
            st = hive.status()
            now = time.time()
            if st is None:
                misses += 1
                print("%s  no status from the Hive (%d)" % (time.strftime("%H:%M:%S"), misses))
                time.sleep(5)
                continue
            misses = 0
            m = meter.now() if meter else None
            mb = meter_b.now() if meter_b else None
            stamp = time.strftime("%Y-%m-%d %H:%M:%S")
            shown = []
            for c in st.get("controllers", []):
                cid = c.get("id")
                if want and cid not in want:
                    continue
                board = tags.get((c.get("mac") or "").upper(), "")
                tr = track.setdefault(cid, {"first_mv": None, "last_mv": None,
                                            "last_alive": now, "uptime": 0,
                                            "restarts": 0, "dead": False, "board": board})
                alive = c.get("health") == "alive"
                if alive:
                    tr["last_alive"], tr["dead"] = now, False
                    up = c.get("uptime_s") or 0
                    if up < tr["uptime"]:
                        tr["restarts"] += 1
                    tr["uptime"] = up
                    mv = c.get("battery_mv")
                    if mv is not None:
                        tr["last_mv"] = mv
                        tr["first_mv"] = tr["first_mv"] or mv
                elif now - tr["last_alive"] > a.dead_after and not tr["dead"]:
                    tr["dead"] = True
                    print("%s  controller %s (%s) DEAD at %.2f h, last %s mV"
                          % (stamp[11:], cid, board, (tr["last_alive"] - start) / 3600,
                             tr["last_mv"]))
                row = dict(c, time=stamp, hours="%.3f" % ((now - start) / 3600),
                           board=board, restarts=tr["restarts"])
                if not alive:
                    row["battery_mv"] = None  # the Hive repeats the last value
                for mm, mboard in ((m, a.meter_board), (mb, a.meter_board_b)):
                    if mm and mboard and board == mboard:
                        row["meter_ma"] = "%.2f" % mm[1] if mm[1] is not None else ""
                        row["meter_v"] = "%.3f" % mm[4] if mm[4] is not None else ""
                out.writerow(row)
                shown.append("%s:%s" % (cid, (row["battery_mv"] or "-") if alive else "x"))
            f.flush()
            os.fsync(f.fileno())
            print("%s  %5.2f h  %s" % (stamp[11:], (now - start) / 3600, " ".join(shown)))
            if track and all(t["dead"] for t in track.values()):
                print("Every controller is dead: test over.")
                break
            time.sleep(max(0, t_next - time.time()))
    except KeyboardInterrupt:
        pass
    finally:
        f.close()

    print("\nRuntime to last heard (h), first -> last mV, restarts:")
    for cid in sorted(track, key=lambda x: int(x) if x.isdigit() else 99):
        t = track[cid]
        print("  %3s %-5s %6.2f  %s -> %s  %d%s" % (
            cid, t["board"], (t["last_alive"] - start) / 3600, t["first_mv"], t["last_mv"],
            t["restarts"], "" if t["dead"] else "  (still alive)"))
    print("Log:", path)


if __name__ == "__main__":
    sys.exit(main())
