"""Generate the compatibility ID from Git blobs, independent of CRLF checkout."""
import hashlib, json, os, subprocess, sys
from pathlib import Path

WORKFLOW = ".github/workflows/framewarp.yml"
ENGINE = {"framewarp/"+p for p in ("fresh_mouse.h", "fg_lead.h", "live/engine.h",
                                   "live/engine.cpp", "live/weapon.h", "live/profiles.h", "live/calibrate.h",
                                   "live/prediction.h", "live/forecast.h", "live/rig.h",
                                   "live/adapters.h", "cp_holo.hlsl", "cp_pack.hlsl")}
def git(*args):
    return subprocess.check_output(["git",*args])

TEST = "test/framewarp-phase8-production"
PROD = "feat/universal-framewarp-mfg"

def branch():
    name = os.environ.get("GITHUB_REF_NAME", TEST)
    if name not in (TEST, PROD):
        raise ValueError("Unsupported FrameWarp release branch")
    return name

def full_build():
    if (branch() != TEST or os.getenv("GITHUB_EVENT_NAME") != "push" or
            os.getenv("GITHUB_RUN_ATTEMPT") != "1" or not os.getenv("BEFORE")):
        return True
    if os.environ["BEFORE"] != git("rev-parse","HEAD^").decode().strip():
        return True
    changed = set(git("diff","--no-renames","--name-only","HEAD^","HEAD").decode().splitlines())
    return not changed or not changed.issubset(ENGINE)

def package():
    commit = git("rev-parse","HEAD").decode().strip()
    assert commit == os.environ.get("GITHUB_SHA",commit)
    records = git("ls-tree","-r","HEAD","--","framewarp",WORKFLOW).splitlines()
    host = hashlib.sha256(branch().encode()+b"\n"+b"\n".join(r for r in records if r.split(b"\t")[1].decode() not in ENGINE)).hexdigest()
    wf = hashlib.sha256(git("show","HEAD:"+WORKFLOW)).hexdigest()
    Path("framewarp/live/pins.py").write_text(f'BRANCH="{branch()}"\nHOST="{host}"\nWORKFLOW_HASH="{wf}"\n')
    Path("framewarp/live/pins.h").write_text(f'#pragma once\n#define FW_HOST "{host}"\n')
    dll = Path("FrameWarpEngine.dll").read_bytes()
    Path("engine.json").write_text(json.dumps(dict(schema=1,host=host,commit=commit,
        sha256=hashlib.sha256(dll).hexdigest())),encoding="ascii")

if __name__=="__main__":
    if sys.argv[1:] == ["--scope"]:
        with open(os.environ["GITHUB_OUTPUT"],"a",encoding="utf-8") as out:
            print("full="+str(full_build()).lower(), file=out)
    else:
        package()
