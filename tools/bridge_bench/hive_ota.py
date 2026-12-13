"""Hive firmware updates through the Bridge: the whole set of checks.

Needs a Hive (fw 0.17.0+) on the Bridge's wire and on this laptop's USB
(status reads), and these images (build them first, see docs/hive-bridge.md):

  GOOD     a Hive image for this board, a version different from the
           running one, built normally
  CRASH    the same built with PLATFORMIO_BUILD_FLAGS=-DBUZZAIR_TEST_CRASH
  CTL      a controller_s3 image (wrong board marker)
  C3       a buzzair_hive (XIAO C3) image (wrong chip)

  py tools/bridge_bench/hive_ota.py --bridge 192.168.1.198 --usb COM30 \
     --good g.bin --crash c.bin --ctl k.bin --c3 x.bin [--only t3,t5]

Every test ends with the Hive back on a good image. Bench only: it
reboots the Hive and arms a fake round.
"""
import argparse, hashlib, json, sys, threading, time, urllib.error, urllib.request

import serial

ap = argparse.ArgumentParser()
ap.add_argument("--bridge", default="192.168.1.198")
ap.add_argument("--usb", default="COM30")
ap.add_argument("--good", required=True)
ap.add_argument("--crash", required=True)
ap.add_argument("--ctl", required=True)
ap.add_argument("--c3", required=True)
ap.add_argument("--only", default="")
A = ap.parse_args()
IMG = {k: open(getattr(A, k), "rb").read() for k in ("good", "crash", "ctl", "c3")}
SHA = {k: hashlib.sha256(v).hexdigest() for k, v in IMG.items()}
B = "http://%s" % A.bridge
results = []


def post(path, body=b"", timeout=30):
    r = urllib.request.Request(B + path, data=body, headers={"Content-Type": "application/octet-stream"})
    try:
        x = urllib.request.urlopen(r, timeout=timeout)
        return x.status, x.read().decode()
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode()
    except Exception as e:
        return 0, str(e)


def send(obj):
    r = urllib.request.Request(B + "/send", data=json.dumps(obj).encode(), headers={"Content-Type": "text/plain"})
    try:
        return urllib.request.urlopen(r, timeout=10).status
    except urllib.error.HTTPError as e:
        return e.code


def begin(key, sha=None):
    return post("/hive-ota/begin?size=%d&sha256=%s" % (len(IMG[key]), sha or SHA[key]))


def chunk(key, off):
    return post("/hive-ota/data?off=%d" % off, IMG[key][off:off + 1024])


def push(key, stop_after=None, pause_at=None, pause_s=0):
    """Send the whole image; returns (status, text) of the last step."""
    img = IMG[key]
    for n, off in enumerate(range(0, len(img), 1024)):
        if stop_after is not None and n >= stop_after:
            return 200, "stopped"
        if pause_at is not None and n == pause_at:
            time.sleep(pause_s)
        for tries in range(3):
            c, t = chunk(key, off)
            if c == 200 or c < 500 and c != 0:
                break
        if c != 200:
            return c, t
    return post("/hive-ota/end", timeout=40)


STATUS_PROBE = r"""
import json, sys, time, serial
s = serial.Serial()
s.port, s.baudrate, s.timeout, s.write_timeout = sys.argv[1], 115200, 0.2, 2
s.dtr = s.rts = False
s.open()
time.sleep(0.3)
s.reset_input_buffer()
s.write(b'{"buzzair":"status"}\n')
t = time.time() + 3
while time.time() < t:
    l = s.readline().decode(errors="replace")
    if '"buzzair":"status"' in l:
        d = json.loads(l[l.index("{"):])
        print(json.dumps({"fw": d["fw"], "uptime": d["uptime_s"], "ota": d.get("ota", {})}))
        break
"""


