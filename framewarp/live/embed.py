"""Embed the same reticle shader bodies in the engine and host fallback."""
from pathlib import Path
here = Path(__file__).resolve().parent
def embed():
    parts = ['#pragma once','namespace fw_engine {']
    for name,file in [('sight','cp_holo.hlsl'),('pack','cp_pack.hlsl')]:
        code=(here.parent/file).read_text(encoding="utf-8")
        assert ')fw"' not in code and len(code.encode())<15000
        parts.append(f'inline constexpr char {name}_body[]=R"fw({code})fw";')
    (here/'embedded.h').write_text('\n'.join(parts+['}'])+'\n',encoding='utf-8')
if __name__=='__main__': embed()
