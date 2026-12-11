"""Tests and settings are refused while a round is open. Run with
tools/hive_relay.py, after pointing the bridge at this machine:
uplink ws://<laptop ip>:8766/ws/hive <token>   (HIVE_TOKEN holds <token>)
"""
import json, os, pathlib, socket, sys, threading, time
from common import View, bridge, post
sys.path.insert(0, str(pathlib.Path(__file__).parent.parent))
import mock_vps

tok = os.environ["HIVE_TOKEN"]


def since(n):
    return [e["obj"] for e in v.ev[n:] if e.get("dir") == "in"]


v = View("guard"); time.sleep(3)
s=socket.create_server(("0.0.0.0",8766)); s.settimeout(60); c,_=s.accept(); b=mock_vps.Bridge(c); assert b.handshake(tok)
threading.Thread(target=b.read,daemon=True).start(); b.wait(lambda o:False,2)
def cmd(i,name,body={}): b.say({"cmd":name,"id":i,"body":body}); b.wait(lambda o:o.get("reply")==i,3)
def code(o): return post(o)
def check(n,ok,i=""): print("PASS" if ok else "FAIL",n,i)
tie={"buzzair":"test","mode":"soak","count":600,"interval_ms":100,"e2e":True}
check("test allowed with no round",code(tie)==204)
time.sleep(2); n=len(v.ev); cmd(1,"open-window",{"windowId":"g","eligibleControllers":[],"earlyBuzzPenalty":False}); time.sleep(2)
check("opening a round stops the running test",any(o.get("buzzair")=="test" and o.get("mode")=="stop" for o in [json.loads(e["line"]) for e in v.ev[n:] if e.get("dir")=="out" and e["line"].startswith("{")]))
n=len(v.ev); time.sleep(3); k=sum("controllerId" in o for o in since(n)); check("no more test presses",k==0,k)
for name,o,want in [("new test refused",tie,409),("channel change refused",{"buzzair":"set_channel","channel":"auto"},409),("clear numbers refused",{"buzzair":"clear_labels"},409),("hand-made game line refused",{"type":"RESET"},409),("status allowed",{"buzzair":"status"},204),("labels allowed",{"buzzair":"labels"},204),("test stop allowed",{"buzzair":"test","mode":"stop"},204)]:
    got=code(o); check(name,got==want,got)
check("page shows a round open",bridge()["round_open"] is True)
cmd(2,"close-window",{"windowId":"g"}); time.sleep(1)
check("allowed again after the round",code({"buzzair":"labels"})==204 and code(tie)==204); code({"buzzair":"test","mode":"stop"})
