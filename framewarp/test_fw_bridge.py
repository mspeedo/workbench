import base64, json, gzip, tempfile, unittest, os
from unittest import mock
import fw_bridge as b

class Fake:
    def __init__(self): self.files={}
    def get(self,name):
        return {"sha":"one","content":base64.b64encode(json.dumps(self.files[name]).encode())}
    def put(self,name,obj,replace=False):
        if not replace and name in self.files:raise AssertionError()
        self.files[name]=obj

class Tests(unittest.TestCase):
    def test_local_token(self):
        with tempfile.TemporaryDirectory() as d, mock.patch.dict(os.environ, X36_BRIDGE_TOKEN=""):
            home=b.Path(d)
            with mock.patch.object(b,"HOME",home), mock.patch.object(b,"KEY",home/"user"/"key"):
                b.KEY.parent.mkdir()
                (b.KEY.parent/"token.txt").write_text("fallback")
                self.assertEqual(b.token(),"fallback")
                local=home/"token.txt"
                local.write_text("   ")
                self.assertEqual(b.token(),"fallback")
                local.write_text(" dummy\r\n",encoding="utf-8-sig")
                b.KEY.write_bytes(b"unused")
                self.assertEqual(b.token(),"dummy")
                with mock.patch.object(b.sys,"argv",["bridge"]), mock.patch.object(b,"Git") as git, mock.patch("builtins.input"):
                    b.main()
                    git.assert_called_once_with("dummy")
                    self.assertEqual(b.KEY.read_bytes(),b"unused")
                os.environ["X36_BRIDGE_TOKEN"]="override"
                self.assertEqual(b.token(),"override")

    def test_protocol(self):
        for req in [{"op":"shell"},{"op":"render","path":"."},{"op":"gpu","seconds":99},
                    {"op":"status","raw":1},{"op":"render","format":-1}]:
            with self.assertRaises(ValueError): b.validate(req)
        for obj in [{"session":"other","seq":5},{"session":"a","seq":2}]:
            self.assertIsNone(b.parse(json.dumps(obj),"a",2))
        self.assertNotIn("secret",b.redact("path C:\\secret\\file"))
        with self.assertRaises(ValueError): b.trace_file(b.HOME,"../trace.csv")

    def test_capture(self):
        with tempfile.TemporaryDirectory() as td:
            b.HOME=b.Path(td).resolve()
            data=b"frame,entry_ms,sample_ms,submit_ms,finish_ms,size,slot,warped,depth_source,hud,vfov,gpu_common_ms,gpu_compose_ms,gpu_warp_blit_ms\n1,0,1,1,1,4,0,1,2,0,1.0,0.1,0,0.2\n"
            name="FrameWarp-20261227-000000-000.csv"
            (b.HOME/name).write_bytes(data)
            git=Fake()
            link=b.Link(bytearray(b.SIZE));link.write(0,1)
            session=b.Session(git,link,"a",lambda:True)
            def game(delay):
                if link.read(8)==link.read(12):return
                link.mem[64:64+len(name)]=name.encode()
                link.write(36,1)
                link.write(12,link.read(8))
            session.wait=game
            git.files["sessions/a/request.json"]={"session":"a","seq":1,"jobs":[
                {"op":"survey","seconds":10},{"op":"render","scope":"all","format":90},{"op":"status"}]}
            session.poll();session.poll()
            self.assertEqual(link.read(8),2)
            result=git.files["sessions/a/1/result.json"]["results"][0]
            self.assertEqual(result["summary"]["slots"]["4x/0"],[1,1,1,0])
            self.assertEqual(gzip.decompress(base64.b64decode(git.files["sessions/a/1/0-csv-0.json"]["gzip_part"])),data)
            link.write(0,0)
            with self.assertRaises(b.End): session.check()

    @unittest.skipUnless(os.name=="nt","Windows user storage")
    def test_dpapi(self):
        self.assertEqual(b.protect(b.protect(b"test",True)),b"test")
if __name__=="__main__":unittest.main()
