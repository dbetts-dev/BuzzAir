"""End to end with a real Hive and controllers, test presses only. Run
tools/hive_relay.py (Hive and bridge) at the same time.
"""
import json, time
from common import View, bridge
from common import post as _send


def post(o):
    return _send(o)


def judge(t,p): return {"type":t,"timestamp":int(time.time()*1000),"payload":p}
RESET=judge("RESET",{})
TIE_IDS=["1","3","4","5","6","7"]  # six: the window is too short for all of them at 5 ms apart
v=View("e2e-run"); time.sleep(3); b0=bridge()
def since(n): return [e["obj"] for e in v.ev[n:] if e.get("dir")=="in"]
def wait(n,key,secs):
    end=time.time()+secs
    while time.time()<end:
        for o in since(n):
            if o.get("buzzair")==key: return o
        time.sleep(0.2)
def soak(count,interval,failed=()):
    post(RESET); time.sleep(1)
    if failed: post(judge("WINDOW_STATE",{"windowId":"bench","windowState":"ARMED","isSteal":False,"earlyBuzzPenalty":False,"failedControllers":list(failed)})); time.sleep(0.5)
    n=len(v.ev); m0=bridge()["missed_lines"]; t=time.time()
    post({"buzzair":"test","mode":"soak","count":count,"interval_ms":interval,"e2e":True})
    res=wait(n,"test_result",count*interval*1.6/1000+30); time.sleep(3)
    got={}; drop={}
    for o in since(n):
        if "controllerId" in o: got[o["controllerId"]]=got.get(o["controllerId"],0)+1
        if o.get("buzzair")=="dropped": drop[o["id"]]=drop.get(o["id"],0)+1
    post(RESET)
    return res,got,drop,bridge()["missed_lines"]-m0,time.time()-t
def report(name,res,got,drop,missed,took,failed=()):
    if not res: print("FAIL",name,"no test_result reached the page; lines",sum(got.values())); return
    cs=res["controllers"]; sent=sum(c["sent"] for c in cs); radio=sum(c["received"] for c in cs); lines=sum(got.values())
    exp=sum(c["sent"] for c in cs if c["id"] not in failed)
    bad={c["id"]:(c["sent"],c["received"],got.get(c["id"],0),drop.get(c["id"],0)) for c in cs if got.get(c["id"],0)!=(0 if c["id"] in failed else c["sent"])}
    print("PASS" if not bad else "FAIL",name,"| %d controllers, %d pressed, %d reached the Hive, %d/%d lines on the page, missed %d, %.0f s"%(len(cs),sent,radio,lines,exp,missed,took))
    if bad: print("     id:(sent,radio,lines,dropped)",bad)
    if failed: print("     locked-out",failed,"dropped by Hive:",{i:drop.get(i,0) for i in failed})
post({"buzzair":"status"}); time.sleep(3)
report("end to end, 100 presses each",*soak(100,60))
report("controller 1 locked out",*soak(30,60,("1",)),failed=("1",))
# near-simultaneous presses: is the order on the page the order they fired?
post(RESET); time.sleep(1)
for gap in (5000,2000,1000):
    n=len(v.ev); post({"buzzair":"test","mode":"tie","rounds":50,"spacing_us":gap,"e2e":True,"ids":TIE_IDS}); res=wait(n,"test_result",60); time.sleep(2)
    rounds=[]; 
    for o in since(n):
        if o.get("buzzair")=="tie_fire": rounds.append((o["order"],[]))
        elif "controllerId" in o and rounds: rounds[-1][1].append(o["controllerId"])
    full=sum(len(a)==len(b) for a,b in rounds); first=sum(bool(b) and a[0]==b[0] for a,b in rounds); order=sum(a==b for a,b in rounds)
    print("tie %d us apart: %d rounds seen, all presses shown %d, first correct %d, full order correct %d"%(gap,len(rounds),full,first,order)); post(RESET); time.sleep(1)
post({"buzzair":"test","mode":"stop"}); b=bridge()
print("bridge: free",b["free_heap"],"low",b["min_free_heap"],"missed total",b["missed_lines"]-b0["missed_lines"],"rebooted",b["uptime_s"]<b0["uptime_s"],"battery",b.get("battery_v"),b.get("battery_pct"))
