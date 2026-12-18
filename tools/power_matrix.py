#!/usr/bin/env python3
"""Power lab: step one controller through test settings and measure each.

The controller runs on its cell through the AirMeter (board #17), USB
unplugged. For each step this script sends a "power" command through
the console to the Hive (controller fw 1.5.0+, Hive 1.5.0+): the
controller takes the setting for a hold time, then goes back to normal
by itself. The script lets the draw settle, averages the meter over the
step, then waits for the controller to be back before the next step.

  py tools\\power_matrix.py --console http://<bridge> --id 1
  py tools\\power_matrix.py --console http://<bridge> --id 1 --only baseline,ps_25
  py tools\\power_matrix.py --console http://<bridge> --id 1 --plan my_plan.json
  py tools\\power_matrix.py --list

A plan file is a JSON list of steps: {"name": "...", ...settings}, with
the settings of the Hive's "power" command (see src/buzzair_hive/main.cpp):
radio (on, ps, light, off, deep), interval_ms, window_ms, cpu_mhz,
tx_dbm, led (game, off, white), hello_s, sensors (false = off),
light_ps, light_wifi_off (light-sleep variants). From fw 1.5.1 the
controller reports its light-sleep counts at the end of each step.

Writes docs/test-reports/power-matrix-<board>-<time>.csv and .md.
Close any console page while this runs (the Bridge feeds one stream).
"""
import argparse
import csv
import json
import os
import re
import queue
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from controller_baseline import Console, Meter, fmt, load_tags  # noqa: E402

# The default plan: one setting changed at a time from normal, so each
# row's difference from "baseline" is that setting's cost or saving.
DEFAULT_PLAN = [
    {"name": "baseline", "radio": "on"},
    {"name": "led_off", "led": "off"},
    {"name": "led_white", "led": "white"},
    {"name": "cpu_160", "cpu_mhz": 160},
    {"name": "cpu_240", "cpu_mhz": 240},
    {"name": "tx_8dbm", "tx_dbm": 8},
    {"name": "tx_2dbm", "tx_dbm": 2},
    {"name": "sensors_off", "sensors": False},
    {"name": "hello_60s", "hello_s": 60},
    {"name": "ps_50", "radio": "ps", "interval_ms": 500, "window_ms": 250},
    {"name": "ps_25", "radio": "ps", "interval_ms": 500, "window_ms": 125},
    {"name": "ps_10", "radio": "ps", "interval_ms": 500, "window_ms": 50},
    {"name": "light_25", "radio": "light", "interval_ms": 500, "window_ms": 125},
    {"name": "light_10", "radio": "light", "interval_ms": 500, "window_ms": 50},
    {"name": "light_10_ledoff", "radio": "light", "interval_ms": 500,
     "window_ms": 50, "led": "off", "sensors": False},
    # What holds the light-sleep floor up (fw 1.5.1): modem sleep on,
    # Wi-Fi stopped for each sleep, and longer sleeps.
    {"name": "light_10_ps", "radio": "light", "interval_ms": 500,
     "window_ms": 50, "light_ps": True},
    {"name": "light_10_wifioff", "radio": "light", "interval_ms": 500,
     "window_ms": 50, "light_wifi_off": True},
    {"name": "light_5_2s", "radio": "light", "interval_ms": 2000, "window_ms": 100},
    {"name": "light_5_2s_wifioff", "radio": "light", "interval_ms": 2000,
     "window_ms": 100, "light_wifi_off": True},
    {"name": "radio_off", "radio": "off"},
    {"name": "deep_sleep", "radio": "deep"},
]

# Steps that end in a restart (radio off) or a boot (deep sleep): the
# controller rejoins the Hive after, which takes a channel scan.
REBOOTS = ("off", "deep")

FIELDS = ["time", "board", "id", "mac", "fw", "step", "settings", "avg_ma",
          "vs_baseline_ma", "peak_ma", "min_ma", "cell_v", "samples",
          "back_s", "rssi", "temp_c", "sleeps", "rejected", "early", "slept_pct"]


