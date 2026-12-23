#!/usr/bin/env python3
"""BuzzAir integrity suite: prove BuzzAir can replace the wired Buzz Pico.

Drives BuzzAirHive over USB serial from a laptop that plays Brian's Pi.
No button presses needed: controllers fire synthetic presses (test
mode), and with "e2e" those presses go through the same lockout,
fairness window and {"controllerId":"N"} output the Pi reads.

  python tools/integrity_suite.py COM18               # full run (~6 min)
  python tools/integrity_suite.py COM18 --quick       # smaller counts (~2 min)
  python tools/integrity_suite.py COM18 --only soak,order

Writes tests/results/<timestamp>.json and a Markdown report
(docs/test-reports/<date>-integrity.md by default; a later run
the same day adds -HHMM). Needs pyserial,
BuzzAirHive fw >= 0.6.1 and every labeled controller alive. Bench
only: it moves the radio channel and floods the Pi path.

Tests (see docs/integrity-tests.md for the why and pass criteria):
  preflight  every labeled controller alive, same channel, fw reported
  serial     garbage / malformed / unknown lines and port re-opens do
             not reset or wedge BuzzAirHive
  soak       radio delivery: every controller x N presses, 0 lost
  burst      all controllers pressing every ~2 ms at once, 0 lost
  e2e        end to end: every synthetic press arrives as exactly one
             controllerId line; press->line latency distribution
  lockout    failedControllers are dropped (all), others pass (all)
  order      tie rounds at 5 / 2 / 1 / 0.5 / 0.25 ms: is the Pi's first
             line the first press? Compared with a model of the wired
             Pico's 10 ms polling loop
  state      controllers converge on BuzzAirHive's game round
  clock      CLOCK_START -> CLOCK_EXPIRED timing
  channel    move channel, time until every controller is back, 0 lost
             on the new channel, move back
"""
import argparse
import datetime as dt
import json
import math
import os
import queue
import random
import statistics
import sys
import threading
import time

import serial


def fw_tuple(v):
    """"0.10.0" -> (0, 10, 0), so versions compare as numbers, not text."""
    try:
        return tuple(int(x) for x in str(v).split("."))
    except ValueError:
        return (0,)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


# --- Statistics --------------------------------------------------------

def wilson(k, n, z=1.96):
    """95 % Wilson interval for k successes in n trials."""
    if n == 0:
        return (0.0, 1.0)
    p = k / n
    d = 1 + z * z / n
    c = p + z * z / (2 * n)
    r = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n))
    return (max(0.0, (c - r) / d), min(1.0, (c + r) / d))


def loss_upper(lost, n):
    """95 % upper bound on the loss rate (rule of three when 0 lost)."""
    if n == 0:
        return 1.0
    if lost == 0:
        return 3.0 / n
    return wilson(lost, n)[1]


def pct(xs, p):
    if not xs:
        return None
    xs = sorted(xs)
    k = (len(xs) - 1) * p / 100
    f = math.floor(k)
    c = min(f + 1, len(xs) - 1)
    return xs[f] + (xs[c] - xs[f]) * (k - f)


def dist(xs):
    if not xs:
        return {}
    return {"n": len(xs), "min": min(xs), "p50": pct(xs, 50), "p95": pct(xs, 95),
            "p99": pct(xs, 99), "max": max(xs), "mean": statistics.fmean(xs)}


def pico_model(n_ctrl, spacing_us, rounds=20000, loop_ms=10.0, seed=1):
    """Wired Buzz Pico, modelled from pico/buzz_pico/main.py @ 0dc27d3.

    The Pico polls GP0-GP19 once per loop (sleep_ms(10) plus loop work,
    so >= 10 ms) and sends every button that is down in GP order.
    Presses that fall in the same poll are therefore ranked by GP
    number, not by who pressed first. Buttons are assigned to GPs at
    random each round. Returns the fraction of rounds whose FIRST line
    is the first press, and whose whole order is right. Best case: a
    10.0 ms loop with no LED-effect time."""
    rnd = random.Random(seed)
    first_ok = all_ok = 0
    for _ in range(rounds):
        phase = rnd.uniform(0, loop_ms * 1000)
        gps = rnd.sample(range(20), n_ctrl)  # press order k -> GP number
        polls = [math.floor((phase + k * spacing_us) / (loop_ms * 1000))
                 for k in range(n_ctrl)]
        sent = sorted(range(n_ctrl), key=lambda k: (polls[k], gps[k]))
        first_ok += sent[0] == 0
        all_ok += sent == list(range(n_ctrl))
    return first_ok / rounds, all_ok / rounds


