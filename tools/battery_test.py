#!/usr/bin/env python3
"""Battery runtime test for one controller, run beside the BuzzAir Console.

The console owns BuzzAirHive's port; this script talks to it over HTTP.
It waits until the controller reports a battery voltage (unplugged from
USB), then cycles the game (idle, armed, reset), logs the controller to
a CSV file, and stops when the controller dies. See docs/battery-test.md.

  py tools/battery_test.py            # controller "1"
  py tools/battery_test.py --id 2 --no-game
"""
import argparse
import csv
import json
import os
import sys
import threading
import time
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
FIELDS = ["time", "hours", "battery_mv", "health", "rssi", "temp_c",
          "uptime_s", "presses", "reset_reason", "restarts"]
BROWNOUT_LIMIT = 3


class Console:
    """Latest status from the console's event stream, and a way to send."""

    def __init__(self, url):
        self.url = url.rstrip("/")
        self.started = time.time()
        self.status = None
        self.at = 0.0
        threading.Thread(target=self.listen, daemon=True).start()

    def listen(self):
        while True:
            try:
                with urllib.request.urlopen(self.url + "/events", timeout=60) as r:
                    for raw in r:
                        self.take(raw.decode(errors="replace"))
            except (OSError, ValueError):
                pass
            time.sleep(2)

    def take(self, text):
        if not text.startswith("data: "):
            return
        try:
            event = json.loads(text[6:])
            obj = json.loads(event["line"])
        except (ValueError, KeyError, TypeError):
            return
        # The stream replays old lines first; only new status counts.
        if event.get("t", 0) >= self.started and isinstance(obj, dict) and obj.get("buzzair") == "status":
            self.status, self.at = obj, time.time()

    def send(self, obj):
        req = urllib.request.Request(self.url + "/send", data=json.dumps(obj).encode())
        try:
            urllib.request.urlopen(req, timeout=5).close()
            return True
        except urllib.error.HTTPError as e:
            print("console refused:", e.read().decode(errors="replace"))
        except OSError as e:
            print("console not reachable:", e)
        return False

    def controller(self, cid):
        """A fresh status entry for the controller, or None."""
        self.send({"buzzair": "status"})
        time.sleep(1.5)
        if time.time() - self.at > 5:
            return None
        return next((c for c in self.status.get("controllers", []) if c.get("id") == cid), None)


def game(console, stop, idle_s, armed_s):
    while not stop.wait(idle_s):
        console.send({"type": "WINDOW_STATE", "payload": {"windowState": "ARMED"}})
        stop.wait(armed_s)
        console.send({"type": "RESET"})


def stay_awake():
    if os.name == "nt":  # keep Windows from sleeping while this runs
        import ctypes
        ctypes.windll.kernel32.SetThreadExecutionState(0x80000000 | 0x00000001)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--id", default="1", help="controller number (default 1)")
    ap.add_argument("--url", default="http://127.0.0.1:8765", help="the console")
    ap.add_argument("--every", type=float, default=30, help="seconds between log rows")
    ap.add_argument("--idle", type=float, default=20, help="seconds idle per game cycle")
    ap.add_argument("--armed", type=float, default=10, help="seconds armed per game cycle")
    ap.add_argument("--dead-after", type=float, default=300, help="seconds unheard that end the test")
    ap.add_argument("--no-game", action="store_true", help="don't send arm / reset")
    ap.add_argument("--csv", help="log file (default docs/test-reports/battery-<time>.csv)")
    a = ap.parse_args()

    path = a.csv or os.path.join(HERE, "..", "docs", "test-reports",
                                 time.strftime("battery-%Y-%m-%d-%H%M.csv"))
    path = os.path.normpath(path)
    stay_awake()
    console = Console(a.url)

    print('Waiting for controller "%s" to report a battery voltage (unplug its USB)...' % a.id)
    while True:
        c = console.controller(a.id)
        if c and c.get("health") == "alive" and c.get("battery_mv") is not None:
            break
        time.sleep(5)

    start = last_alive = time.time()
    last_uptime, restarts, brownouts = c.get("uptime_s") or 0, 0, 0
    first_mv = last_mv = c["battery_mv"]
    print("Started at %d mV. Logging to %s. Ctrl+C stops." % (first_mv, path))
    stop = threading.Event()
    if not a.no_game:
        threading.Thread(target=game, args=(console, stop, a.idle, a.armed), daemon=True).start()

    reason = "stopped by hand"
    try:
        with open(path, "w", newline="") as f:
            out = csv.DictWriter(f, FIELDS, extrasaction="ignore")
            out.writeheader()
            while True:
                now = time.time()
                alive = bool(c) and c.get("health") == "alive"
                if alive:
                    last_alive = now
                    up = c.get("uptime_s") or 0
                    if up < last_uptime:
                        restarts += 1
                        brownouts += c.get("reset_reason") == "brownout"
                    last_uptime = up
                    if c.get("battery_mv") is not None:
                        last_mv = c["battery_mv"]
                row = dict(c or {"health": "no status"}, time=time.strftime("%Y-%m-%d %H:%M:%S"),
                           hours="%.3f" % ((now - start) / 3600), restarts=restarts)
                if not alive:
                    row["battery_mv"] = None  # the Hive repeats the last value
                out.writerow(row)
                f.flush()
                print("%s  %6.2f h  %-9s %s mV" % (row["time"][11:], (now - start) / 3600,
                                                   row["health"], row.get("battery_mv") or "-"))
                if alive and c.get("battery_mv") is None:
                    reason = "USB was plugged in"
                    break
                if brownouts >= BROWNOUT_LIMIT:
                    reason = "repeated brownouts"
                    break
                # Only count silence the console could have heard through.
                if now - last_alive > a.dead_after and c is not None:
                    reason = "controller went silent"
                    break
                time.sleep(max(0, a.every - 1.5))
                c = console.controller(a.id)
    except KeyboardInterrupt:
        pass
    finally:
        stop.set()
        if not a.no_game:
            console.send({"type": "RESET"})

    print("\nEnded: %s." % reason)
    print("Runtime %.2f h (to the last time it was heard), %d mV -> %d mV, %d restarts."
          % ((last_alive - start) / 3600, first_mv, last_mv, restarts))
    print("Log:", path)


if __name__ == "__main__":
    sys.exit(main())
