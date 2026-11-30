#!/usr/bin/env python3
"""Fixed-purpose Sunshine maintenance. Never executes source from the target."""
import os, re, json, subprocess, pathlib, sys
P=pathlib.Path
workspace=P(os.environ["GITHUB_WORKSPACE"])
request=json.loads((workspace/"maintenance/sunshine-merge-request.json").read_text())
report=workspace/"maintenance/results/sunshine-merge-report.txt"
report.parent.mkdir(parents=True,exist_ok=True)
root=P(os.environ["RUNNER_TEMP"])/"sunshine-merge"
def log(s):
    with report.open("a") as f: f.write(str(s)+"\n")
    print(str(s),flush=True)
def git(*args,check=True, cwd=root):
    p=subprocess.run(["git","-c","core.hooksPath=/dev/null",*args],cwd=cwd,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    if check and p.returncode: raise RuntimeError(f"git {args}: {p.stdout}")
    return p
def out(*args,**kw): return git(*args,**kw).stdout.strip()
def require(ok,msg):
    if not ok: raise RuntimeError(msg)
def show(ref,path): return git("show",f"{ref}:{path}").stdout
def read(path): return (root/path).read_text()
def write(path,s): (root/path).write_text(s)
def replace_once(s,a,b):
    require(s.count(a)==1,"Expected exactly one occurrence of "+a)
    return s.replace(a,b,1)
def section(s,name):
    m=re.search(r'(?m)^\[submodule "'+re.escape(name)+r'"\]\n(?:[^\[\n].*\n)*',s)
    require(m is not None,"Missing submodule "+name)
    return m.group(0)
report.write_text("Request: "+request["request_id"]+"\nRun: "+os.environ["GITHUB_SERVER_URL"]+"/"+os.environ["GITHUB_REPOSITORY"]+"/actions/runs/"+os.environ["GITHUB_RUN_ID"]+"\n")
try:
    require(request["mode"] in ("prepare","apply"),"Invalid mode")
    for k in ("fork","upstream","common"):
        require(re.fullmatch("[0-9a-f]{40}",request[k]) is not None,"Invalid SHA "+k)
    git("clone","--no-tags","--branch","development","https://github.com/mspeedo/Sunshine.git",str(root),cwd=root.parent)
    fork=out("rev-parse","HEAD")
    require(fork==request["fork"],"Development changed; fresh review required")
    git("remote","add","upstream","https://github.com/LizardByte/Sunshine.git")
    git("fetch","--no-tags","upstream","master")
    upstream=out("rev-parse","upstream/master")
    require(upstream==request["upstream"],"Upstream changed; fresh review required")
    base=out("merge-base",fork,upstream)
    log(f"Fork {fork}\nUpstream {upstream}\nBase {base}")
    log(out("log","--oneline",fork+".."+upstream))
    croot=root.parent/"common-c-check"
    git("clone","--no-tags","--branch","master","https://github.com/mspeedo/moonlight-common-c.git",str(croot),cwd=root.parent)
    common=out("rev-parse","HEAD",cwd=croot)
    require(common==request["common"],"Common C changed; fresh review required")
    git("fetch","--no-tags","https://github.com/moonlight-stream/moonlight-common-c.git","master",cwd=croot)
    require(git("merge-base","--is-ancestor","FETCH_HEAD",common,cwd=croot,check=False).returncode==0,"Common C needs upstream merge")
    log("Common C verified upstream ancestor: "+out("rev-parse","FETCH_HEAD",cwd=croot)+"; fork "+common)
    git("config","user.name","Sunshine maintenance")
    git("config","user.email","mspeedo@users.noreply.github.com")
    m=git("merge","--no-ff","--no-commit",upstream,check=False)
    log(m.stdout)
    require(out("rev-parse","MERGE_HEAD")==upstream,"No valid pending merge")
    conflicts=out("diff","--name-only","--diff-filter=U").splitlines()
    log("Actual conflicts: "+json.dumps(conflicts))
    allowed={".github/workflows/"+f for f in ["ci-cloudsmith.yml","ci-copr.yml","ci-flatpak.yml","ci-homebrew.yml","ci-linux.yml","ci-macos.yml","ci-windows.yml","ci-freebsd.yml","ci.yml","publish-artifacts.yml"]}|{".gitmodules","third-party/moonlight-common-c"}
    require(set(conflicts)<=allowed,"Unexpected conflicts: "+str(set(conflicts)-allowed))
    log(out("diff","--cc"))
    # Resolve each conflicting action-pin hunk only, retaining the rest of the auto-merged file.
    for path in conflicts:
        if not path.startswith(".github/workflows/"): continue
        def pin(m):
            ours,theirs=m.group(1),m.group(2)
            pattern=r"(\s*uses:\s+LizardByte/actions/actions/[^@\n]+)@[0-9a-f]{40}\s+# v[0-9.]+\s*\n"
            a,b=re.fullmatch(pattern,ours),re.fullmatch(pattern,theirs)
            require(a and b and a.group(1)==b.group(1),"Unexpected non-pin conflict in "+path)
            log(path+": "+ours.strip()+" -> "+theirs.strip())
            return theirs
        s=re.sub(r"(?ms)^<<<<<<< HEAD\n(.*?)^=======\n(.*?)^>>>>>>> [^\n]+\n",pin,read(path))
        require("<<<<<<<" not in s,"Unresolved conflict marker "+path)
        write(path,s)
        git("add",path)
    # Upstream migrated the old dependency submodules. Retain only the two custom entries
    # in addition to the upstream manifest, and do not resurrect deleted dependency gitlinks.
    old=show(fork,".gitmodules")
    new=show(upstream,".gitmodules")
    for name in ("third-party/moonlight-common-c","third-party/moonlight-latency-helper"):
        require(name not in new,"Upstream now defines "+name+"; manual review required")
        new=new.rstrip()+"\n"+section(old,name)
    require("https://github.com/mspeedo/moonlight-common-c.git" in new,"Wrong Common C URL")
    require("https://github.com/mspeedo/moonlight-latency-helper.git" in new,"Wrong helper URL")
    write(".gitmodules",new)
    git("add",".gitmodules")
    git("update-index","--add","--cacheinfo","160000",common,"third-party/moonlight-common-c")
    require(out("ls-files","-u")=="","Unresolved conflicts remain")
    helper="third-party/moonlight-latency-helper"
    require(out("ls-files","-s",helper).split()[1]==out("ls-tree",fork,helper).split()[2],"Helper gitlink changed")
    # Keep CPM's new include/compile plumbing but point its source variables at the
    # checked-out gitlink. For exported/Flatpak sources, retain pinned fork CPM fallback.
    path="cmake/dependencies/common.cmake"
    s=read(path)
    s=replace_once(s,"CPMAddPackage(NAME moonlight-common-c DOWNLOAD_ONLY YES)",'''# The fork's pinned submodule supplies the custom transport and telemetry APIs.
if(EXISTS "\${CMAKE_SOURCE_DIR}/third-party/moonlight-common-c/src/Limelight.h")
    set(moonlight-common-c_SOURCE_DIR "\${CMAKE_SOURCE_DIR}/third-party/moonlight-common-c")
    set(moonlight-common-c_BINARY_DIR "\${CMAKE_CURRENT_BINARY_DIR}/moonlight-common-c")
else()
    # Exported source/Flatpak builds use the identical fork revision in the CPM lock.
    CPMAddPackage(NAME moonlight-common-c DOWNLOAD_ONLY YES)
endif()'''.replace("\\$","$"))
    write(path,s)
    path="package-lock.cmake"
    s=read(path)
    s=replace_once(s,"depName=moonlight-stream/moonlight-common-c","depName=mspeedo/moonlight-common-c")
    s=replace_once(s,"https://github.com/moonlight-stream/moonlight-common-c.git","https://github.com/mspeedo/moonlight-common-c.git")
    s,n=re.subn(r"set\(MOONLIGHT_COMMON_C_COMMIT [0-9a-f]{40}\)",f"set(MOONLIGHT_COMMON_C_COMMIT {common})",s)
    require(n==1,"Unexpected Common C lock")
    write(path,s)
    path="packaging/linux/flatpak/modules/sunshine/moonlight-common-c.json"
    s=read(path)
    j=json.loads(s)
    require(len(j)==1 and j[0]["url"]=="https://github.com/moonlight-stream/moonlight-common-c.git","Unexpected Flatpak Common C manifest")
    j[0]["url"]="https://github.com/mspeedo/moonlight-common-c.git"
    j[0]["commit"]=common
    j[0]["x-renovate"]["depName"]="mspeedo/moonlight-common-c"
    write(path,json.dumps(j,indent=2)+"\n")
    git("add","cmake/dependencies/common.cmake","package-lock.cmake",path)
    # Check that unchanged upstream encode-loop behavior has not displaced the fork.
    # This compares the entire function against the fork, not just marker presence.
    def encode_loop(s): return s.split("  void encode_run(",1)[1].split("  input::touch_port_t make_port(",1)[0].strip()
    require(encode_loop(read("src/video.cpp"))==encode_loop(show(fork,"src/video.cpp")),"Source-driven encode loop changed; manual review needed")
    for p in ("src/stream.cpp","cmake/packaging/windows.cmake",".github/workflows/manual-windows-build.yml"):
        require(read(p)==show(fork,p),"Unexpected change to "+p)
    require("RS8_DATA_SHARDS_MAX" in read("src/stream.cpp"),"FEC nanors API missing")
    require("source_capture_rate_limiter_t" in read("src/video.h"),"Rate limiter missing")
    require("capture_groups<" in read("src/video.cpp"),"Upstream capture grouping missing")
    require("processing_timestamp" in read("src/video.cpp"),"Processing timestamp missing")
    git("diff","--cached","--check")
    log("Verified entire encode_run identical to fork; stream.cpp, Windows packaging, installer workflow unchanged; capture groups present.")
    log("Resolved changes against upstream:\n"+out("diff","--cached",upstream,"--",".gitmodules","package-lock.cmake","cmake/dependencies/common.cmake","packaging/linux/flatpak/modules/sunshine/moonlight-common-c.json"))
    log("Merge diff from fork for critical source files:\n"+out("diff","--cached",fork,"--","src/video.cpp","src/video.h","src/rtsp.cpp","src/rtsp.h","src/nvhttp.cpp","src/platform/common.h","src/config.cpp","src/config.h","src/thread_safe.h","src/network.cpp","src/network.h"))
    log("Fork custom files preserved/changed vs fork:\n"+out("diff","--cached","--stat",fork))
    tree=out("write-tree")
    log("PREPARED_TREE "+tree)
    if request["mode"]=="apply":
        require(tree==request["approved_tree"],"Prepared tree differs from reviewed tree")
        git("commit","-m","Merge original Sunshine master into development; retain fork capture and Common C")
        sha=out("rev-parse","HEAD")
        require(out("show","-s","--format=%P",sha)==fork+" "+upstream,"Incorrect merge parents")
        log("MERGE_SHA "+sha)
        (workspace/"maintenance/results/sunshine-approved-sha.txt").write_text(sha+"\n")
    else:
        log("PREPARE_ONLY: no commit or target push")
except Exception as e:
    log("ERROR: "+str(e))
    raise