# --- Serial link ---------------------------------------------------------

class Host:
    """BuzzAirHive over USB serial; a reader thread timestamps lines."""

    def __init__(self, port):
        self.port = port
        self.q = queue.Queue()
        self.log = []  # (t, obj or str) for everything received
        self.s = None
        self._stop = threading.Event()
        self.open()

    def open(self):
        s = serial.Serial()
        s.port, s.baudrate, s.timeout = self.port, 115200, 0.05
        s.dtr = s.rts = False  # do not reset the board
        s.open()
        self.s = s
        self._stop.clear()
        self.t = threading.Thread(target=self._reader, daemon=True)
        self.t.start()

    def close(self):
        self._stop.set()
        self.t.join(2)
        self.s.close()

    def _reader(self):
        buf = b""
        while not self._stop.is_set():
            try:
                # Read what is there (or wait for 1 byte): read(4096) would
                # sit on short lines until the timeout and skew timings.
                chunk = self.s.read(self.s.in_waiting or 1)
            except serial.SerialException:
                return
            if not chunk:
                continue
            buf += chunk
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                now = time.perf_counter()
                line = raw.decode(errors="replace").strip()
                if not line:
                    continue
                try:
                    obj = json.loads(line)
                except ValueError:
                    obj = line
                self.q.put((now, obj))

    def send(self, obj):
        data = obj if isinstance(obj, (bytes, bytearray)) else (json.dumps(obj) + "\n").encode()
        self.s.write(data)
        self.s.flush()
        return time.perf_counter()

    def drain(self):
        out = []
        while True:
            try:
                out.append(self.q.get_nowait())
            except queue.Empty:
                return out

    def lines(self, timeout):
        """Yield (t, obj) until timeout seconds pass with nothing new."""
        end = time.perf_counter() + timeout
        while time.perf_counter() < end:
            try:
                item = self.q.get(timeout=0.05)
            except queue.Empty:
                continue
            yield item

    def wait_for(self, pred, timeout):
        collected = []
        end = time.perf_counter() + timeout
        while time.perf_counter() < end:
            try:
                t, obj = self.q.get(timeout=0.05)
            except queue.Empty:
                continue
            collected.append((t, obj))
            if pred(obj):
                return (t, obj), collected
        return None, collected

    def cmd(self, obj, reply_key, timeout=3):
        self.drain()
        self.send(obj)
        hit, _ = self.wait_for(lambda o: isinstance(o, dict) and o.get("buzzair") == reply_key, timeout)
        return hit[1] if hit else None

    def status(self):
        return self.cmd({"buzzair": "status"}, "status")


def judge(type_, payload):
    return {"type": type_, "timestamp": int(time.time() * 1000), "payload": payload}


def armed(window_id, failed=()):
    return judge("WINDOW_STATE", {"windowId": window_id, "windowState": "ARMED",
                                  "isSteal": False, "earlyBuzzPenalty": False,
                                  "failedControllers": list(failed)})


RESET = judge("RESET", {})


# --- Tests ---------------------------------------------------------------

