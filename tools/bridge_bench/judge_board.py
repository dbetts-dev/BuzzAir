"""The judge on the real board, and the console when the server fails. Run
with tools/hive_relay.py, after pointing the bridge at this machine:
uplink ws://<laptop ip>:8766/ws/hive <token>   (HIVE_TOKEN holds <token>)
Real Hive and 10 controllers. For the same-decisions comparison with
Brian's judge see ../judge_relay/.
"""
import collections, json, os, pathlib, socket, sys, threading, time
from common import View, bridge
from common import post as _send
sys.path.insert(0, str(pathlib.Path(__file__).parent.parent))
import mock_vps

tok = os.environ["HIVE_TOKEN"]


def post(o):
    return _send(o)


def since(n):
    return [e["obj"] for e in v.ev[n:] if e.get("dir") == "in"]


def judge(t, p):
    return {"type": t, "timestamp": int(time.time() * 1000), "payload": p}


RESET = judge("RESET", {})
v = View("judge-bench"); time.sleep(3)


def listen():
    s=socket.create_server(("0.0.0.0",8766)); s.settimeout(40); return s
def accept(s):
    c,_=s.accept(); c.setsockopt(socket.IPPROTO_TCP,socket.TCP_NODELAY,1); b=mock_vps.Bridge(c); assert b.handshake(tok)
    threading.Thread(target=b.read,daemon=True).start(); return b
n_id=[0]
def cmd(b,name,body=None):
    n_id[0]+=1; i=n_id[0]; t=time.perf_counter(); b.say({"cmd":name,"id":i,"body":body or {}})
    got=b.wait(lambda o:o.get("reply")==i,3); r=[o for _,o in got if o.get("reply")==i]
    return (r[0]["state"] if r else None),(time.perf_counter()-t)*1000,[o["judge"] for _,o in got if "judge" in o]
def events(b,secs): return [o["judge"] for _,o in b.wait(lambda o:False,secs) if "judge" in o]
def check(name,ok,info=""): print("PASS" if ok else "FAIL",name,info)
def soak_start(count): post({"buzzair":"test","mode":"soak","count":count,"interval_ms":60,"e2e":True})
def hive_out(n): return [json.loads(e["line"]) if "line" in e else e["obj"] for e in v.ev[n:] if e.get("dir")=="out"]
def page_ms():
    t=[]
    for i in range(20):
        a=time.time(); bridge(); t.append((time.time()-a)*1000)
    return max(t)
ids=[str(i) for i in range(1,11)]
s=listen(); b=accept(s)
first=events(b,2); check("state sent on connect",any(e["type"]=="WINDOW_STATE" for e in first))
rt=[cmd(b,"reset")[1] for _ in range(20)]; rt.sort(); check("command replies",rt[-1]<1000,"median %.0f ms, worst %.0f ms"%(rt[10],rt[-1]))
# open + arm, everyone presses
cmd(b,"open-window",{"windowId":"bench-1","eligibleControllers":[],"earlyBuzzPenalty":False}); st=cmd(b,"arm-window",{"windowId":"bench-1"})[0]
check("armed",st=={"windowId":"bench-1","windowState":"ARMED"},st)
n=len(v.ev); ev=[]
for i in ids: ev+=cmd(b,"simulate",{"controllerId":i})[2]
c=collections.Counter(e["type"] for e in ev)
check("one winner",c["BUZZ_ACCEPTED"]==1 and c["BUZZ_REJECTED"]==9,dict(c))
time.sleep(1); check("winner sent to the Hive",any(o.get("type")=="BUZZ_ACCEPTED" for o in hive_out(n)))
# early presses with a penalty
cmd(b,"open-window",{"windowId":"bench-2","eligibleControllers":ids,"earlyBuzzPenalty":True})
n=len(v.ev); ev=[]
for i in ids+ids: ev+=cmd(b,"simulate",{"controllerId":i})[2]
early=[e["payload"]["controllerId"] for e in ev if e["type"]=="BUZZ_EARLY"]
check("early press locks out once each",len(early)==len(set(early))==10,"%d early"%len(early))
time.sleep(1); lock=[o for o in hive_out(n) if o.get("type")=="WINDOW_STATE"]
sizes=[len(o["payload"].get("failedControllers",[])) for o in lock]
check("Hive told who is locked out",sizes and max(sizes)==19 and not any("eligibleControllers" in o["payload"] for o in lock),"list sizes %s"%sizes)
n=len(v.ev); cmd(b,"led-effect",{"effect":"flash","color":[1,2,3]}); time.sleep(1)
check("light effect reaches the Hive",any(o.get("event")=="LED_EFFECT" and o.get("effect")=="flash" for o in hive_out(n)))
# server dies while armed
cmd(b,"open-window",{"windowId":"bench-3","eligibleControllers":[],"earlyBuzzPenalty":False}); cmd(b,"arm-window",{"windowId":"bench-3"})
n=len(v.ev); s.close(); b.conn.shutdown(socket.SHUT_RDWR); b.conn.close(); died=time.time()
ms=page_ms(); check("server gone: page answers",ms<1000,"worst %.0f ms"%ms)
time.sleep(max(0,died+40-time.time()))
check("window closed after 30 s",any(o.get("type")=="RESET" for o in hive_out(n)))
n=len(v.ev); soak_start(10); time.sleep(6); got=sum("controllerId" in o for o in since(n))
check("server gone: console shows presses",got==100,"%d of 100"%got)
check("then the judge stays out of the way",not any(str(o.get("type","")).startswith("BUZZ") for o in hive_out(n)))
s=listen(); b=accept(s); back=events(b,2)
check("reconnects by itself",any(e["type"]=="WINDOW_STATE" and e["payload"]["windowState"]=="IDLE" for e in back))
# server stops reading
n=len(v.ev); m0=bridge()["missed_lines"]; soak_start(100); b2=None
b.conn.settimeout(None); mock_stop=threading.Event()
b.lines.put=lambda *a,**k: time.sleep(60)
ms=page_ms(); time.sleep(10); got=sum("controllerId" in o for o in since(n)); br=bridge()
check("server stalled: console unaffected",got==1000 and ms<1000,"%d of 1000 presses, page worst %.0f ms, missed %d"%(got,ms,br["missed_lines"]-m0))
br=bridge(); print("bridge: free",br["free_heap"],"low",br["min_free_heap"],"uptime",br["uptime_s"],"uplink",br["uplink"])
post(RESET); post({"buzzair":"test","mode":"stop"})
