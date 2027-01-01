"""Local companion for Universal FrameWarp. Standard library only."""
import argparse, base64, ctypes as ct, hashlib, io, json
import mmap, os, re, struct, sys, time, urllib.error, urllib.request
from pathlib import Path

REPO = "mspeedo/x36-bridge-mailbox"
ROOT = "https://api.github.com/repos/" + REPO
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
        if repo.get("id")!=1483461539 or repo.get("private") is not True or repo.get("full_name","").lower()!=REPO.lower():
            raise ValueError("Expected the private X36 mailbox")
        self.branch=repo["default_branch"]

    def api(self,path,obj=None):
        data=json.dumps(obj).encode() if obj is not None else None
        req=urllib.request.Request(ROOT+path,data=data,method="PUT" if data else "GET",
            headers={"Authorization":"Bearer "+self.key,"Accept":"application/vnd.github+json",
                     "User-Agent":"FrameWarpBridge/2","Content-Type":"application/json"})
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
        body={"message":"FrameWarp deployment "+path,"branch":self.branch,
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

import zipfile
from urllib.parse import urlparse
from pins import HOST, WORKFLOW_HASH

SOURCE = "mspeedo/workbench"
SOURCE_ID = 1415604848
BRANCH = "test/framewarp-phase6-universal"
FLOW = ".github/workflows/framewarp-live.yml"
ENGINE = "FrameWarp-Engine-x64"
LIMIT = 2**20
SIZE = 512 + LIMIT
PREFIX = "live/"
class Rejected(Exception): pass
def check(ok,reason):
    if not ok: raise Rejected(reason)

def sha(data):
    return hashlib.sha256(data).hexdigest()

def validate(raw,session,last):
    check(len(raw)<=1024,"oversized request")
    obj=json.loads(raw)
    check(type(obj) is dict and obj.get("session")==session,"wrong session")
    seq=obj.get("seq")
    check(type(seq) is int and last<seq<2**53,"invalid sequence")
    op=obj.get("op")
    keys={"op","session","seq"}
    if op=="deploy":
        keys.update(("run","commit"))
        check(type(obj.get("run")) is int and 0<obj["run"]<2**63,"invalid run")
        check(type(obj.get("commit")) is str and re.fullmatch("[a-f0-9]{40}",obj["commit"]),"invalid commit")
    else:
        check(op in ("status","restore"),"unknown operation")
    check(obj.keys()==keys,"unexpected fields")
    return obj

def unpack(data,digest,commit):
    check(len(data)<=2*LIMIT and digest=="sha256:"+sha(data),"Actions archive digest mismatch")
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        check(sorted(archive.namelist())==["FrameWarpEngine.dll","engine.json"],"unexpected ZIP contents")
        def member(name,limit):
            entry=archive.getinfo(name)
            check(0<entry.file_size<=limit and entry.compress_type in (0,8),"invalid ZIP entry")
            with archive.open(entry) as f:
                value=f.read(limit+1)
            check(len(value)==entry.file_size,"bad ZIP size")
            return value
        meta=json.loads(member("engine.json",1024))
        dll=member("FrameWarpEngine.dll",LIMIT)
    check(meta.get("host")==HOST,"restart with matching full host and bridge")
    check(meta==dict(schema=1,host=HOST,commit=commit,sha256=sha(dll)),"invalid manifest")
    check(dll[:2]==b"MZ","invalid DLL")
    return dll

class Actions:
    def __init__(self,key):
        self.http=urllib.request.build_opener(NoRedirect())
        self.key=key
    def request(self,path):
        return urllib.request.Request("https://api.github.com/repos/"+SOURCE+path,
            headers={"Authorization":"Bearer "+self.key,"Accept":"application/vnd.github+json",
                     "User-Agent":"FrameWarpBridge/2"})
    def api(self,path):
        with self.http.open(self.request(path),timeout=15) as res:
            return json.loads(res.read(2*LIMIT))
    def download(self,artifact):
        try:
            with self.http.open(self.request(f"/actions/artifacts/{artifact}/zip"),timeout=15):
                raise Rejected("missing artifact redirect")
        except urllib.error.HTTPError as e:
            if e.code!=302: raise
            url=e.headers["Location"]
        target=urlparse(url)
        check(target.scheme=="https" and target.port in (None,443) and not target.username
              and (target.hostname or "").endswith((".blob.core.windows.net",".actions.githubusercontent.com",
                  ".githubusercontent.com")),"unexpected download origin")
        # Never pass either token to the signed object storage URL.
        with self.http.open(urllib.request.Request(url),timeout=30) as res:
            return res.read(2*LIMIT+1)
    def verify(self,run,commit):
        path=f"/actions/runs/{run}"
        info=self.api(path)
        for key in ("repository","head_repository"):
            repo=info[key]
            check(repo["id"]==SOURCE_ID and repo["full_name"]==SOURCE,"wrong source")
        check(info["id"]==run and info["event"]=="push" and info["path"]==FLOW and
              info["head_branch"]==BRANCH and info["head_sha"]==commit and info["run_attempt"]==1 and
              info["status"]=="completed" and info["conclusion"]=="success","unapproved or incomplete run")
        workflow=self.api("/contents/"+FLOW+"?ref="+commit)
        check(sha(base64.b64decode(workflow["content"]))==WORKFLOW_HASH,"workflow changed, install matching full build")
        found=[a for a in self.api(path+"/artifacts")["artifacts"] if a["name"]==ENGINE]
        check(len(found)==1,"expected one engine package")
        artifact=found[0]
        origin=artifact["workflow_run"]
        check(not artifact["expired"] and 0<artifact["size_in_bytes"]<=2*LIMIT and
              origin["id"]==run and origin["head_sha"]==commit and origin["repository_id"]==SOURCE_ID and
              origin["head_repository_id"]==SOURCE_ID and origin["head_branch"]==BRANCH,"invalid artifact origin")
        data=self.download(int(artifact["id"]))
        dll=unpack(data,artifact["digest"],commit)
        check(self.api("/git/ref/heads/"+BRANCH)["object"]["sha"]==commit,"commit is no longer branch head")
        return dll

class End(Exception): pass

class Link:
    def __init__(self,mem,alive):
        self.mem,self.alive=mem,alive
    def read(self,offset):
        return struct.unpack_from("<I",self.mem,offset)[0]
    def write(self,offset,value):
        struct.pack_into("<I",self.mem,offset,value)
    def tick(self):
        if not self.read(0) or not self.alive(): raise End()
    def snapshot(self):
        while True:
            self.tick()
            n=self.read(28)
            if n%2:
                time.sleep(.01)
                continue
            def string(start,size):
                return self.mem[start:start+size].split(b"\0")[0].decode("ascii","replace")
            data=dict(active=string(40,41),version=self.read(32),previous=string(81,41),
                      previous_version=self.read(36),initialization=string(122,128),
                      allow_updates=bool(self.read(20)),host=string(324,65))
            if n==self.read(28): return data
    def execute(self,obj,actions):
        self.tick()
        if obj["op"]=="status": return "status"
        check(self.read(20)==1,"updates disabled locally")
        if obj["op"]=="deploy":
            dll=actions.verify(obj["run"],obj["commit"])
            self.mem[250:291]=obj["commit"].encode()+b"\0"
            self.mem[291:323]=hashlib.sha256(dll).digest()
            self.mem[512:512+len(dll)]=dll
            self.write(12,len(dll))
        self.tick()
        check(self.read(20)==1 and self.read(8)==0,"updates disabled or busy")
        self.write(8,1 if obj["op"]=="deploy" else 2)
        while self.read(8):
            self.tick()
            time.sleep(.03)
        check(self.read(16)==1,"activation refused, see initialization")
        return "activated" if obj["op"]=="deploy" else "restored"

def serve(git,actions,link,session):
    base=PREFIX+"sessions/"+session+"/"
    path=base+"request.json"
    last=0
    seen=None
    pending=None
    refresh=0
    def report():
        return dict(session=session,request="framewarp/"+path,seq=last,updated=int(time.time()),**link.snapshot())
    check(link.snapshot()["host"]==HOST,"host mismatch")
    while True:
        link.tick()
        try:
            if pending:
                git.put(base+str(last)+".json",pending)
                pending=None
                refresh=0
            if time.monotonic()>=refresh:
                git.put(PREFIX+"status.json",report(),True)
                refresh=time.monotonic()+120
            link.write(4,1)
            item=git.get(path)
            if item and item.get("type")=="file" and item["sha"]!=seen:
                seen=item["sha"]
                try:
                    check(item.get("size",0)<=1024,"oversized request")
                    obj=validate(base64.b64decode(item["content"]),session,last)
                except (Rejected,ValueError,TypeError,KeyError):
                    git.put(base+"rejected.json",dict(error="invalid or stale request",updated=int(time.time())),True)
                else:
                    last=obj["seq"]
                    link.write(4,2)
                    try:
                        result=link.execute(obj,actions)
                    except Rejected as e: result=str(e)
                    except urllib.error.HTTPError as e:
                        result=f"Actions HTTP {e.code}, check Actions read permission and run ID"
                    except End: raise
                    except Exception: result="engine verification or download failed"
                    pending=dict(result=result,op=obj["op"],**report())
                    continue
        except (urllib.error.URLError,TimeoutError,OSError,ValueError,KeyError):
            link.write(4,3)
        for _ in range(50):
            link.tick()
            time.sleep(.1)

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--session",required=True)
    parser.add_argument("--pid",type=int,required=True)
    args=parser.parse_args()
    if not re.fullmatch("[a-f0-9]{32}",args.session): return
    kernel=ct.windll.kernel32
    kernel.OpenProcess.restype=ct.c_void_p
    process=ct.c_void_p(kernel.OpenProcess(0x100000,False,args.pid))
    if not process.value:return
    with mmap.mmap(-1,SIZE,tagname="Local\\FrameWarpLive_"+args.session) as mem:
        link=Link(mem,lambda:kernel.WaitForSingleObject(process,0)==258)
        git=None
        try:
            link.tick()
            key=token()
            git=Git(key)
            extra=HOME/"actions-token.txt"
            actions=Actions(extra.read_text(encoding="utf-8-sig").strip() if extra.exists() else key)
            serve(git,actions,link,args.session)
        except End:
            if git:
                try: git.put(PREFIX+"sessions/"+args.session+"/closed.json",dict(closed=int(time.time())))
                except Exception: pass
        except Exception:
            link.write(4,4 if git is None else 5)
        finally: kernel.CloseHandle(process)

if __name__=="__main__": main()
