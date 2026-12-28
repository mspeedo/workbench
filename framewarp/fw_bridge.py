"""Local companion for Universal FrameWarp. Standard library only."""
import argparse, base64, csv, ctypes as ct, getpass, gzip, hashlib, io, json
import math, mmap, os, re, statistics, struct, sys, time, urllib.error, urllib.request
from pathlib import Path

REPO = "mspeedo/x36-bridge-mailbox"
ROOT = "https://api.github.com/repos/" + REPO
OPS = {"status":1, "render":2, "timing":3, "gpu":4, "survey":5, "logs":6, "s2view":7}
SIZE = 4096 + 4096*512
CODES = {2:"busy, game not foreground or own presentation", 3:"recording failed or cancelled", 4:"Enable STALKER 2 enhancements in STALKER 2"}
KEY = Path(os.getenv("LOCALAPPDATA","."))/"X36Bridge"/"framewarp.dpapi"
HOME = Path(sys.executable if getattr(sys,"frozen",False) else __file__).resolve().parent

class Blob(ct.Structure):
    _fields_=[("size",ct.c_uint32),("data",ct.c_void_p)]

def protect(data, save=False):
    buf=ct.create_string_buffer(data)
    src=Blob(len(data),ct.addressof(buf))
    dst=Blob()
    api=ct.windll.crypt32
    fn=api.CryptProtectData if save else api.CryptUnprotectData
    if not fn(ct.byref(src),None,None,None,None,1,ct.byref(dst)):
        raise ValueError("Windows credential storage failed")
    try:
        return ct.string_at(dst.data,dst.size)
    finally:
        ct.windll.kernel32.LocalFree(ct.c_void_p(dst.data))

def local_token():
    try:
        return (HOME/"token.txt").read_text(encoding="utf-8-sig").strip()
    except FileNotFoundError:
        return ""

def token():
    value=os.getenv("X36_BRIDGE_TOKEN","").strip()
    if value: return value
    value=local_token()
    if value: return value
    if KEY.is_file(): return protect(KEY.read_bytes()).decode().strip()
    return (KEY.parent/"token.txt").read_text(encoding="utf-8-sig").strip()

class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self,*args): return None

class Git:
    def __init__(self,key):
        self.key=key
        self.http=urllib.request.build_opener(NoRedirect())
        self.sha={}
        repo=self.api("")
        if repo.get("private") is not True or repo.get("full_name","").lower()!=REPO.lower():
            raise ValueError("Expected the private X36 mailbox")
        self.branch=repo["default_branch"]

    def api(self,path,obj=None):
        data=json.dumps(obj).encode() if obj is not None else None
        req=urllib.request.Request(ROOT+path,data=data,method="PUT" if data else "GET",
            headers={"Authorization":"Bearer "+self.key,"Accept":"application/vnd.github+json",
                     "User-Agent":"FrameWarpBridge/1","Content-Type":"application/json"})
        with self.http.open(req,timeout=12) as res:
            return json.loads(res.read(2_000_000))

    def get(self,path):
        try: return self.api("/contents/framewarp/"+path)
        except urllib.error.HTTPError as e:
            if e.code==404: return {}
            raise

    def put(self,path,obj,replace=False):
        data=json.dumps(obj,separators=(",",":"),allow_nan=False).encode()
        if len(data)>950000: raise ValueError("Result too large")
        body={"message":"FrameWarp diagnostics "+path,"branch":self.branch,
              "content":base64.b64encode(data).decode()}
        if replace and path not in self.sha: self.sha[path]=self.get(path).get("sha")
        if self.sha.get(path): body["sha"]=self.sha[path]
        try:
            result=self.api("/contents/framewarp/"+path,body)
            self.sha[path]=result["content"]["sha"]
        except urllib.error.HTTPError as e:
            if e.code in (409,422):
                self.sha.pop(path,None)
                if not replace:
                    old=self.get(path)
                    if base64.b64decode(old.get("content",""))==data: return
            raise

