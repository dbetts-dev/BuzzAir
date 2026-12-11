#!/usr/bin/env python3
"""Stand in for the game server at the far end of Hive Bridge's uplink,
to bench it without the real VPS. Standard library only.

  py tools/mock_vps.py                     prints what the bridge sends
  py tools/mock_vps.py --test              runs test presses and times replies
  py tools/mock_vps.py --tls cert.pem key.pem

Then, on the bridge's USB serial (with the relay stopped):
  uplink ws://<laptop ip>:8766/ws/hive <token>
Set the token with --token; connections without it are refused.
"""
import argparse
import base64
import hashlib
import json
import queue
import socket
import ssl
import statistics
import struct
import threading
import time

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


class Bridge:
    def __init__(self, conn):
        self.conn = conn
        self.file = conn.makefile("rb")
        self.lines = queue.Queue()
        self.lock = threading.Lock()
        self.open = True

    def handshake(self, token):
        head = {}
        first = self.file.readline()
        while True:
            h = self.file.readline().decode(errors="replace").strip()
            if not h:
                break
            k, _, v = h.partition(":")
            head[k.lower()] = v.strip()
        if not first.startswith(b"GET ") or "sec-websocket-key" not in head:
            return False
        if token and head.get("authorization") != "Bearer " + token:
            self.conn.sendall(b"HTTP/1.1 401 Unauthorized\r\n\r\n")
            return False
        accept = base64.b64encode(hashlib.sha1((head["sec-websocket-key"] + GUID).encode()).digest())
        self.conn.sendall(b"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                          b"Connection: Upgrade\r\nSec-WebSocket-Accept: " + accept + b"\r\n\r\n")
        return True

    def send(self, data, op=1):
        n = len(data)
        head = bytes([0x80 | op, n]) if n < 126 else bytes([0x80 | op, 126]) + struct.pack(">H", n)
        with self.lock:
            self.conn.sendall(head + data)

    def say(self, obj):
        self.send(json.dumps(obj).encode())

    def read(self):
        try:
            while True:
                h = self.file.read(2)
                if len(h) < 2:
                    break
                op, n = h[0] & 15, h[1] & 127
                if n == 126:
                    n = struct.unpack(">H", self.file.read(2))[0]
                mask = self.file.read(4) if h[1] & 128 else b"\0\0\0\0"
                data = bytes(b ^ mask[i & 3] for i, b in enumerate(self.file.read(n)))
                if op == 8:
                    break
                if op == 9:
                    self.send(data, 10)
                elif op == 1:
                    self.lines.put((time.perf_counter(), data.decode(errors="replace")))
        except OSError:
            pass
        self.open = False

    def wait(self, test, seconds):
        """Collect objects until test(obj) or the time is up."""
        got, end = [], time.perf_counter() + seconds
        while time.perf_counter() < end:
            try:
                at, text = self.lines.get(timeout=0.2)
                obj = json.loads(text)
            except (queue.Empty, ValueError):
                continue
            got.append((at, obj))
            if test(obj):
                break
        return got


def judge(type_, payload):
    return {"type": type_, "timestamp": int(time.time() * 1000), "payload": payload}


def run_test(b, count):
    rtt = []
    for _ in range(20):
        t = time.perf_counter()
        b.say({"buzzair": "labels"})
        got = b.wait(lambda o: o.get("buzzair") == "labels", 3)
        if got and got[-1][1].get("buzzair") == "labels":
            rtt.append((got[-1][0] - t) * 1000)
        time.sleep(0.2)
    if rtt:
        print("round trip server->Hive->server: %d/20, median %.0f ms, worst %.0f ms"
              % (len(rtt), statistics.median(rtt), max(rtt)))
    b.say(judge("RESET", {}))
    time.sleep(1)
    b.say({"buzzair": "test", "mode": "soak", "count": count, "interval_ms": 60, "e2e": True})
    got = b.wait(lambda o: o.get("buzzair") == "test_result", count * 0.1 + 30)
    got += b.wait(lambda o: False, 3)
    res = next((o for _, o in got if o.get("buzzair") == "test_result"), None)
    lines = sum("controllerId" in o for _, o in got)
    b.say(judge("RESET", {}))
    if res:
        sent = sum(c["sent"] for c in res["controllers"])
        print("test presses: %d controllers, %d pressed, %d reached the server" % (len(res["controllers"]), sent, lines))
    else:
        # test_result is over the uplink's 2 KB line limit with many controllers
        print("test presses: %d controllerId lines reached the server (result line not forwarded)" % lines)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8766)
    ap.add_argument("--token", default="")
    ap.add_argument("--tls", nargs=2, metavar=("CERT", "KEY"))
    ap.add_argument("--test", action="store_true")
    ap.add_argument("--count", type=int, default=100)
    a = ap.parse_args()
    ctx = None
    if a.tls:
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(*a.tls)
    server = socket.create_server(("0.0.0.0", a.port))
    print("waiting for the bridge on port %d%s" % (a.port, " (TLS)" if ctx else ""), flush=True)
    while True:
        conn, peer = server.accept()
        try:
            if ctx:
                conn = ctx.wrap_socket(conn, server_side=True)
            conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            b = Bridge(conn)
            if not b.handshake(a.token):
                conn.close()
                continue
        except OSError as e:
            print("connect failed:", e, flush=True)
            continue
        print("bridge connected from", peer[0], flush=True)
        threading.Thread(target=b.read, daemon=True).start()
        if a.test:
            time.sleep(1)
            run_test(b, a.count)
            return
        while b.open:
            for _, o in b.wait(lambda o: False, 1):
                print(json.dumps(o)[:160], flush=True)
        print("bridge disconnected", flush=True)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
