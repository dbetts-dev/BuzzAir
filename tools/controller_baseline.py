#!/usr/bin/env python3
"""Baseline every controller's current draw, one board at a time.

Same cell and the INA228 meter (board #17) on each controller in turn.
For each board:

  1. Put the cell (through the meter) on the controller, USB unplugged.
  2. Wait until its LED blinks in step with the others (joined the Hive).
  3. Press its game button.

The script does the rest: it knows the board from the press, lets the
draw settle, logs idle, arms the game, logs armed, resets, reads what the
controller reports about itself, and adds a row to the table and the CSV.
Then it waits for the next board's press. Ctrl+C ends it and prints the
table. See docs/power-meter.md ("Baseline every controller").

  py tools\\controller_baseline.py --console http://<bridge or console>
  py tools\\controller_baseline.py --console http://127.0.0.1:8765 --idle 30

The console's live stream feeds one page at a time: close any console
page while this runs.
"""
import argparse
import csv
import json
import os
import queue
import sys
import threading
import time
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
FIELDS = ["time", "board", "id", "mac", "fw", "idle_ma", "idle_peak_ma",
          "idle_min_ma", "armed_ma", "armed_peak_ma", "cell_v",
          "reported_mv", "reported_gap_mv", "temp_c", "rssi", "samples"]


def get_json(url, timeout=10):
    with urllib.request.urlopen(url, timeout=timeout) as r:
        return json.loads(r.read().decode())


def post_json(url, obj, timeout=5):
    req = urllib.request.Request(url, data=json.dumps(obj).encode(),
                                 headers={"Content-Type": "application/json"})
    urllib.request.urlopen(req, timeout=timeout).close()


class Meter:
    """Follows the #17 meter's 100 ms history over Wi-Fi (fw 3.x /api/data).
    channel "b" reads the second INA228 (0x41, meter fw 3.1+)."""

    def __init__(self, url, channel="a"):
        self.url = url.rstrip("/")
        self.sfx = "2" if str(channel).lower() == "b" else ""
        self.rows = []  # (t, ma, peak, min, v)
        self.lock = threading.Lock()
        self.epoch, self.next = -1, 0
        self.ok = False
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            try:
                d = get_json("%s/api/data?since=%d&epoch=%d"
                             % (self.url, self.next, self.epoch))
                if d["epoch"] != self.epoch:  # first read, meter restarted or reset
                    # Start at the newest reading, not the oldest: the
                    # meter keeps ~100 min of history, and paging through
                    # it from the start leaves now() minutes behind, so a
                    # step would be measured on old data (Dec 17).
                    self.epoch = d["epoch"]
                    self.next = 2**31 - 1  # the meter clamps this to its newest
                    continue
                data = d["data"]
                x = self.sfx
                if "ma" + x not in data:
                    raise KeyError("meter has no channel B")
                with self.lock:
                    for i in range(len(data["t"])):
                        self.rows.append((data["t"][i], data["ma" + x][i],
                                          data["peak" + x][i], data["min" + x][i],
                                          data["v" + x][i]))
                    del self.rows[:-6000]  # 10 min is plenty
                self.next = d["next"]
                self.ok = bool(self.rows)  # at least one live reading
                if d.get("more"):
                    continue
            except (OSError, ValueError, KeyError) as e:
                if self.ok:
                    print("meter: %s" % e)
                self.ok = False
            time.sleep(0.5)

    def now(self):
        with self.lock:
            return self.rows[-1] if self.rows else None

    def mark(self, label):
        try:
            post_json(self.url + "/api/mark", {"label": label})
        except OSError:
            pass

    def window(self, t0, t1):
        with self.lock:
            rows = [r for r in self.rows if t0 <= r[0] < t1 and None not in r]
        if not rows:
            return None
        return {"ma": sum(r[1] for r in rows) / len(rows),
                "peak": max(r[2] for r in rows),
                "min": min(r[3] for r in rows),
                "v": rows[-1][4], "n": len(rows)}


