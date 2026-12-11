#!/usr/bin/env python3
"""Is the bridge's judge the same as Brian's? Sends both the same random
commands and presses and compares every event.

Needs a game server with no JUDGE_URL, its output saved to a file (its
judge logs each event), and the bridge pointed at this script:

  node node_modules/tsx/dist/cli.mjs src/index.ts > ref.log     (in server/)
  on the bridge's USB serial:  uplink ws://<laptop ip>:8766/ws/hive <token>
  py parity_board.py ref.log <token> [commands] [seed]
"""
import json
import pathlib
import random
import re
import socket
import sys
import threading
import time
import urllib.request

sys.path.insert(0, str(pathlib.Path(__file__).parent.parent))
import mock_vps  # noqa: E402

REF = "http://127.0.0.1:3001/api/buzzer/"
log, token = pathlib.Path(sys.argv[1]), sys.argv[2]
rounds = int(sys.argv[3]) if len(sys.argv) > 3 else 300
random.seed(int(sys.argv[4]) if len(sys.argv) > 4 else 1)
IDS = ["1", "2", "3", "4", "5", "6"]


def step():
    window = random.choice(["p-a", "p-b"])
    kind = random.choice("open arm arm buzz buzz buzz buzz close reset legacy".split())
    if kind == "open":
        body = {"windowId": window,
                "eligibleControllers": [i for i in IDS if random.random() < .5] if random.random() < .66 else [],
                "earlyBuzzPenalty": random.random() < .5}
        if random.random() < .33:
            body["isSteal"] = True
        return "open-window", body
    if kind in ("arm", "close"):
        return kind + "-window", {"windowId": window}
    if kind == "buzz":
        return "simulate", {"controllerId": random.choice(IDS)}
    return {"reset": "reset", "legacy": "arm"}[kind], {}


def reference(name, body):
    path = "simulate/" + body["controllerId"] if name == "simulate" else name
    data = json.dumps(body).encode() if body and name != "simulate" else b""
    head = {"Content-Type": "application/json"} if data else {}
    req = urllib.request.Request(REF + path, data=data, headers=head, method="POST")
    return json.load(urllib.request.urlopen(req, timeout=5))


def same(type_, payload):
    payload = {k: v for k, v in (payload or {}).items() if k != "elapsedMs"}
    return type_ + " " + json.dumps(payload, sort_keys=True)


server = socket.create_server(("0.0.0.0", 8766))
conn, _ = server.accept()
bridge = mock_vps.Bridge(conn)
assert bridge.handshake(token)
threading.Thread(target=bridge.read, daemon=True).start()
bridge.wait(lambda o: False, 1)
reference("reset", {})
bridge.say({"cmd": "reset", "id": 0, "body": {}})
bridge.wait(lambda o: False, 1)
start = log.stat().st_size

got, differ, times = [], 0, []
for n in range(1, rounds + 1):
    name, body = step()
    state = reference(name, body)
    sent = time.perf_counter()
    bridge.say({"cmd": name, "id": n, "body": body})
    replies = bridge.wait(lambda o: o.get("reply") == n, 3)
    times.append((time.perf_counter() - sent) * 1000)
    mine = None
    for _, o in replies:
        if "judge" in o:
            got.append(same(o["judge"]["type"], o["judge"].get("payload")))
        elif o.get("reply") == n:
            mine = o["state"]
    if mine != state:
        differ += 1
        if differ <= 5:
            print("state differs after", name, body, "| ref", state, "| bridge", mine)
got += [same(o["judge"]["type"], o["judge"].get("payload"))
        for _, o in bridge.wait(lambda o: False, 2) if "judge" in o]
time.sleep(1)
with log.open("rb") as f:
    f.seek(start)
    text = f.read().decode("utf-8", errors="replace")
ref = [same(t, json.loads(p)) for t, p in re.findall(r"\[Judge\] \S+ ([A-Z_]+) (\{.*\})", text)]

at = next((i for i, (a, b) in enumerate(zip(ref, got)) if a != b), None)
if at is None and len(ref) != len(got):
    at = min(len(ref), len(got))
if at is not None:
    print("first difference at event %d:\n  ref    %s\n  bridge %s" % (at, ref[at:at + 1], got[at:at + 1]))
kinds = {}
for e in ref:
    kinds[e.split(" ")[0]] = kinds.get(e.split(" ")[0], 0) + 1
times.sort()
print(kinds)
print("%d commands: %d events from the reference, %d from the bridge, %d states differ"
      % (rounds, len(ref), len(got), differ))
print("command round trip: median %.0f ms, worst %.0f ms" % (times[len(times) // 2], times[-1]))
print("PASS" if at is None and not differ else "FAIL")
