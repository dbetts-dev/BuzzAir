"""Shared by the Hive Bridge bench scripts: a console page client and the
bridge's HTTP calls. BRIDGE (default hivebridge.local) and BRIDGE_PORT
(default COM28) say where it is. The bridge must have no console password.
"""
import json
import os
import socket
import threading
import time
import urllib.error
import urllib.request

HOST = os.environ.get("BRIDGE", "hivebridge.local")
IP = socket.gethostbyname(HOST)  # once: .local lookups are slow
PORT = os.environ.get("BRIDGE_PORT", "COM28")


def bridge():
    return json.load(urllib.request.urlopen("http://%s/bridge" % IP, timeout=10))


def post(body):
    """POST a line to the Hive; returns the HTTP status."""
    if not isinstance(body, bytes):
        body = json.dumps(body).encode()
    req = urllib.request.Request("http://%s/send" % IP, data=body, headers={"Content-Type": "text/plain"})
    try:
        return urllib.request.urlopen(req, timeout=10).status
    except urllib.error.HTTPError as e:
        return e.code
    except OSError as e:
        return str(e)[:40]


class View:
    def __init__(self,sid,read=True,stubborn=False):
        self.sid=sid; self.stubborn=stubborn
        self.sock=socket.socket(); 
        if not read: self.sock.setsockopt(socket.SOL_SOCKET,socket.SO_RCVBUF,2048)
        self.sock.settimeout(10); self.sock.connect((IP,80))
        q="?id="+sid if sid else ""
        self.sock.sendall(("GET /events%s HTTP/1.1\r\nHost: x\r\nAccept: text/event-stream\r\n\r\n"%q).encode())
        self.ev=[]; self.closed=False
        if read: threading.Thread(target=self.run,daemon=True).start()
    def run(self):
        buf=b""
        try:
            self.sock.settimeout(60)
            while True:
                d=self.sock.recv(4096)
                if not d: break
                buf+=d
                while b"\n" in buf:
                    l,buf=buf.split(b"\n",1)
                    if l.startswith(b"data:"):
                        try:
                            got=json.loads(l[5:])
                            for o in (got if isinstance(got,list) else [got]):
                                o["obj"]={}
                                try: o["obj"]=json.loads(o["line"]) if o["line"].startswith("{") else {}
                                except ValueError: o["spoiled"]=1
                                self.ev.append(o)
                                if "owner" in o["obj"] and o["obj"]["owner"]!=self.sid and self.sid and not self.stubborn: self.close()
                        except Exception as x: self.ev.append({"bad":(len(l),l[:200],l[-200:],str(x)),"obj":{}})
        except Exception: pass
        self.closed=True
    def owners(self): return [e["obj"]["owner"] for e in self.ev if "owner" in e["obj"]]
    def statuses(self): return sum(1 for e in self.ev if e.get("dir")=="in" and e["obj"].get("buzzair")=="status")
    def close(self):
        try: self.sock.shutdown(2); self.sock.close()
        except Exception: pass
