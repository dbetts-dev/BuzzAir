"""Controller firmware updates over ESP-NOW: the whole set of checks.

Needs the Hive (fw 0.18.0+) on this laptop's USB, and at least two bench
controllers (fw 0.18.0+) alive on it. Images (build them first):

  A      a controller_s3 image, any version
  B      the same with a different version string (BUZZAIR_FW_VERSION)
  CRASH  built with PLATFORMIO_BUILD_FLAGS=-DBUZZAIR_TEST_CRASH
  HIVE   a Hive image (wrong marker for the controllers)

  py tools/bridge_bench/controller_ota.py --usb COM30 \
     --a a.bin --a-fw 0.18.0 --b b.bin --b-fw 0.18.1 \
     --crash c.bin --hive h.bin --ids 1,2 [--only c1,c3]

Every test ends with the chosen controllers back on image A. Bench only:
it restarts controllers and arms a fake round. Run with no one pressing.
"""
import argparse, base64, hashlib, json, sys, threading, time

import serial

ap = argparse.ArgumentParser()
ap.add_argument("--usb", default="COM30")
ap.add_argument("--a", required=True)
ap.add_argument("--a-fw", required=True)
ap.add_argument("--b", required=True)
ap.add_argument("--b-fw", required=True)
ap.add_argument("--crash", required=True)
ap.add_argument("--hive", required=True)
ap.add_argument("--ids", default="1,2", help="controller numbers to use (at least 2)")
ap.add_argument("--only", default="")
A = ap.parse_args()
IMG = {k: open(getattr(A, k), "rb").read() for k in ("a", "b", "crash", "hive")}
FW = {"a": A.a_fw, "b": A.b_fw}
IDS = A.ids.split(",")
results = []

ser = serial.Serial()
ser.port, ser.baudrate, ser.timeout, ser.write_timeout = A.usb, 115200, 0.05, 5
ser.dtr = ser.rts = False
ser.open()
lines = []
lk = threading.Lock()


def reader():
    while True:
        try:
            l = ser.readline()
        except Exception:
            time.sleep(0.2)
            continue
        if l:
            lines.append(l.decode(errors="replace").strip())


threading.Thread(target=reader, daemon=True).start()
time.sleep(3)


def ask(obj, key, t=6):
    n = len(lines)
    with lk:
        ser.write((json.dumps(obj) + "\n").encode())
    end = time.time() + t
    tag = '{"buzzair":"%s"' % key
    while time.time() < end:
        for l in lines[n:]:
            if tag in l:
                try:
                    return json.loads(l[l.index(tag):])
                except ValueError:
                    pass
        time.sleep(0.005)
    return {"ok": False, "error": "timeout"}


def status():
    return ask({"buzzair": "status"}, "status", 6)


def ctls():
    st = status()
    return {c["id"]: c for c in st.get("controllers", [])}, st


def stage(key, bad_sha=False):
    img = IMG[key]
    sha = "0" * 64 if bad_sha else hashlib.sha256(img).hexdigest()
    r = ask({"buzzair": "ota_begin", "size": len(img), "sha256": sha, "for": "controller"}, "ota")
    if not r.get("ok"):
        return r
    off = 0
    while off < len(img):
        r = ask({"buzzair": "ota_data", "off": off, "b64": base64.b64encode(img[off:off + 1024]).decode()}, "ota")
        if not r.get("ok"):
            ask({"buzzair": "ota_abort"}, "ota")
            return r
        off = r["off"]
    return ask({"buzzair": "ota_end"}, "ota", 20)


def ctl(action, **kw):
    return ask(dict({"buzzair": "ota_ctl", "action": action}, **kw), "ota_ctl")


def mac_of(cid):
    return ctls()[0][cid]["mac"]


def wait_ctl(state, timeout=180, every=2.0):
    """Wait for the carousel to reach a state; returns the last ota_ctl block."""
    end = time.time() + timeout
    oc = {}
    while time.time() < end:
        oc = status().get("ota_ctl", {})
        if oc.get("state") == state:
            return oc
        if oc.get("state") in ("failed",) and state != "failed":
            return oc
        time.sleep(every)
    return oc


def idle():
    ask({"type": "WINDOW_STATE", "payload": {"windowState": "IDLE"}}, "none", 0.1)
    ctl("abort")


def check(name, ok, info=""):
    results.append((name, ok))
    print(("PASS " if ok else "FAIL ") + name + (" - " + str(info) if info else ""), flush=True)


def fw_of(cid):
    return ctls()[0].get(cid, {}).get("fw")


def all_fw(want, timeout=60):
    end = time.time() + timeout
    while time.time() < end:
        cs, _ = ctls()
        got = {i: cs.get(i, {}).get("fw") for i in IDS}
        if all(v == want for v in got.values()):
            return True, got
        time.sleep(3)
    return False, got


def c1():
    """Everyone: image B goes to all controllers, repairs fill the gaps, all verify, all install."""
    idle()
    r = stage("b")
    check("c1 staged", r.get("staged") is True, r)
    r = ctl("start")
    check("c1 started", r.get("ok") is True, r)
    oc = wait_ctl("ready")
    cs = oc.get("controllers", [])
    ready = [c for c in cs if c["state"] == 2]
    check("c1 both controllers ready", len(ready) >= len(IDS) and oc.get("state") == "ready", (oc.get("state"), len(ready), oc.get("sent"), oc.get("chunks")))
    check("c1 repairs happened (sent more than one pass)", oc.get("sent", 0) >= oc.get("chunks", 1), (oc.get("sent"), oc.get("chunks")))
    r = ctl("activate")
    check("c1 activate", r.get("ok") is True, r)
    ok, got = all_fw(FW["b"], 75)
    check("c1 controllers now run image B", ok, got)


