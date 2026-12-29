import base64, io, json, unittest, zipfile, threading
import fw_bridge as b

commit="a"*40
sid="b"*32
request=dict(session=sid,seq=1,op="deploy",run=12,commit=commit)
dll=b"MZsigned-test-data"

def package(extra=False,host=b.HOST):
    f=io.BytesIO()
    with zipfile.ZipFile(f,"w") as z:
        z.writestr("FrameWarpEngine.dll",dll)
        z.writestr("engine.json",json.dumps(dict(schema=1,host=host,sha256=b.sha(dll),commit=commit)))
        if extra:z.writestr("../bad","extra")
    return f.getvalue()

class Mock(b.Actions):
    def __init__(self):
        repo=dict(id=b.SOURCE_ID,full_name=b.SOURCE)
        self.run=dict(id=12,event="push",status="completed",conclusion="success",head_sha=commit,
            repository=repo,head_repository=repo,head_branch=b.BRANCH,path=b.FLOW,run_attempt=1)
        self.data=package()
        self.head=commit
        self.workflow=b.Path(b.FLOW).read_bytes().replace(b"\r\n",b"\n")
        self.art=dict(id=555,expired=False,size_in_bytes=len(self.data),name=b.ENGINE,
            digest="sha256:"+b.sha(self.data),workflow_run=dict(id=12,head_sha=commit,
            repository_id=b.SOURCE_ID,head_repository_id=b.SOURCE_ID,head_branch=b.BRANCH))
    def api(self,path):
        return {"/actions/runs/12":self.run,"/actions/runs/12/artifacts":{"artifacts":[self.art]},
                "/git/ref/heads/"+b.BRANCH:{"object":{"sha":self.head}},
                "/contents/"+b.FLOW+"?ref="+commit:{"content":base64.b64encode(self.workflow)}}[path]
    def download(self,ident):
        assert ident==555
        return self.data

class Tests(unittest.TestCase):
    def test_strict_envelope(self):
        self.assertEqual(request,b.validate(json.dumps(request),sid,0))
        for change in (dict(seq=True),dict(seq=0),dict(session="bad"),dict(url="x"),dict(op="timing"),dict(run=-1)):
            with self.assertRaises(b.Rejected): b.validate(json.dumps({**request,**change}),sid,0)
        with self.assertRaises(b.Rejected): b.validate(json.dumps(request),sid,1)
    def test_source(self):
        self.assertEqual(Mock().verify(12,commit),dll)
        for k,v in dict(event="pull_request",status="queued",conclusion="failure",head_sha="b"*40,
                        head_repository=dict(id=1,full_name="fork"),head_branch="main",path="other",run_attempt=2).items():
            m=Mock()
            m.run[k]=v
            with self.assertRaises(b.Rejected): m.verify(12,commit)
        for k,v in dict(data=b"tamper",workflow=b"changed",head="superseded").items():
            m=Mock()
            setattr(m,k,v)
            with self.assertRaises(b.Rejected): m.verify(12,commit)
        for data in (package(True),package(host="other")):
            with self.assertRaises(b.Rejected): b.unpack(data,"sha256:"+b.sha(data),commit)
    def test_mailbox(self):
        class Git:
            def __init__(self):
                self.answers={}
                self.poll=0
            def get(self,path):
                self.poll+=1
                if self.poll>1:raise b.End()
                return dict(type="file",sha="1",content=base64.b64encode(json.dumps(request).encode()))
            def put(self,path,data,replace=False):
                self.answers[path]=data
        class Game(b.Link):
            def write(self,offset,value):
                super().write(offset,value)
                if offset==8:
                    self.mem[40:80]=commit.encode()
                    self.write(32,1)
                    self.write(16,1)
                    super().write(8,0)
        mem=bytearray(b.SIZE)
        mem[324:324+len(b.HOST)]=b.HOST.encode()
        git=Git()
        game=Game(mem,lambda:True)
        game.write(0,1)
        game.write(20,1)
        with self.assertRaises(b.End): b.serve(git,Mock(),game,sid)
        response=git.answers["live/sessions/"+sid+"/1.json"]
        self.assertEqual(response["active"],commit)
        self.assertEqual(response["result"],"activated")
        self.assertEqual(response["version"],1)
    def test_session(self):
        mem=bytearray(b.SIZE)
        link=b.Link(mem,lambda:True)
        link.write(0,1)
        with self.assertRaises(b.Rejected):link.execute(request,Mock())
        link.write(20,1)
        def host():
            import time
            for _ in range(500):
                if link.read(8):break
                time.sleep(.01)
            link.write(16,1)
            link.write(8,0)
        t=threading.Thread(target=host,daemon=True)
        t.start()
        self.assertEqual(link.execute(request,Mock()),"activated")
        self.assertEqual(mem[512:512+len(dll)],dll)
        self.assertEqual(mem[250:290],commit.encode())
        self.assertEqual(mem[291:323],b.hashlib.sha256(dll).digest())
        link.write(0,0)
        with self.assertRaises(b.End):link.execute(request,Mock())
if __name__=="__main__":unittest.main()
