"""Stress test: this script plays a 20-controller Hive on the bridge's USB
serial. Stop tools/hive_relay.py first. Needs pyserial.
"""
import copy, json, os, threading, time
import serial
from common import PORT, View, bridge, post

HERE=os.path.dirname(os.path.abspath(__file__))
st=json.loads(json.loads(open(os.path.join(HERE,"status.json"),encoding="utf-8").read())["line"]); cs=st["controllers"]
while len(cs)<20:
    c=copy.deepcopy(cs[len(cs)%14]); c["id"]=str(len(cs)+1); c["mac"]="02:00:00:00:00:%02X"%len(cs); cs.append(c)
s=serial.Serial(); s.port=PORT; s.baudrate=115200; s.timeout=0.05; s.write_timeout=3; s.dtr=True; s.rts=False; s.open()
wl=threading.Lock(); hello_on=[True]; seen={"status":0}
def put(t):
    with wl: s.write(t.encode()+b"\n")
def hive():
    buf=b""; h=0
    while True:
        if hello_on[0] and time.time()-h>4: put('{"relay":{"hive_mac":"AC:27:6E:FA:B8:CC"}}'); h=time.time()
        buf+=s.read(512)
        while b"\n" in buf:
            l,buf=buf.split(b"\n",1)
            if l.startswith(b"{") and b'"status"' in l:
                seen["status"]+=1; st["uptime_s"]+=3; put(json.dumps(st,separators=(",",":")))
threading.Thread(target=hive,daemon=True).start()
R=[]
def check(name,ok,info=""):
    R.append(ok); print(("PASS " if ok else "FAIL ")+name+"  "+str(info),flush=True)
def ask(): return post(b'{"buzzair":"status"}')
time.sleep(6)
b0=bridge(); print("start",b0["fw"],b0["free_heap"],b0["battery_v"],flush=True)
# 1 takeover
a=View("aaa"); time.sleep(2); b=View("bbb"); time.sleep(2)
check("newest page takes over; old one is told", a.owners()[-1:]==["bbb"] and len(b.ev)>0, (a.owners(),len(b.ev)))
a.close(); a2=View("aaa"); time.sleep(2)
check("taken-over page cannot come back by itself", (a2.closed or not a2.ev) and bridge()["viewers"]==1, (a2.closed,len(a2.ev)))
n=b.statuses(); time.sleep(2.1); ask(); time.sleep(2); check("live page still gets status", b.statuses()==n+1)
x=View(""); time.sleep(2); check("page with no id (old version) refused while one is live", x.closed or not x.ev, (x.closed,len(x.ev)))
check("one viewer counted", bridge()["viewers"]==1, (bridge()["viewers"],bridge()["streams"]))
# 2 sharing
time.sleep(2.1); k=seen["status"]; t=time.time(); codes=[ask() for _ in range(20)]; took=time.time()-t; time.sleep(1.5)
check("status requests are shared (at most one per 2 s)", 1<=seen["status"]-k<=int(took/2)+1 and set(codes)=={204}, "%d in %.1f s"%(seen["status"]-k,took))
# 3 oversize and bad input
o=bridge()["oversize_lines"]; put('{"x":"'+"y"*13000+'"}'); time.sleep(2.5)
n=b.statuses(); ask(); time.sleep(2)
check("13 000-char line dropped, next status fine", bridge()["oversize_lines"]==o+1 and b.statuses()==n+1)
check("bad commands refused", [post(b"nonsense"),post(b"[1]"),post(b'{"a":"'+b"z"*5000+b'"}')]==[400,400,400])
# 4 press burst during monitoring: 200 lines, 20 ms apart, plus status polling
def burst(gap,count=200):
    start=len(b.ev)
    for i in range(count):
        put('{"controllerId":"%d"}'%(i%20+1)); 
        if i%75==0: ask()
        time.sleep(gap)
    time.sleep(3)
    return sum(1 for e in b.ev[start:] if "controllerId" in e["obj"])
for gap,count in ((0.05,200),(0.02,200),(0.002,40),(0.0,60),(0.002,200)):
    got=burst(gap,count); check("burst of %d presses %d ms apart all shown"%(count,gap*1000), got==count, "got %d"%got)
# 5 stalled viewer (sleeping phone)
b.close(); z=View("zzz",read=False)
low=10**9
for i in range(15): time.sleep(2.2); ask(); low=min(low,bridge()["free_heap"])
check("stalled page for 30 s: memory stays above 60 KB", low>60000, low)
c=View("ccc"); time.sleep(2); n=c.statuses(); time.sleep(0.5); ask(); time.sleep(2)
check("new page takes over from the stalled one", c.statuses()>n ); z.close()
# 6 churn
before=bridge()["free_heap"]
for i in range(150):
    v=View("churn%d"%i); time.sleep(0.15); 
    if i%2: v.close()
time.sleep(8); after=bridge()
check("150 rapid takeovers: no reboot, memory back", after["uptime_s"]>b0["uptime_s"] and after["free_heap"]>before-15000, (before,after["free_heap"],after["viewers"]))
stub=[View("stub%d"%i,stubborn=True) for i in range(8) if not time.sleep(0.5)]
d=View("ddd"); time.sleep(2); ask(); time.sleep(2); check("new page works with 8 stubborn old ones", d.statuses()>=1, bridge()["streams"])
for v in stub: v.close()
# 7 hive unplugged
hello_on[0]=False; time.sleep(15)
check("Hive unplugged: 503 and page told closed", ask()==503 and any(e["obj"].get("console")=="closed" for e in d.ev))
hello_on[0]=True; time.sleep(6); check("Hive back", ask()==204)
time.sleep(25); e=bridge(); check("closed streams are cleared", e["streams"]<=2, e["streams"]); print("missed",e["missed_lines"],"end free",e["free_heap"],"low",e["min_free_heap"],"drops",e["viewer_drops"],"uptime",e["uptime_s"])
print("%d/%d passed"%(sum(R),len(R)))
