#!/usr/bin/env python3
"""Talk to BuzzAirHost over USB serial from a laptop (not on show day).

Sends one JSON line, prints every line BuzzAirHost sends back until
--wait seconds pass (or a test finishes). Needs pyserial.

  python tools/buzzair_cli.py COM18 status
  python tools/buzzair_cli.py COM18 labels
  python tools/buzzair_cli.py COM18 survey          # Wi-Fi per channel
  python tools/buzzair_cli.py COM18 channel 11      # move BuzzAir to ch 11
  python tools/buzzair_cli.py COM18 soak --count 500 --interval-ms 40
  python tools/buzzair_cli.py COM18 tie --rounds 100 --spacing-us 1000
  python tools/buzzair_cli.py COM18 raw '{"buzzair":"clear_stats"}'
  python tools/buzzair_cli.py COM18 listen --wait 60

The port is opened without toggling DTR/RTS, so BuzzAirHost is not
reset. Lines that are not JSON (controller logs, boot ROM) are shown
as-is.
"""
import argparse
import json
import sys
import time

import serial


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port")
    ap.add_argument("cmd", choices=["status", "labels", "soak", "tie", "stop",
                                    "raw", "listen", "survey", "channel"])
    ap.add_argument("json", nargs="?", help="JSON line for 'raw', channel for 'channel'")
    ap.add_argument("--count", type=int, default=500)
    ap.add_argument("--interval-ms", type=int, default=40)
    ap.add_argument("--rounds", type=int, default=100)
    ap.add_argument("--spacing-us", type=int, default=1000)
    ap.add_argument("--wait", type=float, default=None,
                    help="seconds to listen (default depends on command)")
    a = ap.parse_args()

    if a.cmd == "soak":
        msg = {"buzzair": "test", "mode": "soak", "count": a.count,
               "interval_ms": a.interval_ms}
        wait = a.count * a.interval_ms * 1.5 / 1000 + 10
    elif a.cmd == "tie":
        msg = {"buzzair": "test", "mode": "tie", "rounds": a.rounds,
               "spacing_us": a.spacing_us}
        wait = a.rounds * 0.4 + 10
    elif a.cmd == "stop":
        msg, wait = {"buzzair": "test", "mode": "stop"}, 3
    elif a.cmd == "raw":
        msg, wait = json.loads(a.json), 3
    elif a.cmd == "survey":
        msg, wait = {"buzzair": "survey"}, 10
    elif a.cmd == "channel":
        msg, wait = {"buzzair": "set_channel", "channel": int(a.json)}, 2
    elif a.cmd == "listen":
        msg, wait = None, 30
    else:
        msg, wait = {"buzzair": a.cmd}, 2
    if a.wait is not None:
        wait = a.wait

    s = serial.Serial()
    s.port, s.baudrate, s.timeout = a.port, 115200, 0.2
    s.dtr = s.rts = False  # don't reset the board
    s.open()
    try:
        if msg is not None:
            s.write((json.dumps(msg) + "\n").encode())
        end = time.time() + wait
        while time.time() < end:
            raw = s.readline()
            if not raw:
                continue
            line = raw.decode(errors="replace").rstrip()
            try:
                obj = json.loads(line)
            except ValueError:
                print(line)
                continue
            print(json.dumps(obj, indent=None if "controllerId" in obj else 1))
            if obj.get("buzzair") in ("test_result", "survey", "error") and a.cmd in ("soak", "tie", "stop", "survey"):
                break
    finally:
        s.close()


if __name__ == "__main__":
    sys.exit(main())