class Suite:
    def __init__(self, host, quick):
        self.h = host
        self.quick = quick
        self.results = []
        self.ids = []
        self.meta = {}

    def record(self, name, passed, criteria, stats, notes=""):
        r = {"test": name, "pass": bool(passed), "criteria": criteria,
             "stats": stats, "notes": notes}
        self.results.append(r)
        print(f"  -> {'PASS' if passed else 'FAIL'}  {name}: {criteria}")
        return r

    def alive_ids(self):
        st = self.h.status()
        return [c["id"] for c in st["controllers"] if c.get("health") == "alive"], st

    def run_test(self, body, timeout):
        """Send a test command; return (test_result, every line seen)."""
        self.h.drain()
        self.h.send(body)
        hit, lines = self.h.wait_for(
            lambda o: isinstance(o, dict) and o.get("buzzair") in ("test_result", "error"),
            timeout)
        if hit is None:
            self.h.send({"buzzair": "test", "mode": "stop"})
            hit, more = self.h.wait_for(
                lambda o: isinstance(o, dict) and o.get("buzzair") == "test_result", 5)
            lines += more
        # Let the last fairness window close and print.
        lines += list(self.h.lines(0.3))
        return (hit[1] if hit else None), lines

    # preflight -------------------------------------------------------
    def t_preflight(self):
        print("[preflight]")
        st = self.h.status()
        labelled = st["controllers"]
        alive = [c for c in labelled if c.get("health") == "alive"]
        chans = {c.get("channel") for c in alive}
        self.ids = [c["id"] for c in alive]
        self.meta = {"host_fw": st["fw"], "channel": st["channel"],
                     "press_rate": st.get("press_rate", 1),
                     "host_uptime_s": st["uptime_s"],
                     "controllers": [{k: c.get(k) for k in ("id", "mac", "fw", "rssi", "channel")}
                                     for c in labelled]}
        ok = (st.get("ready") and len(alive) >= 2 and chans == {st["channel"]}
              and fw_tuple(st["fw"]) >= (0, 6, 1))
        return self.record("preflight", ok,
                           "ready, >= 2 controllers alive, all on the Hive's channel, Hive fw >= 0.6.1",
                           {"alive": len(alive), "labelled": len(labelled),
                            "channel": st["channel"], "ready": st.get("ready")})

    # serial robustness -------------------------------------------------
    def t_serial(self):
        print("[serial]")
        before = self.h.status()["uptime_s"]
        junk = [b"\n", b"hello\n", b"{not json\n", b"{}\n", b'{"type":"NOPE"}\n',
                b'{"event":"NOPE"}\n', b'{"buzzair":"nope"}\n', b"x" * 2000 + b"\n",
                b"\x00\xff\xfe garbage\n", b'{"type":"WINDOW_STATE","payload":null}\n',
                b'{"event":"CLOCK_START","durationMs":"abc"}\n',
                b'{"event":"CLOCK_STOP"}\n']
        for j in junk:
            self.h.send(j)
            time.sleep(0.05)
        replies_ok = 0
        reopen_n = 10
        for _ in range(reopen_n):
            self.h.close()
            time.sleep(0.2)
            self.h.open()
            st = self.h.status()
            replies_ok += st is not None
        after = self.h.status()
        no_reset = after is not None and after["uptime_s"] >= before
        # USB round trip: laptop write -> BuzzAirHive reply line.
        rtt = []
        for _ in range(50):
            self.h.drain()
            t0 = self.h.send({"buzzair": "labels"})
            hit, _ = self.h.wait_for(lambda o: isinstance(o, dict) and o.get("buzzair") == "labels", 2)
            if hit:
                rtt.append((hit[0] - t0) * 1000)
        ok = no_reset and replies_ok == reopen_n
        return self.record("serial", ok,
                           f"{len(junk)} bad lines + {reopen_n} port re-opens: no reset, replies every time",
                           {"bad_lines": len(junk), "reopens": reopen_n,
                            "replies": replies_ok, "uptime_before_s": before,
                            "uptime_after_s": after and after["uptime_s"],
                            "usb_round_trip_ms": dist(rtt)})

    # radio soak --------------------------------------------------------
    def _soak(self, name, count, interval, criteria_extra=""):
        before = {c["id"]: c for c in self.h.status()["controllers"]}
        res, _ = self.run_test({"buzzair": "test", "mode": "soak", "count": count,
                                "interval_ms": interval},
                               count * interval * 1.6 / 1000 + 20)
        if not res or res.get("buzzair") != "test_result":
            return self.record(name, False, "test ran", {"result": res})
        ctrls = res["controllers"]
        # Controller-side drops (send queue full / out of attempts) come
        # in HELLOs every 5 s: wait one period for fresh counters.
        time.sleep(6)
        after = {c["id"]: c for c in self.h.status()["controllers"]}
        ctrl_drops = {i: after[i].get("tx_drops", 0) - before[i].get("tx_drops", 0)
                      for i in after if i in before}
        sent = sum(c["sent"] for c in ctrls)
        lost = sum(max(0, c["lost"]) for c in ctrls)
        stats = {"controllers": len(ctrls), "per_controller": count,
                 "interval_ms": interval, "sent": sent, "received": sent - lost,
                 "lost": lost, "loss_upper95": loss_upper(lost, sent),
                 "retried": sum(c["retried"] for c in ctrls),
                 "max_attempt": max(c["max_attempt"] for c in ctrls),
                 "age_max_us": max(c["age_max_us"] for c in ctrls),
                 "rssi_min": min(c["rssi_min"] for c in ctrls),
                 "controller_drops": sum(max(0, v) for v in ctrl_drops.values()),
                 "press_mbps": {i: after[i].get("press_mbps") for i in after},
                 "raw": ctrls}
        print(f"      lost {lost} of {sent} ({stats['controller_drops']} dropped on the controllers), "
              f"retried {stats['retried']}, "
              f"max attempt {stats['max_attempt']}; lost by controller: "
              + (", ".join(f"{c['id']}={c['lost']}" for c in ctrls if c["lost"]) or "none"))
        return self.record(name, lost == 0,
                           f"0 of {sent} presses lost{criteria_extra}", stats)

    def t_soak(self):
        print("[soak]")
        return self._soak("soak", 500 if self.quick else 3000, 10)

    def t_burst(self):
        print("[burst]")
        return self._soak("burst", 300 if self.quick else 1000, 2,
                          " (every controller ~2 ms apart, all at once)")

    # end to end --------------------------------------------------------
    def t_e2e(self):
        print("[e2e]")
        count = 200 if self.quick else 1000
        self.h.send(RESET)
        self.h.send(armed("suite-e2e"))
        time.sleep(0.3)
        res, lines = self.run_test({"buzzair": "test", "mode": "soak", "count": count,
                                    "interval_ms": 60, "e2e": True},
                                   count * 60 * 1.6 / 1000 + 20)
        self.h.send(RESET)
        got, same_win, same_win_detail = {}, {}, []
        lat_first, lat_all, win_sizes = [], [], []
        for _, o in lines:
            if not isinstance(o, dict):
                continue
            if "controllerId" in o:
                got[o["controllerId"]] = got.get(o["controllerId"], 0) + 1
            elif o.get("buzzair") == "dropped" and o.get("reason") == "same_window":
                # Hive 1.9.4+: a second press from one controller inside
                # one fairness window, dropped by design (as on the Pico).
                same_win[o["id"]] = same_win.get(o["id"], 0) + 1
                same_win_detail.append({"id": o["id"], "seq": o.get("seq"),
                                        "age_us": o.get("age_us")})
            elif o.get("buzzair") == "window":
                ps = o["presses"]
                win_sizes.append(len(ps))
                if ps and "lat_us" in ps[0]:
                    lat_first.append(ps[0]["lat_us"] / 1000)
                    lat_all += [p["lat_us"] / 1000 for p in ps]
        if not res or res.get("buzzair") != "test_result":
            return self.record("e2e", False, "test ran", {"result": res})
        ctrls = {c["id"]: c for c in res["controllers"]}
        per = {i: {"sent": c["sent"], "radio_received": c["received"],
                   "lines": got.get(i, 0), "same_window": same_win.get(i, 0)}
               for i, c in ctrls.items()}
        sent = sum(p["sent"] for p in per.values())
        lines_n = sum(p["lines"] for p in per.values())
        # Every press is a line, or (rarely) a press the Hive reported as a
        # second one from that controller in the same window.
        exact = all(p["lines"] + p["same_window"] == p["sent"] for p in per.values())
        extra = sorted(set(got) - set(ctrls))
        stats = {"sent": sent, "controllerId_lines": lines_n, "per_controller": per,
                 "same_window_drops": same_win_detail,
                 "unexpected_ids": extra, "windows": len(win_sizes),
                 "multi_press_windows": sum(1 for w in win_sizes if w > 1),
                 "latency_first_ms": dist(lat_first), "latency_all_ms": dist(lat_all),
                 "missing_upper95": loss_upper(sent - lines_n, sent)}
        return self.record("e2e", exact and not extra,
                           f"every one of {sent} presses -> exactly one controllerId line (or a reported "
                           "same-window drop), no strays",
                           stats)

    # lockout -----------------------------------------------------------
    def t_lockout(self):
        print("[lockout]")
        count = 100 if self.quick else 300
        locked = self.ids[0]
        self.h.send(RESET)
        self.h.send(armed("suite-lock", failed=[locked]))
        time.sleep(0.3)
        res, lines = self.run_test({"buzzair": "test", "mode": "soak", "count": count,
                                    "interval_ms": 60, "e2e": True},
                                   count * 60 * 1.6 / 1000 + 20)
        got, dropped = {}, {}
        for _, o in lines:
            if isinstance(o, dict) and "controllerId" in o:
                got[o["controllerId"]] = got.get(o["controllerId"], 0) + 1
            elif isinstance(o, dict) and o.get("buzzair") == "dropped" and o.get("reason") == "failed":
                dropped[o["id"]] = dropped.get(o["id"], 0) + 1
        # After RESET the locked controller must get through again.
        self.h.send(RESET)
        time.sleep(0.3)
        res2, lines2 = self.run_test({"buzzair": "test", "mode": "soak", "count": 20,
                                      "interval_ms": 60, "e2e": True}, 20)
        after = sum(1 for _, o in lines2 if isinstance(o, dict) and o.get("controllerId") == locked)
        self.h.send(RESET)
        if not res:
            return self.record("lockout", False, "test ran", {})
        sent = {c["id"]: c["sent"] for c in res["controllers"]}
        others_ok = all(got.get(i, 0) == n for i, n in sent.items() if i != locked)
        locked_ok = got.get(locked, 0) == 0 and dropped.get(locked, 0) == sent.get(locked)
        stats = {"locked_id": locked, "sent": sent, "lines": got, "dropped_failed": dropped,
                 "locked_lines_after_reset": after}
        return self.record("lockout", others_ok and locked_ok and after == 20,
                           f"locked {locked}: 0 lines, all {sent.get(locked)} dropped; others all through; "
                           "after RESET locked controller passes again", stats)

    # ordering ----------------------------------------------------------
    def t_order(self):
        print("[order]")
        spacings = [5000, 2000, 1000, 500, 250]
        rounds = 50 if self.quick else 200
        n = len(self.ids)
        rows = []
        ok_all = True
        self.h.send(RESET)
        self.h.send(armed("suite-order"))
        time.sleep(0.3)
        for sp in spacings:
            # Everyone in a tie must fit in the 15 ms fairness window, so
            # wide spacings use the first k controllers instead of skipping.
            k = min(n, (15000 - 1) // sp + 1)
            res, lines = self.run_test({"buzzair": "test", "mode": "tie", "rounds": rounds,
                                        "spacing_us": sp, "ids": self.ids[:k], "e2e": True},
                                       rounds * 0.5 + 20)
            # Rebuild each round from what the Pi would read.
            per_round, cur = [], None
            for _, o in lines:
                if not isinstance(o, dict):
                    continue
                if o.get("buzzair") == "tie_fire":
                    cur = {"order": o["order"], "lines": []}
                    per_round.append(cur)
                elif "controllerId" in o and cur is not None:
                    cur["lines"].append(o["controllerId"])
            complete = [r for r in per_round if sorted(r["lines"]) == sorted(r["order"])]
            first_ok = sum(1 for r in complete if r["lines"][0] == r["order"][0])
            all_ok = sum(1 for r in complete if r["lines"] == r["order"])
            missing = sum(1 for r in per_round if len(set(r["lines"])) < len(r["order"]))
            nc = len(complete)
            pico_first, pico_all = pico_model(k, sp)
            row = {"spacing_us": sp, "controllers": k, "rounds": len(per_round), "complete": nc,
                   "incomplete": missing,
                   "first_correct": first_ok, "first_rate": first_ok / nc if nc else None,
                   "first_ci95": wilson(first_ok, nc),
                   "order_correct": all_ok, "order_rate": all_ok / nc if nc else None,
                   "order_ci95": wilson(all_ok, nc),
                   "host_correct": res and res.get("correct"),
                   "err_avg_us": res and res.get("err_avg_us"),
                   "err_max_us": res and res.get("err_max_us"),
                   "pico_first_rate": pico_first, "pico_order_rate": pico_all}
            rows.append(row)
            print(f"     {sp:>5} us, {k:>2} ctrl: first {first_ok}/{nc}, order {all_ok}/{nc}, "
                  f"incomplete {missing} "
                  f"(wired model: first {pico_first:.0%}, order {pico_all:.0%})")
            if sp >= 2000 and (not nc or first_ok / nc < 0.99):
                ok_all = False
        self.h.send(RESET)
        return self.record("order", ok_all,
                           "first press reported first in >= 99 % of rounds at >= 2 ms spacing",
                           {"controllers": n, "rows": rows})

    # state sync --------------------------------------------------------
    def t_state(self):
        print("[state]")
        trials = 3 if self.quick else 5
        times = []
        for k in range(trials):
            self.h.send(armed(f"suite-state-{k}"))
            t0 = time.perf_counter()
            st = self.h.status()
            target = st["round"]
            done = None
            while time.perf_counter() - t0 < 15:
                st = self.h.status()
                rs = [c.get("round") for c in st["controllers"] if c.get("health") == "alive"]
                if rs and all(r == target for r in rs):
                    done = time.perf_counter() - t0
                    break
                time.sleep(0.5)
            times.append(done)
            self.h.send(RESET)
            time.sleep(1)
        ok = all(t is not None for t in times)
        return self.record("state", ok,
                           "every controller reports the Hive's round within 15 s (HELLO is every 5 s, "
                           "so this bounds reporting, not the < 0.5 s beacon catch-up)",
                           {"trials": trials, "seconds": times,
                            "max_s": max((t for t in times if t is not None), default=None)})

    # clock -------------------------------------------------------------
    def t_clock(self):
        print("[clock]")
        trials = 3 if self.quick else 10
        errs = []
        for _ in range(trials):
            self.h.drain()
            t0 = self.h.send({"event": "CLOCK_START", "durationMs": 2000})
            hit, _ = self.h.wait_for(lambda o: isinstance(o, dict) and o.get("event") == "CLOCK_EXPIRED", 5)
            errs.append(None if hit is None else (hit[0] - t0) * 1000 - 2000)
        good = [e for e in errs if e is not None]
        ok = len(good) == trials and max(abs(e) for e in good) <= 20
        return self.record("clock", ok,
                           f"{trials}x CLOCK_START 2000 ms -> CLOCK_EXPIRED within +/- 20 ms (laptop-measured, incl. USB)",
                           {"trials": trials, "error_ms": dist(good), "raw_ms": errs})

    # channel move ------------------------------------------------------
    def _move(self, ch):
        self.h.cmd({"buzzair": "set_channel", "channel": ch, "keep_mode": True}, "channel")
        t0 = time.perf_counter()
        while time.perf_counter() - t0 < 40:
            st = self.h.status()
            cs = [c for c in st["controllers"] if c["id"] in self.ids]
            if cs and all(c.get("health") == "alive" and c.get("channel") == ch for c in cs):
                return time.perf_counter() - t0
            time.sleep(0.5)
        return None

    def t_channel(self):
        print("[channel]")
        home = self.meta["channel"]
        other = 11 if home != 11 else 1
        t_out = self._move(other)
        soak = None
        if t_out is not None:
            res, _ = self.run_test({"buzzair": "test", "mode": "soak", "count": 200,
                                    "interval_ms": 10}, 30)
            soak = res and {"sent": sum(c["sent"] for c in res["controllers"]),
                            "lost": sum(max(0, c["lost"]) for c in res["controllers"])}
        t_back = self._move(home)
        ok = (t_out is not None and t_back is not None and soak and soak["lost"] == 0
              and t_out <= 20 and t_back <= 20)
        return self.record("channel", ok,
                           f"ch {home} -> {other} -> {home}: every controller back within 20 s "
                           "(seen via HELLO, every 5 s), 0 lost on the new channel",
                           {"from": home, "to": other, "move_s": t_out, "back_s": t_back,
                            "soak_on_new_channel": soak})

    # wrap up -----------------------------------------------------------
    def t_final(self):
        st = self.h.status()
        reboots = sum(c.get("reboots", 0) for c in st["controllers"])
        self.meta["final_status"] = st
        ok = st["uptime_s"] >= self.meta["host_uptime_s"] and reboots == 0
        return self.record("stability", ok,
                           "no BuzzAirHive or controller reboot during the run",
                           {"host_uptime_s": st["uptime_s"], "controller_reboots": reboots,
                            "lost_total": sum(c.get("lost", 0) for c in st["controllers"]),
                            "dups_total": sum(c.get("dups", 0) for c in st["controllers"])})


# --- Report ----------------------------------------------------------------

def fmt(x, nd=1):
    if x is None:
        return "—"
    if isinstance(x, float):
        return f"{x:.{nd}f}"
    return str(x)


def report_md(suite, started, elapsed):
    m = suite.meta
    R = {r["test"]: r for r in suite.results}
    out = []
    out.append(f"# BuzzAir integrity run — {started:%Y-%m-%d %H:%M}\n")
    out.append("Generated by `tools/integrity_suite.py`"
               f"{' --quick' if suite.quick else ''}. What each test proves and the "
               "pass criteria: `docs/integrity-tests.md`.\n")
    out.append(f"- BuzzAirHive fw {m.get('host_fw')}, channel {m.get('channel')}, "
               f"press rate {m.get('press_rate', 1)} Mbps; "
               f"run time {elapsed/60:.1f} min")
    for c in m.get("controllers", []):
        out.append(f"- Controller `{c['id']}` {c['mac']} fw {c.get('fw')}, RSSI {c.get('rssi')} dBm")
    passed = sum(r["pass"] for r in suite.results)
    out.append(f"\n**{passed} / {len(suite.results)} tests passed.**\n")
    out.append("| Test | Result | Criteria |\n| --- | --- | --- |")
    for r in suite.results:
        out.append(f"| {r['test']} | {'PASS' if r['pass'] else '**FAIL**'} | {r['criteria']} |")

    def sec(name, lines):
        if name in R:
            out.append(f"\n## {name}\n")
            out.extend(lines(R[name]["stats"]))

    def soak_lines(s):
        if "sent" not in s:
            return [f"No result: `{json.dumps(s)}`"]
        return [f"| | |\n| --- | --- |",
                f"| Controllers × presses | {s['controllers']} × {s['per_controller']} "
                f"({s['interval_ms']} ms mean interval) |",
                f"| Sent / received / lost | {s['sent']} / {s['received']} / {s['lost']} |",
                f"| Loss rate, 95 % upper bound | {s['loss_upper95']*100:.3f} % |",
                f"| Presses that needed a resend | {s['retried']} (max attempt {s['max_attempt']}) |",
                f"| Worst press→send delay | {s['age_max_us']/1000:.1f} ms |",
                f"| Weakest signal | {s['rssi_min']} dBm |"]
    sec("soak", soak_lines)
    sec("burst", soak_lines)

    def e2e_lines(s):
        if "sent" not in s:
            return [f"No result: `{json.dumps(s)}`"]
        L = [f"{s['sent']} synthetic presses → {s['controllerId_lines']} `controllerId` lines "
             f"in {s['windows']} fairness windows ({s['multi_press_windows']} with more than one "
             f"press). Missing-line rate, 95 % upper bound: {s['missing_upper95']*100:.3f} %.\n",
             "| Controller | Sent | Radio received | Lines to Pi |\n| --- | --- | --- | --- |"]
        for i, p in sorted(s["per_controller"].items()):
            L.append(f"| `{i}` | {p['sent']} | {p['radio_received']} | {p['lines']} |")
        d = s["latency_first_ms"]
        if d:
            L.append("\nPress → `controllerId` line written (BuzzAirHive clock; includes radio, "
                     "the 15 ms fairness window and serial queueing), ms:\n")
            L.append("| | min | p50 | p95 | p99 | max |\n| --- | --- | --- | --- | --- | --- |")
            L.append(f"| first press of a window | {fmt(d['min'])} | {fmt(d['p50'])} | "
                     f"{fmt(d['p95'])} | {fmt(d['p99'])} | {fmt(d['max'])} |")
            a = s["latency_all_ms"]
            L.append(f"| every press | {fmt(a['min'])} | {fmt(a['p50'])} | {fmt(a['p95'])} | "
                     f"{fmt(a['p99'])} | {fmt(a['max'])} |")
        return L
    sec("e2e", e2e_lines)

    def lock_lines(s):
        if "sent" not in s:
            return ["No result."]
        return [f"Controller `{s['locked_id']}` listed in `failedControllers`.\n",
                "| Controller | Sent | Lines to Pi | Dropped (failed) |\n| --- | --- | --- | --- |"] + \
               [f"| `{i}` | {n} | {s['lines'].get(i, 0)} | {s['dropped_failed'].get(i, 0)} |"
                for i, n in sorted(s["sent"].items())] + \
               [f"\nAfter `RESET`: {s['locked_lines_after_reset']} / 20 presses from `{s['locked_id']}` "
                "reached the Pi."]
    sec("lockout", lock_lines)

    def order_lines(s):
        L = [f"Up to {s['controllers']} controllers fire in a random order, a fixed spacing apart "
             "(wide spacings use fewer, so a round fits the 15 ms fairness window). "
             "\"First right\" = the Pi's first `controllerId` line is the controller that "
             "pressed first (the one the judge accepts). The wired column is a model of the "
             "Buzz Pico's 10 ms polling loop (best case), not a measurement.\n",
             "| Spacing | Controllers | Rounds | First right (BuzzAir) | 95 % CI | Whole order right | "
             "Wired Pico, first right | Wired, whole order | Avg / max timing error |",
             "| --- | --- | --- | --- | --- | --- | --- | --- | --- |"]
        for r in s["rows"]:
            lo, hi = r["first_ci95"]
            inc = f" (+{r['incomplete']} incomplete)" if r["incomplete"] else ""
            L.append(f"| {r['spacing_us']/1000:g} ms | {r.get('controllers', s['controllers'])} | {r['complete']}{inc} | "
                     f"{fmt(r['first_rate'] and r['first_rate']*100)} % | {lo*100:.1f}–{hi*100:.1f} % | "
                     f"{fmt(r['order_rate'] and r['order_rate']*100)} % | "
                     f"{r['pico_first_rate']*100:.0f} % | {r['pico_order_rate']*100:.0f} % | "
                     f"{fmt(r['err_avg_us'] and r['err_avg_us']/1000, 2)} / "
                     f"{fmt(r['err_max_us'] and r['err_max_us']/1000, 1)} ms |")
        return L
    sec("order", order_lines)

    sec("state", lambda s: [f"Seconds until every controller reported the new round: "
                            f"{', '.join(fmt(t) for t in s.get('seconds', []))} (max {fmt(s.get('max_s'))})."])
    sec("clock", lambda s: [f"CLOCK_EXPIRED error vs 2000 ms, laptop-measured: "
                            f"p50 {fmt(s['error_ms'].get('p50'))} ms, max {fmt(s['error_ms'].get('max'))} ms, "
                            f"min {fmt(s['error_ms'].get('min'))} ms ({s['trials']} runs)."])
    def chan_lines(s):
        k = s["soak_on_new_channel"] or {}
        return [f"Channel {s['from']} → {s['to']}: every controller back in {fmt(s['move_s'])} s; "
                f"soak there: {k.get('lost', '—')} lost of {k.get('sent', '—')}; back to "
                f"{s['from']} in {fmt(s['back_s'])} s."]
    sec("channel", chan_lines)
    sec("serial", lambda s: [f"{s['bad_lines']} malformed / unknown lines, {s['reopens']} port "
                             f"re-opens: {s['replies']} / {s['reopens']} status replies, uptime "
                             f"{s['uptime_before_s']} → {s['uptime_after_s']} s (no reset). "
                             f"USB round trip (laptop → BuzzAirHive → laptop, 50 runs): p50 "
                             f"{fmt(s['usb_round_trip_ms'].get('p50'))} ms, max "
                             f"{fmt(s['usb_round_trip_ms'].get('max'))} ms."])
    sec("stability", lambda s: [f"Hive uptime {s['host_uptime_s']} s at the end, controller reboots "
                                f"{s['controller_reboots']}; status totals: lost {s['lost_total']}, "
                                f"repeats dropped {s['dups_total']}."])
    return "\n".join(out) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port")
    ap.add_argument("--quick", action="store_true")
    ap.add_argument("--only", help="comma list of tests to run (preflight always runs)")
    ap.add_argument("--report", help="Markdown report path")
    a = ap.parse_args()

    order = ["serial", "soak", "burst", "e2e", "lockout", "order", "state", "clock", "channel"]
    chosen = order if not a.only else [t for t in order if t in a.only.split(",")]
    started = dt.datetime.now()
    t0 = time.perf_counter()
    h = Host(a.port)
    s = Suite(h, a.quick)
    try:
        h.send({"buzzair": "test", "mode": "stop"})
        time.sleep(0.5)
        h.cmd({"buzzair": "clear_stats"}, "stats_cleared", 2)
        if not s.t_preflight()["pass"]:
            print("preflight failed; fix it before running the suite")
        else:
            for name in chosen:
                try:
                    getattr(s, "t_" + name)()
                except Exception as e:  # keep going; record the failure
                    s.record(name, False, "test ran", {"exception": repr(e)})
            s.t_final()
    finally:
        try:
            h.send(RESET)
            h.send({"buzzair": "test", "mode": "stop"})
        finally:
            h.close()
    elapsed = time.perf_counter() - t0

    stamp = started.strftime("%Y%m%d-%H%M%S")
    os.makedirs(os.path.join(ROOT, "tests", "results"), exist_ok=True)
    jpath = os.path.join(ROOT, "tests", "results", f"integrity-{stamp}.json")
    with open(jpath, "w") as f:
        json.dump({"started": started.isoformat(), "elapsed_s": elapsed, "quick": a.quick,
                   "meta": s.meta, "results": s.results}, f, indent=1)
    rpath = a.report or os.path.join(ROOT, "docs", "test-reports",
                                     f"{started:%Y-%m-%d}-integrity{'-quick' if a.quick else ''}.md")
    if not a.report and os.path.exists(rpath):  # second run that day: keep the first
        rpath = rpath[:-3] + f"-{started:%H%M}.md"
    os.makedirs(os.path.dirname(rpath), exist_ok=True)
    with open(rpath, "w", encoding="utf-8") as f:
        f.write(report_md(s, started, elapsed))
    passed = sum(r["pass"] for r in s.results)
    print(f"\n{passed}/{len(s.results)} passed. JSON: {jpath}\nReport: {rpath}")
    return 0 if passed == len(s.results) else 1


if __name__ == "__main__":
    sys.exit(main())
