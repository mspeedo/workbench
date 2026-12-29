"""CI smoke test against GitHub's actual redirect and digest, no activation."""
import os,time
from fw_bridge import Actions,unpack,Path
a=Actions(os.environ["GH_TOKEN"])
for attempt in range(4):
    try:
        data=a.download(int(os.environ["ARTIFACT"]))
        assert unpack(data,"sha256:"+os.environ["DIGEST"],os.environ["GITHUB_SHA"])==Path("FrameWarpEngine.dll").read_bytes()
        print("Verified published engine ZIP")
        break
    except Exception as exc:
        print(type(exc).__name__,getattr(exc,"code",None))
        if attempt==3: raise SystemExit("Actions download verification failed")
        time.sleep(3)