class Console:
    """The BuzzAir console (Hive Bridge page, or the laptop console):
    presses and status from its event stream, commands through /send."""

    def __init__(self, url):
        self.url = url.rstrip("/")
        self.presses = queue.Queue()
        self.status, self.status_at = None, 0.0
        # A session id, as the console page sends: the Hive Bridge only
        # admits a stream with one (a new id takes the stream over).
        self.session = "baseline%08x" % (int(time.time()) & 0xFFFFFFFF)
        threading.Thread(target=self.listen, daemon=True).start()

    def listen(self):
        while True:
            try:
                req = urllib.request.Request(
                    "%s/events?id=%s" % (self.url, self.session),
                    headers={"Accept": "text/event-stream"})
                with urllib.request.urlopen(req, timeout=60) as r:
                    replay_until = time.time() + 2  # old lines come first
                    for raw in r:
                        text = raw.decode(errors="replace")
                        if text.startswith("data: "):
                            self.take(text[6:], time.time() < replay_until)
            except (OSError, ValueError):
                pass
            time.sleep(2)

    def take(self, text, replay):
        try:
            events = json.loads(text)
        except ValueError:
            return
        for ev in events if isinstance(events, list) else [events]:
            try:
                obj = json.loads(ev["line"])
            except (ValueError, KeyError, TypeError):
                continue
            if not isinstance(obj, dict) or replay:
                continue
            if obj.get("buzzair") == "status":
                self.status, self.status_at = obj, time.time()
            elif "controllerId" in obj:
                self.presses.put(str(obj["controllerId"]))

    def send(self, obj):
        try:
            req = urllib.request.Request(self.url + "/send",
                                         data=json.dumps(obj).encode(),
                                         headers={"Content-Type": "application/json"})
            urllib.request.urlopen(req, timeout=5).close()
            return True
        except urllib.error.HTTPError as e:
            print("console refused:", e.read().decode(errors="replace"))
        except OSError as e:
            print("console not reachable:", e)
        return False

    def controller(self, cid):
        asked = time.time()
        self.send({"buzzair": "status"})
        while time.time() - asked < 4:
            time.sleep(0.3)
            if self.status_at > asked:
                return next((c for c in self.status.get("controllers", [])
                             if str(c.get("id")) == cid), None)
        return None


def wait_meter(meter, secs):
    """Wait secs; returns the meter's time at the start and end."""
    t0 = meter.now()[0]
    time.sleep(secs)
    return t0, meter.now()[0]


def fmt(x, nd=1):
    return "" if x is None else ("%.*f" % (nd, x))


def print_table(rows):
    if not rows:
        return
    print("\n board  id  fw     idle mA  peak  armed mA  cell V  reported  gap mV  temp  rssi")
    for r in rows:
        print(" %-5s %3s  %-6s %7s %6s %9s %7s %9s %7s %5s %5s" % (
            r["board"], r["id"], r["fw"], r["idle_ma"], r["idle_peak_ma"],
            r["armed_ma"], r["cell_v"], r["reported_mv"],
            r["reported_gap_mv"], r["temp_c"], r["rssi"]))