def validate(job):
    if isinstance(job,dict) and job.get("op")=="s2view":
        if set(job)-{"op","scene","frames","delay","raw"}: raise ValueError()
        if job.get("scene") not in ("holstered","equipped","ads","alternate","turn"): raise ValueError()
    elif not isinstance(job,dict) or set(job)-{"op","seconds","frames","scope","format","delay","raw","contains"}: raise ValueError()
    op=job.get("op")
    if op not in OPS or job.get("scope","screen") not in ("screen","all"): raise ValueError()
    for k,lo,hi in (("seconds",1,60),("frames",1,32),("format",0,255),("delay",0,120)):
        if k in job and (type(job[k])!=int or not lo<=job[k]<=hi): raise ValueError()
    if type(job.get("raw",True))!=bool or not isinstance(job.get("contains",""),str) or len(job.get("contains",""))>96: raise ValueError()
    return job

def parse(raw,session,last):
    if len(raw)>8192: raise ValueError()
    obj=json.loads(raw)
    if not isinstance(obj,dict) or obj.get("session")!=session: return None
    seq=obj.get("seq")
    if type(seq)!=int or not last<seq<2**31: return None
    jobs=obj.get("jobs")
    if not isinstance(jobs,list) or not 1<=len(jobs)<=8: raise ValueError()
    return seq,[validate(job) for job in jobs]

def summarize(data):
    rows=list(csv.DictReader(io.StringIO(data.decode("utf-8-sig"))))
    if not rows or len(rows)>24576: raise ValueError("Invalid trace")
    if any(r.get("before_green") or r.get("after_green") for r in rows): raise ValueError("Visual trace")
    def num(r,k): return float(r[k])
    def stats(x):
        if not x:return {}
        x=sorted(x)
        return {"mean":round(statistics.fmean(x),6),"p50":round(statistics.median(x),6),"p95":round(x[int(.95*(len(x)-1))],6)}
    slots={}
    for r in rows:
        key=r["size"]+"x/"+r["slot"]
        a=slots.setdefault(key,[0,0,0,0])
        a[0]+=1
        for i,k in enumerate(("warped","depth_source","hud"),1):a[i]+=int(num(r,k)>0)
    elapsed=num(rows[-1],"entry_ms")-num(rows[0],"entry_ms")
    gpu=("gpu_common_ms","gpu_compose_ms","gpu_warp_blit_ms")
    return {"rows":len(rows),"duration_ms":round(elapsed,2),
        "fps":round((len(rows)-1)*1000/elapsed,2) if elapsed>0 else None,
        "slot_fields":["frames","warped","depth","hud"],"slots":slots,
        "gpu_ms":stats([sum(num(r,k) for k in gpu) for r in rows if num(r,"warped") and all(num(r,k)>=0 for k in gpu)]),
        "vfov_radians":stats([num(r,"vfov") for r in rows if num(r,"vfov")>0])}

def trace_file(home,name):
    if not re.fullmatch(r"FrameWarp-[0-9]{8}-[0-9]{6}-[0-9]{3}\.csv",name): raise ValueError()
    p=home/name
    if p.is_symlink() or p.resolve().parent!=home or p.stat().st_size>32_000_000: raise ValueError()
    data=p.read_bytes()
    if not data.startswith(b"frame,entry_ms,sample_ms,submit_ms,finish_ms,"):raise ValueError()
    return data

def redact(line):
    line=re.sub(r"(?i)(?:[a-z]:[\\/]|\\\\).*","<local path>",line)
    line=re.sub(r"(?i)(?:github_pat_|gh[pousr]_)[a-z0-9_]+","<credential>",line)
    return line[:510]

