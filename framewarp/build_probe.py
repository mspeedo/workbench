# Embed both D3D12 bytecode families. Neither compiler is needed on the player's PC.
from pathlib import Path
import os, shutil, subprocess, tempfile

def compile_probe():
    roots = Path(os.environ.get("WindowsSdkDir",r"C:\Program Files (x86)\Windows Kits\10")) / "bin"
    out = ["#pragma once", "namespace r2w::probe_pso {"]
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp)/"mask.hlsl"
        obj = Path(tmp)/"mask.bin"
        for name,profile,family in [("fxc.exe","5_1","legacy"),("dxc.exe","6_0","modern")]:
            compiler = shutil.which(name) or next(iter(sorted(roots.glob("*/x64/"+name), reverse=True)),None)
            if not compiler:
                raise RuntimeError("Missing Windows SDK shader compiler "+name)
            for tag,stage,code in [
                ("gun","ps","float main():SV_Target0{return 1.0;}"),
                ("hand","ps","float main():SV_Target0{return 0.5;}"),
                ("test","vs","float4 main(uint id:SV_VertexID):SV_Position{return float4(float(id),0,0,1);}")]:
                src.write_text(code, encoding="ascii")
                subprocess.run([str(compiler),"/nologo","/T",stage+"_"+profile,"/E","main","/Fo",str(obj),str(src)],check=True)
                b = obj.read_bytes()
                out.append("inline constexpr unsigned char "+family+"_"+tag+"[]={")
                out.extend(",".join(map(str,b[i:i+32]))+"," for i in range(0,len(b),32))
                out.append("};")
    Path("src/probe_code.h").write_text("\n".join(out+["}",""]),encoding="ascii")

if os.name=="nt":
    compile_probe()