def hive_status(wait=45):
    """One status read per child process: a Hive that is rebooting can hang a
    serial open or write on Windows, and a hung child is simply killed."""
    import subprocess
    end = time.time() + wait
    while time.time() < end:
        try:
            r = subprocess.run([sys.executable, "-c", STATUS_PROBE, A.usb], capture_output=True, text=True, timeout=12)
            if r.stdout.strip():
                return json.loads(r.stdout.strip().splitlines()[-1])
        except Exception:
            pass
        time.sleep(1.5)
    return None


def wait_up(prev_uptime=None, wait=60):
    """The Hive answering again after a restart."""
    end = time.time() + wait
    while time.time() < end:
        st = hive_status(8)
        if st and (prev_uptime is None or st["uptime"] < prev_uptime):
            return st
        time.sleep(1)
    return None


def check(name, ok, info=""):
    results.append((name, ok))
    print(("PASS " if ok else "FAIL ") + name + (" - " + str(info) if info else ""), flush=True)


def idle():
    send({"type": "WINDOW_STATE", "payload": {"windowState": "IDLE"}})
    post("/hive-ota/abort")


def install_good(label):
    c, t = begin("good")
    if c != 200:
        return c, t
    c, t = push("good")
    return c, t


def t1():
    """A different version installs through the Bridge: slot flips, version changes, trial then kept."""
    idle()
    before = hive_status()
    c, t = install_good("t1")
    check("t1 install answered ok", c == 200, (c, t[:80]))
    after = wait_up(before["uptime"] if before else None)
    check("t1 Hive back up on the new slot",
          bool(after and before and after["ota"]["slot"] != before["ota"]["slot"]),
          (before and before["ota"].get("slot"), after and after["ota"].get("slot")))
    check("t1 version changed", bool(after and before and after["fw"] != before["fw"]), (before and before["fw"], after and after["fw"]))
    check("t1 on trial right after", bool(after and after["ota"].get("trial")))
    time.sleep(65)
    kept = hive_status()
    check("t1 trial ends, firmware kept", bool(kept and not kept["ota"].get("trial") and "kept" in kept["ota"].get("note", "")), kept and kept["ota"].get("note"))


def t2():
    """The page goes to the background for a minute mid-install, then comes back."""
    idle()
    before = hive_status()
    c, t = begin("good")
    check("t2 begin", c == 200, t[:60])
    c, t = push("good", pause_at=300, pause_s=50)
    check("t2 install after a 50 s pause", c == 200, (c, t[:80]))
    after = wait_up(before["uptime"])
    check("t2 Hive back up, slot flipped", bool(after and after["ota"]["slot"] != before["ota"]["slot"]))


def t3():
    """An upload abandoned halfway leaves the Hive running; a new one starts clean."""
    idle()
    before = hive_status()
    begin("good")
    push("good", stop_after=200)
    mid = hive_status()
    check("t3 Hive still running its own firmware", bool(mid and mid["uptime"] >= before["uptime"] and mid["ota"].get("busy")), mid and mid["ota"])
    c, t = begin("good")
    check("t3 a fresh begin restarts from 0", c == 200 and json.loads(t)["off"] == 0, (c, t[:60]))
    c, t = post("/hive-ota/abort")
    check("t3 abort clears it", c == 200)
    after = hive_status()
    check("t3 not busy after abort", bool(after and not after["ota"].get("busy")))


def t4():
    """A repeated piece is acknowledged again, a skipped one stops the upload."""
    idle()
    begin("good")
    c1, t1_ = chunk("good", 0)
    c2, t2_ = chunk("good", 0)
    check("t4 repeat acknowledged", c1 == 200 and c2 == 200 and json.loads(t2_)["off"] == 1024, (t1_[:50], t2_[:50]))
    c3, t3_ = chunk("good", 4096)
    check("t4 skipped piece refused", c3 == 400 and "order" in t3_, (c3, t3_[:60]))
    c4, t4_ = chunk("good", 1024)
    check("t4 upload ended by the error", c4 == 400, (c4, t4_[:60]))


