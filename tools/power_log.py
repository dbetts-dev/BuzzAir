#!/usr/bin/env python3
"""Save the power meter's CSV to a file and show the 10 s summaries.

Usage:  py tools\\power_log.py COM42 [--label 80mhz] [--minutes 30]

Writes docs/test-reports/power-<label>-<time>.csv (the meter's lines,
with '#' comments left out) and prints each 10 s summary. Ctrl+C or
--minutes ends the run and prints the overall average, the peak and
the mAh used. See docs/power-meter.md.
"""

import argparse
import os
import sys
import time

import serial


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("port", help="the meter board's serial port, e.g. COM42")
    ap.add_argument("--label", default="run", help="name for the CSV file")
    ap.add_argument("--minutes", type=float, default=0,
                    help="stop after this long (0 = until Ctrl+C)")
    args = ap.parse_args()

    out_dir = os.path.join(os.path.dirname(__file__), "..", "docs",
                           "test-reports")
    os.makedirs(out_dir, exist_ok=True)
    stamp = time.strftime("%Y-%m-%d-%H%M")
    path = os.path.normpath(
        os.path.join(out_dir, f"power-{args.label}-{stamp}.csv"))

    ser = serial.Serial()
    ser.port = args.port
    ser.baudrate = 115200
    ser.timeout = 1
    ser.dtr = ser.rts = False  # don't reset the meter board
    ser.open()
    ser.write(b"r")  # restart time and mAh at 0 for this run
    start = time.time()
    rows = 0
    total_ma = 0.0
    peak = float("-inf")
    mah = 0.0
    print(f"Logging to {path}  (Ctrl+C to stop)")
    with open(path, "w", newline="") as f:
        header_done = False
        cols = []
        try:
            while True:
                if args.minutes and time.time() - start > args.minutes * 60:
                    break
                line = ser.readline().decode(errors="replace").strip()
                if not line:
                    continue
                if line.startswith("#"):
                    print(line)
                    continue
                if line.startswith("t_s"):
                    cols = line.split(",")  # fw 1.x: 7 columns, 2.0: 10
                    if not header_done:
                        f.write(line + "\n")
                        header_done = True
                    continue
                parts = line.split(",")
                if not header_done or len(parts) != len(cols):
                    continue
                f.write(line + "\n")
                rows += 1
                try:
                    row = dict(zip(cols, parts))
                    total_ma += float(row["mA"])
                    peak = max(peak, float(row["peak_mA"]))
                    mah = float(row["mAh"])
                except (KeyError, ValueError):
                    pass
        except KeyboardInterrupt:
            pass
    ser.close()
    if rows:
        avg = total_ma / rows
        print(f"\n{rows} lines logged: average {avg:.1f} mA, "
              f"peak {peak:.0f} mA, {mah:.2f} mAh used")
        if avg > 0:
            print(f"At that average a 700 mAh cell lasts about "
                  f"{700 / avg:.1f} h (if all of it were usable)")
        else:
            print("Current was negative: the cell was charging (controller "
                  "on USB?), so no runtime estimate.")
    print(f"Saved {path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