def camera_comparison(native,cameras):
    # Rank consistent sample offsets, not a different nearest pose for each frame.
    # UE angles in degrees, XYZ in cm. Streamline VFOV is in radians.
    def forward(row):
        p,y=map(math.radians,row[4:6])
        return (math.cos(p)*math.cos(y),math.cos(p)*math.sin(y),math.sin(p))
    def angle(a,b):
        d=sum(x*y for x,y in zip(a,b))/(math.hypot(*a)*math.hypot(*b))
        return math.degrees(math.acos(max(-1,min(1,d))))
    cams={}
    for c in cameras:
        if c["flags"]&7==7 and math.hypot(*c["forward"])>0.95:
            cams.setdefault(c["token"],c)
    sl=sorted(cams.values(),key=lambda c:c["ms"])
    views=sorted(native)
    if min(len(views),len(sl))<4: return {"status":"too few samples"}
    rows=[]
    for offset in range(-6,7):
        pairs=[(views[i+offset],c) for i,c in enumerate(sl)
               if 0<=i+offset<len(views) and 0<=c["ms"]-views[i+offset][0]<=150]
        if len(pairs)<max(4,math.ceil(.65*min(len(views),len(sl)))): continue
        errors=[angle(forward(u),c["forward"]) for u,c in pairs]
        motion=max(angle(pairs[0][1]["forward"],c["forward"]) for u,c in pairs)
        delta=[c["ms"]-u[0] for u,c in pairs]
        rows.append(dict(offset=offset,pairs=len(pairs),motion_deg=motion,
                         median_deg=statistics.median(errors),max_deg=max(errors),
                         median_cm=statistics.median(math.dist(u[1:4],c["position"]) for u,c in pairs),
                         median_ms=statistics.median(delta)))
    if not rows: return {"status":"no consistent timing"}
    rows.sort(key=lambda r:(r["median_deg"],r["max_deg"],-r["pairs"]))
    best=rows[0]
    status="candidate"
    if best["motion_deg"]<1: status="need moving camera"
    elif best["median_deg"]>.15 or best["max_deg"]>.5 or best["median_cm"]>5: status="pose mismatch"
    elif len(rows)>1 and rows[1]["median_deg"]-best["median_deg"]<.05: status="ambiguous"
    return {"status":status,"offsets":rows[:3]}

def discovery(lines):
    native,probe=[],None
    cameras, draws, end = [], {}, None
    for line in lines:
        if not line.startswith("S2V "): continue
        _,kind,*v=line.split()
        if kind=="end" and len(v)==6:
            end=list(map(int,v))
        elif kind=="camera" and len(v)==29:
            cameras.append({"present":int(v[0]),"ms":float(v[1]),"token":int(v[2]),"flags":int(v[3]),
                "marker_to_sl_ms":None if v[4]=="-99999.0000" else float(v[4]),"vfov":float(v[5]),
                "near":float(v[6]),"forward":list(map(float,v[7:10])),"position":list(map(float,v[10:13])),
                "projection":list(map(float,v[13:]))})
        elif kind=="probe" and len(v)==4:
            probe=dict(zip(("state","calls","count","dropped"),map(int,v)))
        elif kind=="ue" and len(v)==8:
            row=list(map(float,v))
            if not all(map(math.isfinite,row)): raise ValueError("Invalid UE camera")
            native.append(row)
        elif kind=="draw" and len(v)==14:
            draws[tuple(v[:10])]={"calls":int(v[10]),"mask":int(v[11],16),
                "first_ms":float(v[12]),"last_ms":float(v[13])}
    if not end or len(cameras)!=end[2] or len(draws)!=end[3]:
        raise ValueError("Incomplete s2view data. Use the matching add-on.")
    extra={}
    if probe is not None:
        if probe["count"]!=len(native): raise ValueError("Incomplete UE camera trace")
        probe["comparison"]=camera_comparison(native,cameras) if not probe["dropped"] and not end[5] else {"status":"overflow"}
        extra["camera_probe"]=probe
    return {**extra,"start_present":end[0],"span":end[1],"cameras":cameras,"unique_draws":end[3],
            "dropped_draws":end[4],"dropped_cameras":end[5]},draws

def candidates(baseline,draws):
    # Presence in distinct presents ranks above repeated instancing in one frame.
    ranked=[]
    for key,row in draws.items():
        vs,ps,count,instances,first,flags,w,h,fmt,colors=key
        seen=row["mask"].bit_count()
        if key in baseline or seen<2 or int(vs,16)==0 or int(instances)!=1: continue
        ranked.append({"vs":vs,"ps":ps,"indices":int(count),"first_index":int(first),
            "flags":int(flags),"target":[int(w),int(h),int(fmt),int(colors)],"presents":seen,**row})
    return sorted(ranked,key=lambda r:(-r["presents"],-int(bool(r["flags"]&2)),r["calls"],r["vs"]))