class LabConsole(Console):
    """The console, plus the controller's end-of-step report (fw 1.5.1)."""

    def __init__(self, url):
        self.reports = queue.Queue()
        super().__init__(url)

    def take(self, text, replay):
        super().take(text, replay)
        if replay:
            return
        try:
            events = json.loads(text)
        except ValueError:
            return
        for ev in events if isinstance(events, list) else [events]:
            try:
                obj = json.loads(ev["line"])
            except (ValueError, KeyError, TypeError):
                continue
            if isinstance(obj, dict) and obj.get("buzzair") == "power_done":
                self.reports.put(obj)

    def report(self, cid, timeout):
        """The power_done report for controller cid, or {}."""
        end = time.time() + timeout
        while time.time() < end:
            try:
                r = self.reports.get(timeout=max(0.1, end - time.time()))
            except queue.Empty:
                break
            if str(r.get("id")) == str(cid):
                return r
        return {}


def settings_of(step):
    return {k: v for k, v in step.items() if k != "name"}


def wait_alive(console, cid, timeout):
    """Seconds until the Hive reports the controller alive, or None."""
    t0 = time.time()
    while time.time() - t0 < timeout:
        c = console.controller(cid)
        if c and c.get("health") == "alive" and (c.get("last_seen_ms") or 0) < 7000:
            return time.time() - t0, c
        time.sleep(1)
    return None, None


