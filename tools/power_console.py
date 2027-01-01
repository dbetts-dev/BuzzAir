#!/usr/bin/env python3
"""BuzzAir Power Console: a live graph and stats page for the INA228
power meter (board #17, docs/power-meter.md).

  py tools\\power_console.py COM43            live, opens the browser
  py tools\\power_console.py COM43 --no-browser --http-port 8770
  py tools\\power_console.py --replay docs\\test-reports\\power-x.csv
  py tools\\power_console.py --demo           fake meter, no hardware

The page runs on this PC only (127.0.0.1) and talks to the meter over
USB, so the meter's radio stays off. The port is opened without
toggling DTR/RTS (no reset) and reopened if USB drops.

On the page: live current and voltage graphs, the key numbers for the
window shown, drag on a graph to measure a stretch, M (or the Mark
button) to start a named segment such as "idle" or "armed", and
Record to save everything to docs/test-reports/. Needs pyserial.
"""
import argparse
import json
import math
import os
import random
import threading
import time
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

HERE = os.path.dirname(os.path.abspath(__file__))
PAGE = os.path.join(HERE, "power_console.html")
REPORTS = os.path.normpath(os.path.join(HERE, "..", "docs", "test-reports"))
# Fields kept per sample, in this order, for the page.
FIELDS = ("t", "ma", "peak", "min", "v", "mw", "mah", "mwh",
          # channel B, a second INA228 at 0x41 (meter fw 3.1+)
          "ma2", "peak2", "min2", "v2", "mw2", "mah2", "mwh2")
CSV_NAMES = {"t_s": "t", "mA": "ma", "peak_mA": "peak", "min_mA": "min",
             "V": "v", "mW": "mw", "mAh": "mah", "mWh": "mwh",
             "B_mA": "ma2", "B_peak_mA": "peak2", "B_min_mA": "min2",
             "B_V": "v2", "B_mW": "mw2", "B_mAh": "mah2", "B_mWh": "mwh2"}
# Meter CSV headers by column count (fw 2.x, fw 1.x).
KNOWN_HEADERS = {
    19: "t_s,mA,peak_mA,V,avg10_mA,peak10_mA,mAh,min_mA,mW,mWh,B_mA,B_peak_mA,"
        "B_V,B_avg10_mA,B_peak10_mA,B_mAh,B_min_mA,B_mW,B_mWh",
    10: "t_s,mA,peak_mA,V,avg10_mA,peak10_mA,mAh,min_mA,mW,mWh",
    7: "t_s,mA,peak_mA,V,avg10_mA,peak10_mA,mAh",
}
KEEP_LOG = 400
MAX_SEND = 20000  # samples per poll; the page asks again for the rest


