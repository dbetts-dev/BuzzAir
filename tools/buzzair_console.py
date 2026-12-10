#!/usr/bin/env python3
"""BuzzAir Console: a live web page for BuzzAirHive, and on the Pi a
bridge that shares BuzzAirHive's port with Brian's game.

Laptop (bench and setup): owns the serial port and serves the console
page on this machine only.

  py tools/buzzair_console.py COM18
  py tools/buzzair_console.py COM18 --http-port 8765 --no-browser

Pi (bridge, see docs/pi-bridge.md): also makes a virtual serial port
for Brian's server (PICO_PORT=/run/buzzair/game) and passes the game
lines through it both ways; the console is served to the LAN.

  python3 tools/buzzair_console.py /dev/ttyACM0 --game-port /run/buzzair/game --listen 0.0.0.0 --no-browser

The port is opened without toggling DTR/RTS, so BuzzAirHive is not
reset; if USB drops, the console reopens it. Needs pyserial.

Housing tags (the sticker on each board, e.g. "#30") are kept per MAC
in a JSON file next to this script (--tags); BuzzAirHive only knows
MACs and numbers.
"""
import argparse
import collections
import json
import os
import socket
import threading
import time
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import serial
from serial.tools import list_ports

HERE = os.path.dirname(os.path.abspath(__file__))
PAGE = os.path.join(HERE, "buzzair_console.html")
KEEP_LINES = 5000

# Commands that never disturb a game: allowed while a round is live and
# under --lock. "test"/"show" are allowed only to stop.
SAFE = {"status", "labels"}
# Judge states that mean a game is under way (setup commands refused).
GAME_ON = {"ARMED", "LOCKED"}
GAME_OFF = {"IDLE", "WAITING"}


def game_line(line):
    """BuzzAirHive line for the game: anything that is not a "buzzair"
    diagnostic (controllerId, event lines). Non-JSON (boot text) stays
    off the game side, as Brian's parser ignores it anyway."""
    try:
        obj = json.loads(line)
    except ValueError:
        return False
    return isinstance(obj, dict) and "buzzair" not in obj


def allowed(obj, game_active, locked):
    """None if a console command may go to BuzzAirHive, else why not."""
    k = obj.get("buzzair")
    if k is None:
        return "game lines come from the game" if game_active else None
    if k in SAFE:
        return None
    stopping = (k == "test" and obj.get("mode") == "stop") or (k == "show" and obj.get("effect") == "stop")
    if stopping:
        return None
    if locked:
        return "console is locked (read-only)"
    if game_active:
        return "a round is in play: setup and tests wait until the game is idle"
    return None


def board_mac(port):
    """The MAC of the board on this port, or None. The ESP32's native
    USB reports it as the serial number, so no firmware support is
    needed."""
    real = os.path.realpath(port) if port.startswith("/") else port
    for p in list_ports.comports():
        if p.device.lower() == real.lower():
            sn = (p.serial_number or "").upper()
            return sn if len(sn) == 17 and sn.count(":") == 5 else None
    return None


