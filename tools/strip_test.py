"""Run the LED strip test on one controller over USB and check it.

  python tools/strip_test.py --mac 90:DA:72:74:13:F0 [--seconds 75] [--leave-running]

Needs pyserial and a controller_*_leds build. Opens only the port whose
USB serial number is --mac. Looks can only be judged by eye; this checks
that every step ran, no write failed, the board did not restart and the
Hive still acknowledged it.
"""
import argparse
import re
import sys
import time

import serial
from serial.tools import list_ports

STEPS = 9

ap = argparse.ArgumentParser()
ap.add_argument("--mac", required=True)
ap.add_argument("--seconds", type=int, default=75)
ap.add_argument("--leave-running", action="store_true", help="leave the sequence on at the end")
a = ap.parse_args()

want = a.mac.replace(":", "").upper()
port = next((p.device for p in list_ports.comports()
             if (p.serial_number or "").replace(":", "").upper() == want), None)
if not port:
    sys.exit("%s is not on USB here (charger only, or no data cable?)" % a.mac)

s = serial.Serial()
s.port, s.baudrate, s.timeout = port, 115200, 0.2
s.dtr = s.rts = False  # don't reset the board
s.open()
print("port", port)

log, buf = [], b""


def read_for(seconds):
    global buf
    end = time.time() + seconds
    while time.time() < end:
        buf += s.read(512)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            line = line.decode("utf-8", "replace").strip()
            if line:
                log.append(line)
                print(time.strftime("%H:%M:%S"), line, flush=True)


def send(cmd):
    s.write((cmd + "\n").encode())
    s.flush()


send("strip state")
read_for(6)  # also catches one [power] line for the starting counts
send("strip test")
read_for(a.seconds)
send("strip state")
read_for(6)
if not a.leave_running:
    send("strip stop")
    read_for(1)
s.close()

text = "\n".join(log)
steps = {int(m) for m in re.findall(r"\[strip\] test (\d):", text)}
state = re.findall(r"ready=(\d).*writes=(\d+) failed=(\d+) longest_us=(\d+)", text)
hello = [tuple(map(int, h)) for h in re.findall(r"hello acked=(\d+) unacked=(\d+)", text)]
ok = True


def check(name, good, detail=""):
    global ok
    ok &= bool(good)
    print("%-4s %s %s" % ("PASS" if good else "FAIL", name, detail))


print("---")
check("LED build answers", state)
check("all %d steps ran" % STEPS, steps == set(range(STEPS)), sorted(steps))
if state:
    check("no failed writes", state[-1][0] == "1" and state[-1][2] == "0",
          "writes %s, longest %s us" % (state[-1][1], state[-1][3]))
check("no restart", "controller starting" not in text and "test stopped" not in
      text.split("strip stop")[0].replace("test stopped (asked)", ""))
if len(hello) > 1:
    acked, lost = hello[-1][0] - hello[0][0], hello[-1][1] - hello[0][1]
    check("Hive still acknowledges it", acked > 0 and lost <= acked // 10,
          "acked %d, unacked %d" % (acked, lost))
else:
    check("Hive still acknowledges it", False, "no [power] lines")
sys.exit(0 if ok else 1)
