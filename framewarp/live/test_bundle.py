"""Boot the packaged helper against a local mapping without network credentials."""
import os,secrets,subprocess
from fw_bridge import Link,SIZE,mmap
session=secrets.token_hex(16)
env=dict(os.environ)
env.pop("X36_BRIDGE_TOKEN",None)
env["LOCALAPPDATA"]=os.path.abspath("empty-test-profile")
with mmap.mmap(-1,SIZE,tagname="Local\\FrameWarpLive_"+session) as mem:
    link=Link(mem,lambda:True)
    link.write(0,1)
    subprocess.run(["dist/FrameWarpBridge.exe","--session",session,"--pid",str(os.getpid())],
                   env=env,timeout=60,check=True)
    assert link.read(4)==4,"expected missing credential report"
print("Packaged bridge connected to shared memory and rejected missing credentials")