class Link:
    """The serial port plus a numbered log of every line, both ways."""

    def __init__(self, port, locked=False):
        self.port = port
        self.ser = None
        self.hive = None  # its MAC, once the port is open
        self.game = None
        self.locked = locked
        self.game_active = False
        self.wlock = threading.Lock()
        self.cond = threading.Condition()
        self.lines = collections.deque(maxlen=KEEP_LINES)
        self.seq = 0

    def add(self, direction, line, t=None):
        with self.cond:
            self.seq += 1
            self.lines.append({"seq": self.seq, "t": t or time.time(), "dir": direction, "line": line})
            self.cond.notify_all()

    def since(self, seq):
        with self.cond:
            return [e for e in self.lines if e["seq"] > seq]

    def wait(self, seq, timeout):
        with self.cond:
            self.cond.wait_for(lambda: self.seq > seq, timeout)
            return self.seq

    def state(self):
        return {"console": "open" if self.ser is not None else "closed", "port": self.port,
                "hive_mac": self.hive,
                "bridge": self.game.name if self.game else None,
                "game_active": self.game_active, "locked": self.locked}

    def write(self, line):
        with self.wlock:
            if self.ser is None:
                raise IOError("port %s is not open" % self.port)
            self.ser.write((line + "\n").encode())

    def send(self, line):
        """A line from the console page."""
        self.write(line)
        self.add("out", line)

    def from_game(self, line):
        """A line from Brian's server: straight to BuzzAirHive, then
        noted for the console and the game-state lockout."""
        try:
            self.write(line)
        except IOError:
            pass  # Hive unplugged: the game's line is lost, as with the Pico
        self.add("game", line)
        try:
            obj = json.loads(line)
        except ValueError:
            return
        if not isinstance(obj, dict):
            return
        kind = obj.get("type") or obj.get("event")
        payload = obj.get("payload") if isinstance(obj.get("payload"), dict) else {}
        ws = obj.get("windowState") or payload.get("windowState")
        active = self.game_active
        if kind == "WINDOW_STATE" and ws in GAME_ON:
            active = True
        elif kind == "WINDOW_STATE" and ws in GAME_OFF:
            active = False
        elif kind == "BUZZ_ACCEPTED":
            active = True
        elif kind == "RESET":
            active = False
        if active != self.game_active:
            self.game_active = active
            self.add("sys", json.dumps(self.state()))

    def run(self):
        while True:
            try:
                s = serial.Serial()
                s.port, s.baudrate, s.timeout = self.port, 115200, 0.2
                s.dtr = s.rts = False  # don't reset the board
                s.open()
            except serial.SerialException as e:
                self.add("sys", json.dumps(dict(self.state(), error=str(e))))
                time.sleep(2)
                continue
            self.ser = s
            self.hive = board_mac(self.port)
            self.add("sys", json.dumps(self.state()))
            buf = b""
            try:
                while True:
                    buf += s.read(s.in_waiting or 1)
                    while b"\n" in buf:
                        raw, buf = buf.split(b"\n", 1)
                        t = time.time()
                        line = raw.decode(errors="replace").rstrip("\r")
                        if not line:
                            continue
                        if self.game and game_line(line):
                            self.game.write(line)  # first: the game is waiting
                        self.add("in", line, t)
            except (serial.SerialException, OSError) as e:
                self.ser = None
                self.add("sys", json.dumps(dict(self.state(), error=str(e))))
            finally:
                with self.wlock:
                    self.ser = None
                try:
                    s.close()
                except Exception:
                    pass
            time.sleep(2)


def split_lines(buf, data, emit):
    buf += data
    while b"\n" in buf:
        raw, buf = buf.split(b"\n", 1)
        line = raw.decode(errors="replace").strip()
        if line:
            emit(line)
    return buf


class PtyGame:
    """The Pi side: a virtual serial port that Brian's server opens in
    place of the USB port (Linux only). The link at `path` points to it.

    We keep the far end open ourselves, so the port survives Brian's
    server closing and reopening it. Lines nobody reads for 2 s are
    dropped, so a server that starts late never gets stale presses."""

    STALE_S = 2.0

    def __init__(self, path, link):
        import pty  # noqa: F401  (Linux only; fails early elsewhere)
        import termios
        import tty
        self.termios = termios
        self.link = link
        self.master, self.slave = os.openpty()
        tty.setraw(self.slave)
        self.name = os.ttyname(self.slave)
        os.chmod(self.name, 0o660)
        if os.path.lexists(path):
            os.remove(path)
        os.symlink(self.name, path)
        self.path = path
        threading.Thread(target=self.reader, daemon=True).start()
        threading.Thread(target=self.janitor, daemon=True).start()

    def write(self, line):
        try:
            os.write(self.master, (line + "\n").encode())
        except OSError:
            pass

    def reader(self):
        buf = b""
        while True:
            data = os.read(self.master, 4096)
            buf = split_lines(buf, data, self.link.from_game)

    def pending(self):
        import fcntl
        import struct
        out = fcntl.ioctl(self.slave, self.termios.FIONREAD, b"\0\0\0\0")
        return struct.unpack("i", out)[0]

    def janitor(self):
        last, since = 0, time.time()
        while True:
            time.sleep(0.5)
            n = self.pending()
            if n == 0 or n < last:
                last, since = n, time.time()
                continue
            last = n
            if time.time() - since > self.STALE_S:
                self.termios.tcflush(self.slave, self.termios.TCIFLUSH)
                self.link.add("sys", json.dumps({"console": "bridge", "dropped_unread_bytes": n}))
                last, since = 0, time.time()


