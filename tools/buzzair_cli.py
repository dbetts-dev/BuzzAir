#!/usr/bin/env python3
"""Talk to BuzzAirHive over USB serial from a laptop (not on show day).

Sends one JSON line, prints every line BuzzAirHive sends back until
--wait seconds pass (or a test finishes). Needs pyserial.

  python tools/buzzair_cli.py COM18 status
  python tools/buzzair_cli.py COM18 labels
  python tools/buzzair_cli.py COM18 survey          # Wi-Fi per channel
  python tools/buzzair_cli.py COM18 channel 11      # fix BuzzAir on ch 11
  python tools/buzzair_cli.py COM18 channel auto    # scan now and at boot
  python tools/buzzair_cli.py COM18 soak --count 500 --interval-ms 40
  python tools/buzzair_cli.py COM18 tie --rounds 100 --spacing-us 1000
  python tools/buzzair_cli.py COM18 show demo        # LED light show
  python tools/buzzair_cli.py COM18 show wave --secs 30 --period-ms 2000
  python tools/buzzair_cli.py COM18 show bounce --color FF0080
  python tools/buzzair_cli.py COM18 show count       # each blinks its number
  python tools/buzzair_cli.py COM18 show sync        # measure the sync
  python tools/buzzair_cli.py COM18 show stop
  python tools/buzzair_cli.py COM18 raw '{"buzzair":"clear_stats"}'
  python tools/buzzair_cli.py COM18 listen --wait 60

The port is opened without toggling DTR/RTS, so BuzzAirHive is not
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
                                    "raw", "listen", "survey", "channel", "show"])
    ap.add_argument("json", nargs="?",
                    help="JSON line for 'raw', channel for 'channel', effect for 'show'")
    ap.add_argument("--count", type=int, default=500)
    ap.add_argument("--interval-ms", type=int, default=40)
    ap.add_argument("--rounds", type=int, default=100)
    ap.add_argument("--spacing-us", type=int, default=1000)
    ap.add_argument("--secs", type=int, default=None, help="show length")
    ap.add_argument("--period-ms", type=int, default=None, help="show cycle")
    ap.add_argument("--color", default=None, help="show color, RRGGBB")
    ap.add_argument("--brightness", type=int, default=None, help="show, 1-255 (S3)")
    ap.add_argument("--ids", default=None,
                    help="show: only these, in this order (the physical row), e.g. 1,2,3")
    ap.add_argument("--step-secs", type=int, default=None, help="demo: per effect")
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
        ch = a.json if a.json == "auto" else int(a.json)
        msg, wait = {"buzzair": "set_channel", "channel": ch}, 8
    elif a.cmd == "show":
        effect = a.json or "demo"
        msg = {"buzzair": "show", "effect": effect}
        for key, val in (("secs", a.secs), ("period_ms", a.period_ms),
                         ("brightness", a.brightness), ("step_secs", a.step_secs)):
            if val is not None:
                msg[key] = val
        if a.ids:
            msg["ids"] = [x.strip() for x in a.ids.split(",") if x.strip()]
        if a.color:
            msg["color"] = "#" + a.color.lstrip("#")
        default_secs = 120 if effect == "demo" else 60
        wait = 3 if effect == "stop" else (a.secs or default_secs) + 3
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
            if obj.get("buzzair") in ("test_result", "survey", "channel", "error") and a.cmd in ("soak", "tie", "stop", "survey", "channel"):
                break
            if obj.get("buzzair") in ("show_done", "error") and a.cmd == "show":
                break
    finally:
        s.close()


if __name__ == "__main__":
    sys.exit(main())
