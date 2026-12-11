#!/usr/bin/env python3
"""Stand in for the game server at the far end of Hive Bridge's uplink,
to bench it without the real VPS. Standard library only.

  py tools/mock_vps.py                     prints what the bridge sends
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
            objs = obj if isinstance(obj, list) else [obj]  # a burst is an array
            got.extend((at, o) for o in objs)
            if any(test(o) for o in objs):
                break
        return got


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8766)
    ap.add_argument("--token", default="")
    ap.add_argument("--tls", nargs=2, metavar=("CERT", "KEY"))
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
        while b.open:
            for _, o in b.wait(lambda o: False, 1):
                print(json.dumps(o)[:160], flush=True)
        print("bridge disconnected", flush=True)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