class TcpGame:
    """Test stand-in for the virtual port, on any OS: the game connects
    to 127.0.0.1:PORT. Lines go out only while it is connected."""

    def __init__(self, port, link):
        self.link = link
        self.name = "tcp:%d" % port
        self.conn = None
        self.srv = socket.create_server(("127.0.0.1", port))
        threading.Thread(target=self.accept, daemon=True).start()

    def write(self, line):
        c = self.conn
        if c is None:
            return
        try:
            c.sendall((line + "\n").encode())
        except OSError:
            self.conn = None

    def accept(self):
        while True:
            c, _ = self.srv.accept()
            c.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            self.conn = c
            self.link.add("sys", json.dumps({"console": "bridge", "game": "connected"}))
            buf = b""
            try:
                while True:
                    data = c.recv(4096)
                    if not data:
                        break
                    buf = split_lines(buf, data, self.link.from_game)
            except OSError:
                pass
            self.conn = None
            self.link.add("sys", json.dumps({"console": "bridge", "game": "disconnected"}))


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
            # The current state first: its lines may have left the log.
            now = {"seq": 0, "t": time.time(), "dir": "sys", "line": json.dumps(link.state())}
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
                    obj = json.loads(line)
                    assert isinstance(obj, dict)
                except (ValueError, AssertionError):
                    self.reply(400, b"not one JSON object")
                    return
                if "\n" in line:
                    self.reply(400, b"one line only")
                    return
                why = allowed(obj, link.game_active, link.locked)
                if why:
                    self.reply(409, why.encode())
                    return
                try:
                    link.send(line)
                except IOError as e:
                    self.reply(503, str(e).encode())
                    return
                self.reply(204)
            elif self.path == "/tags":
                if link.locked:
                    self.reply(409, b"console is locked (read-only)")
                    return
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
    ap.add_argument("port", help="BuzzAirHive's serial port, e.g. COM18 or /dev/ttyACM0")
    ap.add_argument("--http-port", type=int, default=8765)
    ap.add_argument("--listen", default="127.0.0.1",
                    help="address for the page; 0.0.0.0 serves it to the LAN (Pi)")
    ap.add_argument("--game-port", metavar="PATH",
                    help="bridge: make a virtual serial port for the game at PATH (Linux)")
    ap.add_argument("--game-tcp", type=int, metavar="PORT",
                    help="bridge test: the game connects to 127.0.0.1:PORT instead")
    ap.add_argument("--lock", action="store_true",
                    help="read-only: only status, labels and stopping a test or show")
    ap.add_argument("--tags", default=os.path.join(HERE, "console_tags.json"),
                    help="housing tags per MAC (JSON)")
    ap.add_argument("--no-browser", action="store_true")
    a = ap.parse_args()

    link = Link(a.port, locked=a.lock)
    if a.game_port:
        link.game = PtyGame(a.game_port, link)
    elif a.game_tcp:
        link.game = TcpGame(a.game_tcp, link)
    threading.Thread(target=link.run, daemon=True).start()
    srv = ThreadingHTTPServer((a.listen, a.http_port), make_handler(link, a.tags))
    srv.daemon_threads = True
    url = "http://localhost:%d" % a.http_port
    extra = " Game port: %s." % (a.game_port or link.game.name) if link.game else ""
    print("BuzzAir Console on %s (serial %s).%s Ctrl+C to stop." % (url, a.port, extra), flush=True)
    if not a.no_browser:
        webbrowser.open(url)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
