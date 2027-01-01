"""Generate the compatibility ID from Git blobs, independent of CRLF checkout."""
import hashlib, json, os, subprocess
from pathlib import Path

WORKFLOW = ".github/workflows/framewarp-live.yml"
ENGINE = {"framewarp/"+p for p in ("fresh_mouse.h", "fg_lead.h", "live/engine.h",
                                   "live/engine.cpp", "live/weapon.h", "live/profiles.h", "live/calibrate.h",
                                   "live/prediction.h", "live/forecast.h", "live/rig.h",
                                   "live/adapters.h", "cp_holo.hlsl", "cp_pack.hlsl")}
def git(*args):
    return subprocess.check_output(["git",*args])

def package():
    commit = git("rev-parse","HEAD").decode().strip()
    assert commit == os.environ.get("GITHUB_SHA",commit)
    records = git("ls-tree","-r","HEAD","--","framewarp",WORKFLOW).splitlines()
    host = hashlib.sha256(b"\n".join(r for r in records if r.split(b"\t")[1].decode() not in ENGINE)).hexdigest()
    wf = hashlib.sha256(git("show","HEAD:"+WORKFLOW)).hexdigest()
    Path("framewarp/live/pins.py").write_text(f'HOST="{host}"\nWORKFLOW_HASH="{wf}"\n')
    Path("framewarp/live/pins.h").write_text(f'#pragma once\n#define FW_HOST "{host}"\n')
    dll = Path("FrameWarpEngine.dll").read_bytes()
    Path("engine.json").write_text(json.dumps(dict(schema=1,host=host,commit=commit,
        sha256=hashlib.sha256(dll).hexdigest())),encoding="ascii")

if __name__=="__main__": package()