class Store:
    """Everything the page shows, guarded by one lock."""

    def __init__(self, source):
        self.lock = threading.Lock()
        self.source = source
        self.connected = False
        self.info = {}
        self.cols = {f: [] for f in FIELDS}
        self.base = 0        # sample index of cols[...][0] (after clear)
        self.epoch = 0       # bumps on clear so the page refetches
        self.marks = []      # {"t": s, "label": str}
        self.log = []        # (host time, text)
        self.header = None   # meter's CSV column names
        self.rec = None      # open file while recording
        self.rec_path = None
        self.last_rx = 0.0
        self.t_off = 0.0     # keeps time increasing if the meter resets
        self.mah_off = 0.0
        self.mwh_off = 0.0
        self.last_t = None
        self.wait_reset = 0.0  # after Reset: drop rows until the meter says so

    # --- meter input ---------------------------------------------------
    def note(self, text):
        with self.lock:
            self.log.append((time.time(), text))
            del self.log[:-KEEP_LOG]

    def line(self, line):
        """One line from the meter (or a replayed file)."""
        line = line.strip()
        if not line:
            return
        self.last_rx = time.time()
        if line.startswith("#"):
            self._comment(line)
            with self.lock:
                if self.rec:
                    self.rec.write(line + "\n")
            return
        if line.startswith("t_s"):
            with self.lock:
                self.header = line.split(",")
            return
        if not self.header:
            # Attached to a meter that is already running: it printed its
            # header at boot. Assume the known one from the field count.
            n = line.count(",") + 1
            if n in KNOWN_HEADERS:
                with self.lock:
                    self.header = KNOWN_HEADERS[n].split(",")
            else:
                return
        if self.wait_reset:
            if time.time() - self.wait_reset < 2.0:
                return  # lines sent before the meter saw 'r'
            self.wait_reset = 0.0
        parts = line.split(",")
        if len(parts) != len(self.header):
            return
        row = {}
        for name, val in zip(self.header, parts):
            key = CSV_NAMES.get(name)
            if key:
                try:
                    row[key] = float(val)
                except ValueError:
                    row[key] = None
        if row.get("t") is None or row.get("ma") is None:
            return
        self.add(row)
        with self.lock:
            if self.rec:
                self.rec.write(self._csv(row) + "\n")

    def _comment(self, line):
        text = line[1:].strip()
        if text.startswith("reset"):
            self.wait_reset = 0.0
        if text.startswith("info,"):
            info = {}
            for kv in text.split(",")[1:]:
                if "=" in kv:
                    k, v = kv.split("=", 1)
                    info[k.strip()] = v.strip()
            with self.lock:
                self.info.update(info)
            return
        if text.startswith("mark,"):  # from a recorded file
            try:
                _, t, label = text.split(",", 2)
                with self.lock:
                    self.marks.append({"t": float(t), "label": label})
            except ValueError:
                pass
            return
        if text.startswith("10s:"):
            # "... die 31.2 C, 581 conv/s, 0 late" (fw 2.0)
            got = {}
            for part in text.split(","):
                w = part.split()
                if len(w) >= 2 and w[0] == "die":
                    got["temp_C"] = w[1]
                elif len(w) == 2 and w[1] == "conv/s":
                    got["conv_s"] = w[0]
                elif len(w) == 2 and w[1] == "late":
                    got["late"] = w[0]
            with self.lock:
                self.info.update(got)
        self.note(text)

    def add(self, row):
        """Add a sample. If the meter restarts (time goes back), carry
        on from where it was so the graph and mAh stay continuous."""
        with self.lock:
            t = row["t"]
            if self.last_t is not None and t + self.t_off < self.last_t - 0.5:
                self.t_off = self.last_t
                self.mah_off = self.cols["mah"][-1] or 0.0 if self.cols["mah"] else 0.0
                self.mwh_off = self.cols["mwh"][-1] or 0.0 if self.cols["mwh"] else 0.0
                self.log.append((time.time(), "meter restarted its clock; "
                                 "continuing from %.1f s" % self.t_off))
            row["t"] = t + self.t_off
            if row.get("mah") is not None:
                row["mah"] += self.mah_off
            if row.get("mwh") is not None:
                row["mwh"] += self.mwh_off
            if row.get("mw") is None and row.get("v") is not None:
                row["mw"] = row["ma"] * row["v"]
            if row.get("mw2") is None and None not in (row.get("ma2"), row.get("v2")):
                row["mw2"] = row["ma2"] * row["v2"]
            self.last_t = row["t"]
            for f in FIELDS:
                self.cols[f].append(row.get(f))

    def _csv(self, row):
        out = []
        for f in FIELDS:
            v = row.get(f)
            out.append("" if v is None else ("%.4f" % v).rstrip("0").rstrip("."))
        return ",".join(out)

    # --- page actions --------------------------------------------------
    def clear(self, wait=False):
        with self.lock:
            self.wait_reset = time.time() if wait else 0.0
            n = len(self.cols["t"])
            self.base += n
            self.cols = {f: [] for f in FIELDS}
            self.marks = []
            self.epoch += 1
            self.t_off = self.mah_off = self.mwh_off = 0.0
            self.last_t = None

    def mark(self, label):
        with self.lock:
            t = self.cols["t"][-1] if self.cols["t"] else 0.0
            m = {"t": t, "label": label[:60] or "mark"}
            self.marks.append(m)
            if self.rec:
                self.rec.write("# mark,%.2f,%s\n" % (t, m["label"]))
        return m

    def record(self, on, label="run"):
        with self.lock:
            if on and not self.rec:
                os.makedirs(REPORTS, exist_ok=True)
                safe = "".join(c if c.isalnum() or c in "-_" else "-"
                               for c in label)[:40] or "run"
                stamp = time.strftime("%Y-%m-%d-%H%M%S")
                self.rec_path = os.path.join(
                    REPORTS, "power-%s-%s.csv" % (safe, stamp))
                self.rec = open(self.rec_path, "w", newline="")
                self.rec.write("# BuzzAir power console recording, %s\n"
                               % time.strftime("%Y-%m-%d %H:%M:%S"))
                if self.info:
                    self.rec.write("# info," + ",".join(
                        "%s=%s" % kv for kv in self.info.items()) + "\n")
                # Same names as the meter's own CSV, so power_log.py,
                # spreadsheets and --replay all read it.
                rev = {v: k for k, v in CSV_NAMES.items()}
                self.rec.write(",".join(rev[f] for f in FIELDS) + "\n")
                for m in self.marks:
                    self.rec.write("# mark,%.2f,%s\n" % (m["t"], m["label"]))
            elif not on and self.rec:
                self.rec.close()
                self.rec = None
        return self.rec_path

    def snapshot(self, since, epoch):
        with self.lock:
            if epoch != self.epoch:
                since = self.base
            start = max(since - self.base, 0)
            end = min(len(self.cols["t"]), start + MAX_SEND)
            data = {f: self.cols[f][start:end] for f in FIELDS}
            # Channel B's fields only when there is a channel B.
            has_b = any(x is not None for x in self.cols["ma2"])
            if not has_b:
                for f in FIELDS:
                    if f.endswith("2"):
                        del data[f]
            return {
                "epoch": self.epoch,
                "from": self.base + start,
                "next": self.base + end,
                "more": end < len(self.cols["t"]),
                "data": data,
                "marks": list(self.marks),
                "log": [[t, s] for t, s in self.log[-60:]],
                "status": {
                    "source": self.source,
                    "connected": self.connected,
                    "receiving": time.time() - self.last_rx < 2.5,
                    "info": dict(self.info),
                    "recording": bool(self.rec),
                    "rec_path": self.rec_path,
                    "columns": self.header,
                    "caps": {"record": True, "csv": False, "setup": False, "device": False},
                    "clock": "laptop",
                },
            }


