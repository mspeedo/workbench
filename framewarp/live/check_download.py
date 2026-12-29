"""Read back this job's artifact through the real GitHub API. Never execute it."""
import os,time
from fw_bridge import Actions,Path,Rejected

class Inspect(Actions):
    def api(self,path):
        obj=super().api(path)
        # This smoke test is itself running. Exercise all remaining checks
        # on the live response. This module is never imported by the bridge.
        if path==f"/actions/runs/{run}":
            assert obj["status"]=="in_progress" and obj["conclusion"] is None
            obj=dict(obj,status="completed",conclusion="success")
        if path.endswith("/artifacts"):
            match=next(a for a in obj["artifacts"] if a["id"]==int(os.environ["ARTIFACT"]))
            assert match["digest"]=="sha256:"+os.environ["DIGEST"]
        return obj

run=int(os.environ["GITHUB_RUN_ID"])
a=Inspect(os.environ["GH_TOKEN"])
for attempt in range(4):
    try:
        assert a.verify(run,os.environ["GITHUB_SHA"])==Path("FrameWarpEngine.dll").read_bytes()
        print("Verified Actions metadata, pinned workflow, branch, archive and DLL")
        break
    except Exception as exc:
        print(type(exc).__name__,getattr(exc,"code",None),str(exc) if isinstance(exc,(Rejected,KeyError)) else "")
        if attempt==3: raise SystemExit("Actions download verification failed")
        time.sleep(3)
