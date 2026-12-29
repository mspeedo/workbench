"""Cross-language Windows mapping exercise, no private mailbox required."""
import os, secrets, subprocess
from fw_bridge import Link, SIZE, mmap, Path

name="Local\\FrameWarpLive_"+secrets.token_hex(16)
class Package:
    def verify(self,run,commit):
        return Path("FrameWarpEngine.dll").read_bytes()
class TestLink(Link):
    def write(self,offset,value):
        super().write(offset,value)
        if offset==8:
            subprocess.run(["remote-test.exe",name],timeout=30,check=True)
with mmap.mmap(-1,SIZE,tagname=name) as mem:
    link=TestLink(mem,lambda:True)
    link.write(0,1)
    link.write(20,1)
    link.execute(dict(op="deploy",run=1,commit=os.environ["GITHUB_SHA"]),Package())
    assert link.read(0) and link.snapshot()["previous"]==os.environ["GITHUB_SHA"]
    assert link.snapshot()["active"]=="built-in"