def load_tags():
    try:
        with open(os.path.join(HERE, "console_tags.json")) as f:
            return {k.upper(): v for k, v in json.load(f).items()}
    except (OSError, ValueError):
        return {}


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--console", required=True,
                    help="BuzzAir console URL: the Hive Bridge page or the laptop console")
    ap.add_argument("--meter", default="http://buzzair-meter.local",
                    help="the #17 meter (default http://buzzair-meter.local)")
    ap.add_argument("--settle", type=float, default=10, help="seconds before idle (default 10)")
    ap.add_argument("--idle", type=float, default=45, help="seconds idle (default 45)")
    ap.add_argument("--armed", type=float, default=20, help="seconds armed (default 20)")
    ap.add_argument("--csv", help="default docs/test-reports/baseline-<time>.csv")
    a = ap.parse_args()

    path = os.path.normpath(a.csv or os.path.join(
        HERE, "..", "docs", "test-reports", time.strftime("baseline-%Y-%m-%d-%H%M.csv")))
    tags = load_tags()
    meter = Meter(a.meter)
    console = Console(a.console)
    for _ in range(20):
        if meter.ok:
            break
        time.sleep(0.5)
    if not meter.ok:
        sys.exit("Meter not reachable at %s" % a.meter)
    print("Meter OK: %.1f mA, %.3f V" % (meter.now()[1], meter.now()[4]))

    rows = []
    new = not os.path.exists(path)
    f = open(path, "a", newline="")
    out = csv.DictWriter(f, FIELDS)
    if new:
        out.writeheader()
    print("Logging to %s\n" % path)
    try:
        while True:
            print("Next board: cell on, wait for the blink to sync, then press its button.")
            while True:
                cid = console.presses.get()
                now = meter.now()
                if now and now[1] > 5:  # a board on the meter, drawing
                    break
                print("  press from %s, but the meter reads %.1f mA: is the cell on?"
                      % (cid, now[1] if now else 0))
            while not console.presses.empty():  # extra presses
                console.presses.get()
            c = console.controller(cid) or {}
            mac = (c.get("mac") or "").upper()
            board = tags.get(mac, "?")
            print("Board %s (controller %s, fw %s): settling %ds..."
                  % (board, cid, c.get("fw"), a.settle))
            if c and c.get("battery_mv") is None:
                print("  note: controller %s reports no battery voltage: "
                      "is it still on USB, or is the press from another board?" % cid)
            time.sleep(a.settle)

            meter.mark("%s idle" % board)
            print("  idle %ds..." % a.idle)
            i0, i1 = wait_meter(meter, a.idle)
            idle = meter.window(i0, i1)

            meter.mark("%s armed" % board)
            print("  armed %ds..." % a.armed)
            console.send({"type": "WINDOW_STATE", "payload": {"windowState": "ARMED"}})
            time.sleep(1)  # let the beacon carry it
            w0, w1 = wait_meter(meter, a.armed)
            console.send({"type": "RESET"})
            armed = meter.window(w0, w1)

            c = console.controller(cid) or c
            rep = c.get("battery_mv")
            cell_v = idle["v"] if idle else None
            row = {
                "time": time.strftime("%Y-%m-%d %H:%M:%S"),
                "board": board, "id": cid, "mac": mac, "fw": c.get("fw", ""),
                "idle_ma": fmt(idle and idle["ma"]),
                "idle_peak_ma": fmt(idle and idle["peak"], 0),
                "idle_min_ma": fmt(idle and idle["min"]),
                "armed_ma": fmt(armed and armed["ma"]),
                "armed_peak_ma": fmt(armed and armed["peak"], 0),
                "cell_v": fmt(cell_v, 3),
                "reported_mv": "" if rep is None else rep,
                "reported_gap_mv": "" if rep is None or cell_v is None
                                   else int(round(cell_v * 1000 - rep)),
                "temp_c": "" if c.get("temp_c") is None else c["temp_c"],
                "rssi": "" if c.get("rssi") is None else c["rssi"],
                "samples": idle["n"] if idle else 0,
            }
            out.writerow(row)
            f.flush()
            rows.append(row)
            print("  done: idle %s mA, armed %s mA, cell %s V, reports %s mV (gap %s)\a"
                  % (row["idle_ma"], row["armed_ma"], row["cell_v"],
                     row["reported_mv"] or "none", row["reported_gap_mv"] or "-"))
            print_table(rows)
            print()
    except KeyboardInterrupt:
        pass
    finally:
        f.close()
        print_table(rows)
        print("\nSaved %s" % path)


if __name__ == "__main__":
    main()