# --- sources --------------------------------------------------------------
def serial_loop(store, port, outbox):
    import serial  # pyserial
    while True:
        try:
            ser = serial.Serial()
            ser.port = port
            ser.baudrate = 115200
            ser.timeout = 0.2
            ser.dtr = ser.rts = False  # don't reset the meter board
            ser.open()
        except Exception as e:  # port missing or busy
            if store.connected or not store.log:
                store.note("can't open %s: %s" % (port, e))
            store.connected = False
            time.sleep(2)
            continue
        store.connected = True
        store.note("connected to %s" % port)
        ser.write(b"i")
        buf = b""
        try:
            while True:
                while outbox:
                    ser.write(outbox.pop(0).encode())
                chunk = ser.read(4096)
                if not chunk:
                    continue
                buf += chunk
                while b"\n" in buf:
                    raw, buf = buf.split(b"\n", 1)
                    store.line(raw.decode(errors="replace"))
        except Exception as e:
            store.note("lost %s: %s" % (port, e))
            store.connected = False
            try:
                ser.close()
            except Exception:
                pass
            time.sleep(1)


def demo_loop(store, outbox):
    """A fake controller: idle with radio bursts, armed with the white
    LED on, now and then a press, and a slowly sagging cell."""
    store.connected = True
    store.note("demo meter: simulated controller, not real data")
    store.line("# info,fw=demo,chip=simulated,ina=1,addr=0x40,shunt_mohm=15.0,"
               "full_scale_A=2.70,line_ms=100,lines=1,temp_C=31.0")
    period = 0.1
    lines_on = True
    t0 = time.time()
    mah = mwh = 0.0
    v_cell = 3.70
    store.line("t_s,mA,peak_mA,V,avg10_mA,peak10_mA,mAh,min_mA,mW,mWh")
    nxt = time.time()
    while True:
        while outbox:
            c = outbox.pop(0)
            if c == "r":
                t0 = time.time()
                mah = mwh = 0.0
                store.line("# reset: time, mAh and mWh back to 0")
            elif c in "fs":
                period = 0.01 if c == "f" else 0.1
                store.line("# info,line_ms=%d" % (period * 1000))
            elif c == "q":
                lines_on = False
            elif c == "g":
                lines_on = True
            elif c == "i":
                store.line("# info,line_ms=%d,temp_C=31.2" % (period * 1000))
            elif c in ("O", "o"):
                store.line("# info,ota=%s,wifi=%s,net=demo-net" % (
                    ("on", "192.168.1.77,rssi=-58,band=5G") if c == "O"
                    else ("off", "off")))
            elif c.startswith("W"):
                store.line('# ota: network "%s" saved' % c[1:].split("\t")[0])
        nxt += period
        time.sleep(max(0.0, nxt - time.time()))
        t = time.time() - t0
        armed = (t % 60) > 40          # 20 s of every minute armed
        base = 107.0 + (38.0 if armed else 0.0)
        samples = []
        for _ in range(max(1, int(period * 600))):
            ma = base + random.gauss(0, 1.5)
            if random.random() < 0.018:   # ESP-NOW TX burst
                ma += random.uniform(15, 70)
            if armed and random.random() < 0.002:  # a press
                ma += 160
            samples.append(ma)
        avg = sum(samples) / len(samples)
        v_cell -= avg * period / 3600 / 700 * 0.6  # rough sag
        v = v_cell - avg * 0.00035 + random.gauss(0, 0.0015)
        mah += avg * period / 3600
        mwh += avg * v * period / 3600
        if int(t / 10) != int((t - period) / 10) and t > 1:
            store.line("# 10s: avg %.2f mA, peak %.1f mA, min %.1f mA, %.3f mAh, "
                       "%.3f V, die 31.0 C, %d conv/s, 0 late"
                       % (avg, max(samples), min(samples), mah, v,
                          random.randint(578, 582)))
        if lines_on:
            store.line("%.2f,%.2f,%.1f,%.3f,,,%.4f,%.1f,%.1f,%.4f" % (
                t, avg, max(samples), v, mah, min(samples), avg * v, mwh))