def t5():
    """Refusals: wrong chip, wrong board marker, wrong checksum. Nothing installs."""
    idle()
    before = hive_status()
    begin("c3")
    c, t = push("c3")
    check("t5 other chip refused early", c == 400 and "chip" in t, (c, t[:70]))
    begin("ctl")
    c, t = push("ctl")
    check("t5 controller image refused", c == 400 and "Hive image" in t, (c, t[:70]))
    begin("good", sha="0" * 64)
    c, t = push("good")
    check("t5 wrong checksum refused", c == 400 and "checksum" in t, (c, t[:70]))
    after = hive_status()
    check("t5 Hive untouched (no restart, same slot)",
          bool(after and after["uptime"] >= before["uptime"] and after["ota"]["slot"] == before["ota"]["slot"]))


def t6():
    """A round starting mid-upload stops it; the Hive keeps running."""
    idle()
    before = hive_status()
    begin("good")
    push("good", stop_after=100)
    send({"type": "WINDOW_STATE", "payload": {"windowState": "ARMED", "windowId": "ttoto-1"}})
    time.sleep(1)
    c, t = chunk("good", 100 * 1024)
    check("t6 piece refused during a round", c == 400 and "round" in t, (c, t[:70]))
    c, t = begin("good")
    check("t6 new begin refused during a round", c == 400 and "round" in t, (c, t[:70]))
    send({"type": "WINDOW_STATE", "payload": {"windowState": "IDLE"}})
    time.sleep(1)
    c, t = begin("good")
    check("t6 allowed again after the round", c == 200, (c, t[:60]))
    post("/hive-ota/abort")
    after = hive_status()
    check("t6 Hive never restarted", bool(after and after["uptime"] >= before["uptime"]))


def t7():
    """An image that crashes at every start: three crashes, then the old one is back."""
    idle()
    before = hive_status()
    begin("crash")
    c, t = push("crash")
    check("t7 crashing image installs (it is a valid image)", c == 200, (c, t[:60]))
    # Three crashes take about ten seconds. A restart after a crash can leave
    # Windows holding a stale USB port, so reset the board once to get it back
    # (the Hive itself is fine on its Bridge wire the whole time).
    time.sleep(40)
    import subprocess
    subprocess.run([sys.executable, "-m", "esptool", "--port", A.usb, "chip_id"], capture_output=True, timeout=60)
    st = wait_up(None, 60)
    check("t7 rolled back to the old firmware", bool(st and st["fw"] == before["fw"] and "rolled back" in st["ota"].get("note", "")),
          st and (st["fw"], st["ota"].get("slot"), st["ota"].get("note")))
    check("t7 back on the old slot", bool(st and st["ota"]["slot"] == before["ota"]["slot"]))


def t8():
    """Restart during the trial minute: it still keeps the new firmware afterward."""
    idle()
    before = hive_status()
    install_good("t8")
    up = wait_up(before["uptime"])
    check("t8 on trial", bool(up and up["ota"].get("trial")))
    import subprocess
    subprocess.run([sys.executable, "-m", "esptool", "--port", A.usb, "chip_id"], capture_output=True)  # hard reset
    time.sleep(3)
    up2 = wait_up(None, 30)
    check("t8 a plain restart does not roll back", bool(up2 and up2["fw"] == up["fw"] and up2["ota"]["slot"] == up["ota"]["slot"]))
    time.sleep(65)
    kept = hive_status()
    check("t8 kept after the trial", bool(kept and not kept["ota"].get("trial") and "kept" in kept["ota"].get("note", "")))


TESTS = [("t1", t1), ("t2", t2), ("t3", t3), ("t4", t4), ("t5", t5), ("t6", t6), ("t7", t7), ("t8", t8)]
want = set(A.only.split(",")) if A.only else None
st0 = hive_status()
print("start:", st0)
for name, fn in TESTS:
    if want and name not in want:
        continue
    print("==", name, fn.__doc__.strip().splitlines()[0], flush=True)
    try:
        fn()
    except Exception as e:  # a crash in a test is a failure, not the end
        check(name + " ran", False, repr(e))
idle()
print("end:", hive_status())
bad = [n for n, ok in results if not ok]
print("\n%d of %d passed" % (len(results) - len(bad), len(results)))
sys.exit(1 if bad else 0)
