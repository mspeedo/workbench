#!/usr/bin/env python3
import os,json,pathlib,subprocess,re
P=pathlib.Path
w=P(os.environ["GITHUB_WORKSPACE"]); tmp=P(os.environ["RUNNER_TEMP"])
q=json.loads((w/"maintenance/dec8-request.json").read_text())
report=w/"maintenance/results/dec8-report.txt";report.parent.mkdir(parents=True,exist_ok=True)
report.write_text("Request "+q["id"]+"\nRun https://github.com/"+os.environ["GITHUB_REPOSITORY"]+"/actions/runs/"+os.environ["GITHUB_RUN_ID"]+"\n")
def log(s):
    with report.open("a") as f:f.write(str(s)+"\n")
    print(s,flush=True)
def git(d,*a,ok=True):
    p=subprocess.run(["git","-c","core.hooksPath=/dev/null",*a],cwd=d,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    if ok and p.returncode:raise RuntimeError(str(a)+": "+p.stdout)
    return p.stdout.strip()
def require(b,s):
    if not b:raise RuntimeError(s)
def clone(name,branch,upstream):
    d=tmp/name
    git(tmp,"clone","--no-tags","--branch",branch,"https://github.com/mspeedo/"+name+".git",str(d))
    git(d,"remote","add","upstream","https://github.com/"+upstream+".git")
    git(d,"fetch","--no-tags","upstream","master")
    git(d,"config","user.name","Sunshine maintenance")
    git(d,"config","user.email","mspeedo@users.noreply.github.com")
    f=git(d,"rev-parse","HEAD");u=git(d,"rev-parse","upstream/master");b=git(d,"merge-base",f,u)
    log(name+" fork "+f+" upstream "+u+" base "+b)
    log(git(d,"log","--oneline",f+".."+u))
    return d,f,u,b
def merge(d,f,u):
    if git(d,"merge-base",f,u)==u:return False
    log(git(d,"merge","--no-ff","--no-commit",u,ok=False))
    require(git(d,"rev-parse","MERGE_HEAD")==u,"No merge head")
    log("Conflicts "+git(d,"diff","--name-only","--diff-filter=U"))
    log(git(d,"diff","--cc"))
    return True
def show(d,ref,path):return git(d,"show",ref+":"+path)
def tree(d):return git(d,"write-tree")
def commit(d,f,u,msg):
    git(d,"commit","-m",msg)
    s=git(d,"rev-parse","HEAD")
    require(git(d,"show","-s","--format=%P",s)==f+" "+u,"Parent mismatch")
    return s
try:
    c,cf,cu,cb=clone("moonlight-common-c","master","moonlight-stream/moonlight-common-c")
    s,sf,su,sb=clone("Sunshine","development","LizardByte/Sunshine")
    require([cf,cu,sf,su]==q["heads"],"Heads changed; review again")
    cm=merge(c,cf,cu)
    log("Common upstream diff:\n"+git(c,"diff",cb,cu))
    log("Common fork submodule:\n"+git(c,"ls-tree",cf,"nanors"))
    log("Common merged submodule:\n"+git(c,"ls-files","-s","nanors"))
    require(not git(c,"ls-files","-u"),"Common conflict requires manual review")
    log("Common candidate diff:\n"+git(c,"diff","--cached",cf))
    git(c,"submodule","update","--init","nanors")
    n=c/"nanors";old=git(c,"ls-tree",cf,"nanors").split()[2];new=git(n,"rev-parse","HEAD")
    log("nanors "+old+" -> "+new)
    log("nanors commits:\n"+git(n,"log","--oneline",old+".."+new))
    log("nanors full diff:\n"+git(n,"diff",old,new))
    log("nanors API:\n"+git(n,"grep","-n","-E","RS8_DATA_SHARDS_MAX|DATA_SHARDS_MAX|reed_solomon_(new|encode|decode|release)", "--","*.h"))
    ct=tree(c);log("COMMON_TREE "+ct)
    sm=merge(s,sf,su)
    log("Sunshine upstream source/build diff:\n"+git(s,"diff",sb,su,"--","src","cmake","package-lock.cmake",".github/workflows"))
    log("Sunshine fork source overlap:\n"+git(s,"diff",sb,sf,"--","src/video.cpp","src/stream.cpp","src/platform/common.h","src/nvhttp.cpp","src/audio.cpp","src/audio.h","src/thread_safe.h","package-lock.cmake"))
    log("Sunshine candidate diff from fork:\n"+git(s,"diff","--cached",sf,"--","src","cmake","package-lock.cmake",".github/workflows"))
    conflicts=git(s,"diff","--name-only","--diff-filter=U").splitlines()
    require(conflicts==[".github/workflows/ci-macos.yml"],"Unexpected conflicts "+str(conflicts))
    p=s/".github/workflows/ci-macos.yml";t=p.read_text()
    pattern=r'(?m)^<<<<<<< HEAD\n(.*?)^=======\n(.*?)^>>>>>>> [^\n]+\n'
    def resolve_macos(m):
        ours,theirs=m.group(1),m.group(2)
        require(ours.splitlines()[0].strip().startswith('-DICU_ROOT=') and len(ours.splitlines())==2 and 'openssl@3' in ours.splitlines()[1] and len(theirs.splitlines())==1 and 'openssl@4' in theirs,"Unexpected macOS hunk")
        return ours.splitlines(keepends=True)[1]
    t,num=re.subn(pattern,resolve_macos,t,flags=re.S)
    require(num==1 and 'icu4c_root' not in t and 'openssl@4' not in t and 'openssl@3' in t,"macOS dependency reconciliation failed")
    p.write_text(t);git(s,"add",".github/workflows/ci-macos.yml")
    log("RESOLUTION ci-macos.yml: remove upstream-obsolete ICU root, keep fork OpenSSL 3 install and CMake path")
    require(not git(s,"ls-files","-u"),"Unresolved conflicts")
    h=(n/"rs.h").read_text()
    require("#define RS8_USE_GAMESTREAM 1" in h and "#define RS8_DATA_SHARDS_MAX 255" in h,"GameStream parity default or shard limit changed")
    oldstream=show(s,sf,"src/stream.cpp")
    newstream=(s/"src/stream.cpp").read_text().strip()
    require(oldstream.replace("queue<audio::packet_t>(mail::audio_packets)","queue<audio::packet_t>(mail::audio_packets, audio::max_queued_packets)")==newstream,"Unexpected video transport change")
    def loop(v):return v.split("  void encode_run(",1)[1].split("  input::touch_port_t make_port(",1)[0].strip()
    require(loop(show(s,sf,"src/video.cpp"))==loop((s/"src/video.cpp").read_text()),"Custom encode_run changed")
    require('int_between_f(vars, "fec_percentage", stream.fec_percentage, {0, 100});' in (s/"src/config.cpp").read_text(),"FEC range changed")
    require("source_capture_rate_limiter_t" in (s/"src/video.h").read_text(),"Rate limiter missing")
    require(not git(s,"diff","--cached",sf,"--","src/platform/windows"),"Windows platform changed")
    git(s,"diff","--cached","--check")
    log("SOURCE CHECKS: encode_run identical; stream.cpp only two audio queue bounds changed; Windows capture unchanged; FEC range 0-100 and GameStream matrix default intact.")
    log("Resolved macOS diff:\n"+git(s,"diff","--cached",sf,"--",".github/workflows/ci-macos.yml"))
    st=tree(s);log("SUNSHINE_TREE "+st)
    log("Sunshine staged stat:\n"+git(s,"diff","--cached","--stat",sf))
    if q["mode"]=="inspect":log("INSPECT_ONLY");exit(0)
    require(q["mode"]=="apply","Invalid mode")
    require(ct==q["common_tree"] and st==q["sunshine_tree"],"Unreviewed candidate")
    require(cm and sm,"Expected both native merges")
    # Pin Common C merge deterministically so Sunshine lock and gitlink agree.
    for k in ("GIT_AUTHOR_DATE","GIT_COMMITTER_DATE"):os.environ[k]=q["date"]
    cs=commit(c,cf,cu,"Merge original moonlight-common-c master; update nanors")
    git(s,"update-index","--cacheinfo","160000",cs,"third-party/moonlight-common-c")
    p=s/"package-lock.cmake";t=p.read_text()
    require("depName=mspeedo/moonlight-common-c" in t and "https://github.com/mspeedo/moonlight-common-c.git" in t,"Wrong CPM fork")
    t,num=re.subn(r"set\(MOONLIGHT_COMMON_C_COMMIT "+cf+r"\)",f"set(MOONLIGHT_COMMON_C_COMMIT {cs})",t)
    require(num==1,"Unexpected Common lock");p.write_text(t)
    p=s/"packaging/linux/flatpak/modules/sunshine/moonlight-common-c.json";j=json.loads(p.read_text())
    require(j[0]["url"]=="https://github.com/mspeedo/moonlight-common-c.git" and j[0]["commit"]==cf,"Wrong Flatpak pin")
    j[0]["commit"]=cs;p.write_text(json.dumps(j,indent=2)+"\n")
    git(s,"add","package-lock.cmake",str(p.relative_to(s)))
    require("https://github.com/mspeedo/moonlight-common-c.git" in (s/".gitmodules").read_text(),"Wrong gitmodules")
    require(git(s,"ls-tree",sf,"third-party/moonlight-latency-helper").split()[2]==git(s,"ls-files","-s","third-party/moonlight-latency-helper").split()[1],"Helper changed")
    for p in (".github/workflows/manual-windows-build.yml","cmake/packaging/windows.cmake"):
        require(show(s,sf,p)==(s/p).read_text().strip(),"Unexpected change "+p)
    require("RS8_DATA_SHARDS_MAX" in (s/"src/stream.cpp").read_text(),"FEC API missing")
    require("source_capture_rate_limiter_t" in (s/"src/video.h").read_text(),"Rate limiter missing")
    git(s,"diff","--cached","--check")
    log("Final pin diff:\n"+git(s,"diff","--cached",st))
    ss=commit(s,sf,su,"Merge original Sunshine master; retain custom Common C and capture")
    (tmp/"approved.json").write_text(json.dumps({"common":cs,"sunshine":ss,"cf":cf,"sf":sf}))
    log("APPROVED "+cs+" "+ss)
except Exception as e:
    log("ERROR "+str(e));raise