def replay(store, path):
    with open(path, newline="") as f:
        for line in f:
            store.line(line)
    store.note("replayed %s (%d samples)" % (path, len(store.cols["t"])))


# --- web --------------------------------------------------------------------
def make_handler(store, outbox, live):
    class H(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def _send(self, code, body, ctype="application/json"):
            if isinstance(body, (dict, list)):
                body = json.dumps(body, separators=(",", ":"),
                                  allow_nan=False, default=str)
            if isinstance(body, str):
                body = body.encode()
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            u = urlparse(self.path)
            if u.path in ("/", "/index.html"):
                with open(PAGE, "rb") as f:
                    return self._send(200, f.read(), "text/html; charset=utf-8")
            if u.path == "/api/data":
                q = parse_qs(u.query)
                since = int(q.get("since", ["0"])[0])
                epoch = int(q.get("epoch", ["-1"])[0])
                snap = store.snapshot(since, epoch)
                snap["live"] = live
                # NaN is not JSON: send None instead.
                for f, col in snap["data"].items():
                    snap["data"][f] = [None if (x is None or math.isnan(x))
                                       else x for x in col]
                return self._send(200, snap)
            self._send(404, {"error": "not found"})

        def do_POST(self):
            # Same-origin only: a page on another site can't drive the meter.
            origin = self.headers.get("Origin")
            host = self.headers.get("Host", "")
            if origin and origin.split("://", 1)[-1] != host:
                return self._send(403, {"error": "cross-origin"})
            n = int(self.headers.get("Content-Length", "0") or 0)
            try:
                body = json.loads(self.rfile.read(n) or b"{}")
            except ValueError:
                return self._send(400, {"error": "bad json"})
            u = urlparse(self.path)
            if u.path == "/api/cmd" and live:
                c = str(body.get("c", ""))
                if c not in ("r", "f", "s", "q", "g", "i", "O", "o"):
                    return self._send(400, {"error": "unknown command"})
                if c == "r":
                    store.clear(wait=True)
                outbox.append(c)
                return self._send(200, {"ok": True})
            if u.path == "/api/wifi" and live:
                ssid = str(body.get("ssid", ""))
                pw = str(body.get("pass", ""))
                if not ssid or len(ssid) > 32 or len(pw) > 63 or any(
                        ch in ssid + pw for ch in "\t\r\n"):
                    return self._send(400, {"error": "bad network"})
                outbox.append("W%s\t%s\n" % (ssid, pw))
                outbox.append("i")
                return self._send(200, {"ok": True})
            if u.path == "/api/mark":
                return self._send(200, store.mark(str(body.get("label", ""))))
            if u.path == "/api/record" and live:
                p = store.record(bool(body.get("on")),
                                 str(body.get("label", "run")))
                return self._send(200, {"ok": True, "path": p})
            self._send(404, {"error": "not available"})

    return H


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("port", nargs="?", help="meter serial port, e.g. COM43")
    ap.add_argument("--replay", help="show a saved CSV instead of a meter")
    ap.add_argument("--demo", action="store_true",
                    help="simulated meter, for trying the page")
    ap.add_argument("--http-port", type=int, default=8770)
    ap.add_argument("--no-browser", action="store_true")
    args = ap.parse_args()
    if not (args.port or args.replay or args.demo):
        ap.error("give a serial port (e.g. COM43), --replay FILE or --demo")

    outbox = []
    if args.replay:
        store = Store("replay: " + os.path.basename(args.replay))
        replay(store, args.replay)
        live = False
    elif args.demo:
        store = Store("demo")
        threading.Thread(target=demo_loop, args=(store, outbox),
                         daemon=True).start()
        live = True
    else:
        store = Store(args.port)
        threading.Thread(target=serial_loop, args=(store, args.port, outbox),
                         daemon=True).start()
        live = True

    srv = ThreadingHTTPServer(("127.0.0.1", args.http_port),
                              make_handler(store, outbox, live))
    url = "http://127.0.0.1:%d/" % args.http_port
    print("BuzzAir Power Console on %s  (Ctrl+C to stop)" % url)
    if not args.no_browser:
        threading.Timer(0.5, lambda: webbrowser.open(url)).start()
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    store.record(False)
    print("stopped")


if __name__ == "__main__":
    main()
