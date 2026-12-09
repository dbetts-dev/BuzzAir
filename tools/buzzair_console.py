#!/usr/bin/env python3
"""BuzzAir Console: a live web page for BuzzAirHost on a laptop.

Owns the serial port and serves the console page on this machine only
(127.0.0.1). The page sends {"buzzair":...} lines and sees every line
BuzzAirHost sends, live. Bench and setup use, not show day: on show day
Brian's Pi owns the port. Needs pyserial.

  py tools/buzzair_console.py COM18
  py tools/buzzair_console.py COM18 --http-port 8765 --no-browser

Then open http://localhost:8765. Close the CLI or anything else using
the port first. The port is opened without toggling DTR/RTS, so
BuzzAirHost is not reset; if USB drops, the console reopens it.

Housing tags (the sticker on each board, e.g. "#30") are kept per MAC
in a JSON file next to this script (--tags); BuzzAirHost only knows
MACs and numbers.
"""
import argparse
import collections
import json
import os
import threading
import time
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import serial

HERE = os.path.dirname(os.path.abspath(__file__))
PAGE = os.path.join(HERE, "buzzair_console.html")
KEEP_LINES = 5000


class Link:
    """The serial port plus a numbered log of every line, both ways."""

    def __init__(self, port):
        self.port = port
        self.ser = None
        self.wlock = threading.Lock()
        self.cond = threading.Condition()
        self.lines = collections.deque(maxlen=KEEP_LINES)
        self.seq = 0

    def add(self, direction, line):
        with self.cond:
            self.seq += 1
            self.lines.append({"seq": self.seq, "t": time.time(), "dir": direction, "line": line})
            self.cond.notify_all()

    def since(self, seq):
        with self.cond:
            return [e for e in self.lines if e["seq"] > seq]

    def wait(self, seq, timeout):
        with self.cond:
            self.cond.wait_for(lambda: self.seq > seq, timeout)
            return self.seq

    def send(self, line):
        with self.wlock:
            if self.ser is None:
                raise IOError("port %s is not open" % self.port)
            self.ser.write((line + "\n").encode())
        self.add("out", line)

    def run(self):
        while True:
            try:
                s = serial.Serial()
                s.port, s.baudrate, s.timeout = self.port, 115200, 0.2
                s.dtr = s.rts = False  # don't reset the board
                s.open()
            except serial.SerialException as e:
                self.add("sys", json.dumps({"console": "closed", "port": self.port, "error": str(e)}))
                time.sleep(2)
                continue
            self.ser = s
            self.add("sys", json.dumps({"console": "open", "port": self.port}))
            buf = b""
            try:
                while True:
                    buf += s.read(s.in_waiting or 1)
                    while b"\n" in buf:
                        raw, buf = buf.split(b"\n", 1)
                        line = raw.decode(errors="replace").rstrip("\r")
                        if line:
                            self.add("in", line)
            except (serial.SerialException, OSError) as e:
                self.add("sys", json.dumps({"console": "closed", "port": self.port, "error": str(e)}))
            finally:
                with self.wlock:
                    self.ser = None
                try:
                    s.close()
                except Exception:
                    pass
            time.sleep(2)


def make_handler(link, tags_path):
    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt, *args):
            pass  # keep the terminal quiet

        def reply(self, code, body=b"", ctype="text/plain; charset=utf-8"):
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def body(self):
            n = int(self.headers.get("Content-Length") or 0)
            return self.rfile.read(n).decode("utf-8") if n else ""

        def do_GET(self):
            if self.path in ("/", "/index.html"):
                with open(PAGE, "rb") as f:
                    self.reply(200, f.read(), "text/html; charset=utf-8")
            elif self.path == "/tags":
                data = b"{}"
                if os.path.exists(tags_path):
                    with open(tags_path, "rb") as f:
                        data = f.read()
                self.reply(200, data, "application/json")
            elif self.path.startswith("/events"):
                self.events()
            else:
                self.reply(404, b"not found")

        def events(self):
            # Server-sent events: the backlog after Last-Event-ID, then live.
            seq = int(self.headers.get("Last-Event-ID") or 0)
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Connection", "close")
            self.end_headers()
            self.close_connection = True
            # The port's state first: its "open" line may have left the log.
            state = {"console": "open" if link.ser is not None else "closed", "port": link.port}
            now = {"seq": 0, "t": time.time(), "dir": "sys", "line": json.dumps(state)}
            try:
                self.wfile.write(("data: %s\n\n" % json.dumps(now)).encode())
                while True:
                    for e in link.since(seq):
                        self.wfile.write(("id: %d\ndata: %s\n\n" % (e["seq"], json.dumps(e))).encode())
                        seq = e["seq"]
                    self.wfile.write(b": ping\n\n")
                    self.wfile.flush()
                    link.wait(seq, 15)
            except (ConnectionError, OSError):
                pass

        def do_POST(self):
            if self.path == "/send":
                line = self.body().strip()
                try:
                    json.loads(line)
                except ValueError:
                    self.reply(400, b"not one JSON line")
                    return
                if "\n" in line:
                    self.reply(400, b"one line only")
                    return
                try:
                    link.send(line)
                except IOError as e:
                    self.reply(503, str(e).encode())
                    return
                self.reply(204)
            elif self.path == "/tags":
                try:
                    tags = json.loads(self.body())
                    assert isinstance(tags, dict)
                except (ValueError, AssertionError):
                    self.reply(400, b"tags must be a JSON object")
                    return
                with open(tags_path, "w", encoding="utf-8") as f:
                    json.dump(tags, f, indent=1, sort_keys=True)
                self.reply(204)
            else:
                self.reply(404, b"not found")

    return Handler


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port", help="BuzzAirHost's serial port, e.g. COM18 or /dev/ttyACM0")
    ap.add_argument("--http-port", type=int, default=8765)
    ap.add_argument("--tags", default=os.path.join(HERE, "console_tags.json"),
                    help="housing tags per MAC (JSON)")
    ap.add_argument("--no-browser", action="store_true")
    a = ap.parse_args()

    link = Link(a.port)
    threading.Thread(target=link.run, daemon=True).start()
    srv = ThreadingHTTPServer(("127.0.0.1", a.http_port), make_handler(link, a.tags))
    srv.daemon_threads = True
    url = "http://localhost:%d" % a.http_port
    print("BuzzAir Console on %s (serial %s). Ctrl+C to stop." % (url, a.port))
    if not a.no_browser:
        webbrowser.open(url)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