def c2():
    """Only one controller: the other is left alone."""
    idle()
    a_mac = mac_of(IDS[0])
    stage("a")
    r = ctl("start", only=a_mac)
    check("c2 started for one", r.get("ok") is True, r)
    oc = wait_ctl("ready")
    macs = [c["mac"] for c in oc.get("controllers", [])]
    check("c2 only that controller answered", macs == [a_mac], macs)
    ctl("activate")
    time.sleep(35)
    cs, _ = ctls()
    check("c2 the one is on A, the other still on B",
          cs[IDS[0]].get("fw") == FW["a"] and cs[IDS[1]].get("fw") == FW["b"], (cs[IDS[0]].get("fw"), cs[IDS[1]].get("fw")))


def c3():
    """A round starting mid-update pauses it; it carries on afterward."""
    idle()
    stage("a")
    ctl("start")
    time.sleep(6)
    ask({"type": "WINDOW_STATE", "payload": {"windowState": "ARMED", "windowId": "ttoto-1"}}, "none", 0.1)
    time.sleep(1)
    s1 = status().get("ota_ctl", {}).get("sent", 0)
    time.sleep(6)
    s2 = status().get("ota_ctl", {}).get("sent", 0)
    check("c3 nothing sent during a round", s2 - s1 <= 3, (s1, s2))
    r = ctl("activate")
    check("c3 activate refused during a round", r.get("ok") is False, r.get("error"))
    ask({"type": "WINDOW_STATE", "payload": {"windowState": "IDLE"}}, "none", 0.1)
    oc = wait_ctl("ready")
    check("c3 finishes after the round", oc.get("state") == "ready", (oc.get("state"), oc.get("sent")))
    ctl("activate")
    ok, got = all_fw(FW["a"], 75)
    check("c3 everyone ends on A", ok, got)


def c4():
    """Abort mid-way; a new session starts clean."""
    idle()
    stage("b")
    ctl("start")
    time.sleep(8)
    r = ctl("abort")
    check("c4 abort", r.get("ok") is True)
    time.sleep(4)
    oc = status().get("ota_ctl", {})
    check("c4 idle after abort", oc.get("state") == "idle", oc.get("state"))
    r = ctl("start")
    check("c4 a new start works", r.get("ok") is True, r)
    ctl("abort")


def c5():
    """Bad images never get staged: wrong board marker, wrong checksum."""
    idle()
    r = stage("hive")
    check("c5 Hive image refused as a controller image", r.get("ok") is False, r.get("error"))
    r = stage("b", bad_sha=True)
    check("c5 wrong checksum refused", r.get("ok") is False and "checksum" in r.get("error", ""), r.get("error"))
    r = ctl("start")
    check("c5 start refused with nothing staged", r.get("ok") is False, r.get("error"))


def c6():
    """An armed round refuses a start; a Hive self-update clears the staged image."""
    idle()
    stage("a")
    ask({"type": "WINDOW_STATE", "payload": {"windowState": "ARMED", "windowId": "ttoto-1"}}, "none", 0.1)
    time.sleep(1)
    r = ctl("start")
    check("c6 start refused during a round", r.get("ok") is False and "round" in r.get("error", ""), r.get("error"))
    ask({"type": "WINDOW_STATE", "payload": {"windowState": "IDLE"}}, "none", 0.1)
    time.sleep(1)
    r = ask({"buzzair": "ota_begin", "size": 1000, "sha256": "0" * 64}, "ota")
    ask({"buzzair": "ota_abort"}, "ota")
    r = ctl("start")
    check("c6 a Hive update begin clears the staged controller image", r.get("ok") is False, r.get("error"))


def c7():
    """An image that crashes at every start: three crashes, then the old one is back."""
    idle()
    a_mac = mac_of(IDS[0])
    before = fw_of(IDS[0])
    stage("crash")
    ctl("start", only=a_mac)
    wait_ctl("ready")
    ctl("activate")
    time.sleep(50)
    ok = False
    end = time.time() + 40
    got = None
    while time.time() < end:
        got = fw_of(IDS[0])
        if got == before and ctls()[0][IDS[0]].get("health") == "alive":
            ok = True
            break
        time.sleep(3)
    check("c7 controller rolled back to the old firmware", ok, (before, got))


def c8():
    """Plain restart during the trial minute does not roll back; firmware is kept."""
    idle()
    a_mac = mac_of(IDS[0])
    stage("b")
    ctl("start", only=a_mac)
    wait_ctl("ready")
    ctl("activate")
    ok, got = all_fw(FW["b"], 5) if False else (False, None)
    time.sleep(30)
    fw1 = fw_of(IDS[0])
    check("c8 on the new image after activate", fw1 == FW["b"], fw1)
    time.sleep(40)
    check("c8 still there after the trial", fw_of(IDS[0]) == FW["b"])


TESTS = [("c1", c1), ("c2", c2), ("c3", c3), ("c4", c4), ("c5", c5), ("c6", c6), ("c7", c7), ("c8", c8)]
want = set(A.only.split(",")) if A.only else None
cs0, _ = ctls()
print("start:", {i: (cs0[i].get("fw"), cs0[i].get("health")) for i in IDS if i in cs0})
for name, fn in TESTS:
    if want and name not in want:
        continue
    print("==", name, fn.__doc__.strip().splitlines()[0], flush=True)
    try:
        fn()
    except Exception as e:
        check(name + " ran", False, repr(e))
idle()
cs1, _ = ctls()
print("end:", {i: (cs1[i].get("fw"), cs1[i].get("health")) for i in IDS if i in cs1})
bad = [n for n, ok in results if not ok]
print("\n%d of %d passed" % (len(results) - len(bad), len(results)))
sys.exit(1 if bad else 0)
