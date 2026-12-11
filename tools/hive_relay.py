#!/usr/bin/env python3
"""Stand in for the USB cable between BuzzAirHive and Hive Bridge, until
the bridge can host the Hive itself (docs/hive-bridge.md, phase 2).

  py tools/hive_relay.py COM18 COM28      (Hive, bridge)

Passes lines both ways; only JSON objects go to the Hive, so the
bridge's own log lines stay here. Every 4 s it tells the bridge which
Hive is "plugged in". Stop it before flashing either board.
"""
import sys
import threading
import time

import serial

from buzzair_console import board_mac


def open_port(port, dtr):
    s = serial.Serial()
    s.port, s.baudrate, s.timeout, s.write_timeout = port, 115200, 0.05, 2
    s.dtr, s.rts = dtr, False
    s.open()
    return s


def pump(src, dst, lock, to_hive):
    buf = b""
    while True:
        buf += src.read(src.in_waiting or 1)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            line = line.strip()
            if line.startswith(b"{") or (line and not to_hive):
                with lock:
                    dst.write(line + b"\n")


def main():
    hive_port, bridge_port = sys.argv[1], sys.argv[2]
    while True:
        try:
            hive = open_port(hive_port, False)  # DTR off: don't reset it
            bridge = open_port(bridge_port, True)
            mac = board_mac(hive_port) or ""
            lock = threading.Lock()
            dead = threading.Event()

            def run(*a):
                try:
                    pump(*a)
                except (serial.SerialException, OSError) as e:
                    print("relay:", e, flush=True)
                    dead.set()

            threading.Thread(target=run, args=(hive, bridge, lock, False), daemon=True).start()
            threading.Thread(target=run, args=(bridge, hive, threading.Lock(), True), daemon=True).start()
            print("relaying %s (Hive %s) <-> %s (bridge). Ctrl+C to stop." % (hive_port, mac, bridge_port), flush=True)
            while not dead.is_set():
                with lock:
                    bridge.write(('{"relay":{"hive_mac":"%s"}}\n' % mac).encode())
                dead.wait(4)
            hive.close()
            bridge.close()
        except (serial.SerialException, OSError) as e:
            print("relay:", e, flush=True)
        time.sleep(2)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