def md_table(rows):
    out = ["| Step | Settings | Avg mA | vs baseline | Peak mA | Min mA | Cell V | Back after | Sleeps (refused, early, % asleep) |",
           "| --- | --- | --- | --- | --- | --- | --- | --- | --- |"]
    for r in rows:
        sl = ""
        if r["sleeps"] != "" and (r["sleeps"] or r["rejected"]):
            sl = "%s (%s, %s, %s %%)" % (r["sleeps"], r["rejected"], r["early"], r["slept_pct"])
        out.append("| %s | `%s` | %s | %s | %s | %s | %s | %s | %s |" % (
            r["step"], r["settings"], r["avg_ma"], r["vs_baseline_ma"],
            r["peak_ma"], r["min_ma"], r["cell_v"],
            (r["back_s"] + " s") if r["back_s"] else "not back", sl))
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--console", help="BuzzAir console URL (Hive Bridge page or laptop console)")
    ap.add_argument("--meter", default="http://buzzair-meter.local",
                    help="the AirMeter (default http://buzzair-meter.local)")
    ap.add_argument("--meter-channel", default="a", choices=["a", "b"],
                    help="which INA228 the controller is on: a (0x40) or b (0x41, fw 3.1+)")
    ap.add_argument("--id", help="controller number on the Hive (\"1\"..\"20\")")
    ap.add_argument("--plan", help="JSON plan file (default: the built-in plan)")
    ap.add_argument("--only", help="comma-separated step names to run")
    ap.add_argument("--settle", type=float, default=5, help="seconds before measuring (default 5)")
    ap.add_argument("--measure", type=float, default=30, help="seconds measured per step (default 30)")
    ap.add_argument("--list", action="store_true", help="print the plan and exit")
    a = ap.parse_args()

    plan = DEFAULT_PLAN
    if a.plan:
        with open(a.plan) as f:
            plan = json.load(f)
    if a.only:
        want = [s.strip() for s in a.only.split(",")]
        plan = [s for s in plan if s["name"] in want]
    if a.list:
        for s in plan:
            print("%-18s %s" % (s["name"], json.dumps(settings_of(s))))
        return
    if not a.console or not a.id:
        sys.exit("--console and --id are needed (or --list)")

    meter = Meter(a.meter, a.meter_channel)
    console = LabConsole(a.console)
    for _ in range(20):
        if meter.ok:
            break
        time.sleep(0.5)
    if not meter.ok:
        sys.exit("Meter not reachable at %s" % a.meter)
    now = meter.now()
    print("Meter OK: %.1f mA, %.3f V" % (now[1], now[4]))
    if now[1] < 5:
        sys.exit("The meter reads under 5 mA: is the controller's cell on the meter?")

    back, c = wait_alive(console, a.id, 15)
    if back is None:
        sys.exit("Controller %s is not alive on the Hive" % a.id)
    mac = (c.get("mac") or "").upper()
    board = load_tags().get(mac, "?")
    fw = c.get("fw", "")
    print("Controller %s = board %s, fw %s, MAC %s" % (a.id, board, fw, mac))
    if c.get("battery_mv") is None:
        print("  note: it reports no battery voltage: still on USB?")

    stamp = time.strftime("%Y-%m-%d-%H%M")
    # Untagged boards are named "?", which Windows refuses in a file name.
    safe = re.sub(r"[^#A-Za-z0-9_-]", "", board) or "ctl" + str(a.id)
    base = os.path.normpath(os.path.join(
        HERE, "..", "docs", "test-reports", "power-matrix-%s-%s" % (safe, stamp)))
    f = open(base + ".csv", "w", newline="")
    out = csv.DictWriter(f, FIELDS)
    out.writeheader()
    rows, baseline = [], None
    est = len(plan) * (a.settle + a.measure + 8)
    print("%d steps, about %d min. Logging to %s.csv\n" % (len(plan), est / 60 + 1, base))
    try:
        for step in plan:
            st = settings_of(step)
            reboots = st.get("radio") in REBOOTS
            hold = int(a.settle + a.measure + 2)
            cmd = dict(st, buzzair="power", id=a.id, hold_s=hold, marker=True)
            print("%-18s %s" % (step["name"], json.dumps(st)))
            meter.mark(step["name"])
            while not console.reports.empty():  # an old step's report
                console.reports.get()
            if not console.send(cmd):
                print("  could not send; stopping")
                break
            time.sleep(a.settle)
            t0 = meter.now()[0]
            time.sleep(a.measure)
            w = meter.window(t0, meter.now()[0])
            if not reboots:
                console.send({"buzzair": "power", "id": a.id, "hold_s": 0})
            # Back on the Hive: wait out the hold, then up to a scan.
            time.sleep(max(0, hold - a.settle - a.measure) + (1 if not reboots else 0))
            rep = {} if reboots else console.report(a.id, 5)
            back_s, c = wait_alive(console, a.id, 60 if reboots else 30)
            c = c or {}
            held = rep.get("held_ms") or 0
            avg = w["ma"] if w else None
            if step["name"] == "baseline" and avg is not None:
                baseline = avg
            row = {
                "time": time.strftime("%Y-%m-%d %H:%M:%S"),
                "board": board, "id": a.id, "mac": mac, "fw": fw,
                "step": step["name"], "settings": json.dumps(st),
                "avg_ma": fmt(avg, 2),
                "vs_baseline_ma": "" if avg is None or baseline is None
                                  else "%+.2f" % (avg - baseline),
                "peak_ma": fmt(w and w["peak"], 0),
                "min_ma": fmt(w and w["min"], 1),
                "cell_v": fmt(w and w["v"], 3),
                "samples": w["n"] if w else 0,
                "back_s": "" if back_s is None else "%.0f" % back_s,
                "rssi": c.get("rssi", ""), "temp_c": c.get("temp_c", ""),
                "sleeps": rep.get("sleeps", ""), "rejected": rep.get("rejected", ""),
                "early": rep.get("early", ""),
                "slept_pct": "%.0f" % (100.0 * rep["slept_ms"] / held)
                             if held and "slept_ms" in rep else "",
            }
            out.writerow(row)
            f.flush()
            rows.append(row)
            print("  %s mA (%s), peak %s, back after %s s"
                  % (row["avg_ma"], row["vs_baseline_ma"] or "-", row["peak_ma"],
                     row["back_s"] or "-"))
            if back_s is None:
                print("  controller %s did not come back: stopping" % a.id)
                break
    except KeyboardInterrupt:
        console.send({"buzzair": "power", "id": a.id, "hold_s": 0})
    finally:
        f.close()
        md = "# Power matrix: board %s (controller %s, fw %s)\n\n%s, %gs settle, %gs measured per step.\n\n%s\n" % (
            board, a.id, fw, time.strftime("%Y-%m-%d %H:%M"), a.settle, a.measure, md_table(rows))
        with open(base + ".md", "w") as m:
            m.write(md)
        print("\n" + md_table(rows))
        print("\nSaved %s.csv and .md" % base)


if __name__ == "__main__":
    main()