class Link:
    def __init__(self,mem): self.mem=mem
    def read(self,offset): return struct.unpack_from("<I",self.mem,offset)[0]
    def write(self,offset,n): struct.pack_into("<I",self.mem,offset,n)
    def string(self,pos,n): return self.mem[pos:pos+n].split(b"\0",1)[0].decode("utf8","replace")
    def snapshot(self):
        return {"game":self.string(192,192),"resolution":[self.read(48),self.read(52)],
                "present":self.read(44),"flags":self.read(56),"capture_state":self.read(40),
                "state":redact(self.string(384,256))}
    def logs(self,start,match):
        last=self.read(32)
        lines=[redact(self.string(4096+(i%4096)*512,512)) for i in range(max(start,last-4096),last)]
        return [s for s in lines if match.lower() in s.lower() and "Frame Warp trace:" not in s]
    def submit(self,job):
        if self.read(8)!=self.read(12): raise ValueError("Busy")
        for off,val in [(16,OPS[job["op"]]),(20,job.get("seconds",12)),(24,job.get("frames",8)),
                        (28,int(job.get("scope")=="all")),(60,job.get("format",0))]:
            self.write(off,val)
        req=self.read(8)+1
        self.write(8,req)
        return req

class End(Exception): pass

class Session:
    def __init__(self,git,link,sid,alive):
        self.git,self.link,self.sid,self.alive=git,link,sid,alive
        self.base="sessions/"+sid+"/"
        self.last=0
        self.etag=None
        self.holstered=None

    def check(self):
        if not self.link.read(0) or not self.alive(): raise End()

    def wait(self,delay):
        end=time.monotonic()+delay
        while time.monotonic()<end:
            self.check()
            time.sleep(min(.25,max(0,end-time.monotonic())))

    def put(self,path,obj,replace=False):
        for delay in (1,3,8,15,30,60):
            self.check()
            try:
                self.git.put(path,obj,replace)
                return
            except (OSError,ValueError):
                self.link.write(4,3)
                self.wait(delay)
        raise OSError("GitHub write unavailable")

    def publish(self,state):
        self.put("status.json",{"version":1,"session":self.sid,"state":state,
            "updated":int(time.time()),"last_seq":self.last,"ops":list(OPS),
            "request":"framewarp/"+self.base+"request.json",**self.link.snapshot()},True)

    def pack(self,path,data):
        z=gzip.compress(data,compresslevel=4,mtime=0)
        files=[]
        for i in range(0,len(z),450000):
            name=path+"-"+str(i//450000)+".json"
            self.put(name,{"gzip_part":base64.b64encode(z[i:i+450000]).decode()})
            files.append("framewarp/"+name)
        return {"parts":files,"bytes":len(data),"sha256":hashlib.sha256(data).hexdigest()}

    def run_job(self,job,path):
        self.wait(job.get("delay",0))
        op=job["op"]
        link=self.link
        if op=="s2view" and job["scene"]=="holstered": self.holstered=None
        start=link.read(32)
        result={"op":op}
        if op not in ("logs","status"):
            req=link.submit(job)
            stop=time.monotonic()+job.get("seconds",12)+90
            while link.read(12)!=req:
                if time.monotonic()>stop: return {"error":"Game did not acknowledge. Check the game window."}
                self.wait(.15)
            code=link.read(36)
            if code!=1:result["error"]=CODES.get(code,"Unknown capture error")
            elif op in ("gpu","timing","survey"):
                data=trace_file(HOME,link.string(64,128))
                result["summary"]=summarize(data)
                if job.get("raw",True):result["csv"]=self.pack(path+"-csv",data)
        result.update(link.snapshot())
        if op=="s2view" and "error" not in result:
            scene=job["scene"]
            lines=link.logs(start,"S2V ")
            summary,draws=discovery(lines)
            result.update(scene=scene,summary=summary)
            usable=bool(summary["cameras"] and draws and not summary["dropped_draws"] and not summary["dropped_cameras"])
            result["usable"]=usable
            if scene=="holstered":
                self.holstered=(path,set(draws)) if usable else None
            elif self.holstered and usable:
                result["baseline"]=self.holstered[0]
                matches=candidates(self.holstered[1],draws)
                result["candidate_count"]=len(matches)
                result["candidates"]=matches[:40]
            if job.get("raw",True):
                result["log"]=self.pack(path+"-view",("\n".join(lines)+"\n").encode())
        elif op!="status" and op!="s2view":
            lines=link.logs(max(0,start-4096) if op=="logs" else start,job.get("contains",""))
            result["lines"]=len(lines)
            result["tail"]=lines[-12:]
            if len(lines)>12:
                result["log"]=self.pack(path+"-log",("\n".join(lines)+"\n").encode())
        return result

    def poll(self):
        meta=self.git.get(self.base+"request.json")
        if not meta or meta.get("sha")==self.etag:return
        try:
            request=parse(base64.b64decode(meta["content"]),self.sid,self.last)
        except (ValueError,TypeError,KeyError):
            self.put(self.base+"rejected.json",{"sha":meta.get("sha"),"error":"Invalid request"},True)
            request=None
        if not request:
            self.etag=meta.get("sha")
            return
        seq,jobs=request
        self.link.write(4,2)
        root=self.base+str(seq)+"/"
        # Claim before execution so a result-upload retry cannot repeat a capture.
        self.put(root+"accepted.json",{"seq":seq,"time":int(time.time())})
        self.last=seq
        self.etag=meta.get("sha")
        results=[]
        for i,job in enumerate(jobs):
            self.check()
            try: result=self.run_job(job,root+str(i))
            except (ValueError,KeyError,OSError,TypeError,IndexError) as e:
                result={"op":job["op"],"error":type(e).__name__}
            results.append(result)
            if len(jobs)>1:self.put(root+str(i)+"-result.json",result)
        self.put(root+"result.json",{"seq":seq,"session":self.sid,"results":results})
        self.publish("online")

    def run(self):
        self.publish("online")
        update=time.monotonic()+180
        while True:
            self.check()
            try:
                self.link.write(4,1)
                self.poll()
                if time.monotonic()>=update:
                    self.publish("online")
                    update=time.monotonic()+180
                self.wait(5)
            except OSError:
                self.link.write(4,3)
                self.wait(20)

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--session")
    parser.add_argument("--pid",type=int)
    args=parser.parse_args()
    if not args.session:
        print("FrameWarp diagnostics | private "+REPO+" | fine-grained Contents read/write")
        try:
            key=local_token()
            if key:
                Git(key)
                print("Verified token.txt beside the bridge. Start remote diagnostics in the overlay.")
            else:
                key=getpass.getpass("Mailbox-only token (hidden): ").strip()
                Git(key)
                KEY.parent.mkdir(exist_ok=True,parents=True)
                KEY.write_bytes(protect(key.encode(),True))
                print("Saved for this Windows user. Start remote diagnostics in the overlay.")
        except Exception:print("Could not verify or store the token.")
        input("Press Enter to close.")
        return
    if not re.fullmatch("[0-9a-f]{32}",args.session) or not args.pid:return
    kernel=ct.windll.kernel32
    kernel.OpenProcess.restype=ct.c_void_p
    process=ct.c_void_p(kernel.OpenProcess(0x100000,False,args.pid))
    if not process.value:return
    with mmap.mmap(-1,SIZE,tagname="Local\\FrameWarp_"+args.session) as mem:
        link=Link(mem)
        if not link.read(0):return
        session=None
        try:
            github=Git(token())
            session=Session(github,link,args.session,lambda:kernel.WaitForSingleObject(process,0)==258)
            session.run()
        except End:
            link.write(4,5)
        except Exception:
            link.write(4,4 if session is None else 3)
        finally:
            kernel.CloseHandle(process)
            if session:
                try:
                    github.put(session.base+"closed.json",{"closed":int(time.time())})
                    status=github.get("status.json")
                    if json.loads(base64.b64decode(status["content"])).get("session")==args.session:
                        github.sha["status.json"]=status["sha"]
                        github.put("status.json",{"state":"closed","session":args.session,"updated":int(time.time())},True)
                except Exception: pass

if __name__=="__main__": main()
