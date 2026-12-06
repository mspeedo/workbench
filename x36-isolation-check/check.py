from pathlib import Path
import re, subprocess
from x36_bridge import candidate_source
raw = Path("original.fx").read_bytes()
new = Path("Copy A.fx").read_bytes()
assert new == Path("Copy B.fx").read_bytes()
names = set(re.findall(rb"(?m)^\s*texture(?:[123][Dd])?\s+([A-Za-z_]\w*)\s*(?=[<:{;])",new))
assert len(names) == 23
isolated, bridge_names = candidate_source(new)
assert set(bridge_names) == {x.decode() for x in names}
Path("bridge_candidate.fx").write_bytes(isolated)
legacy, legacy_names = candidate_source(raw)
assert legacy_names == bridge_names
Path("legacy_candidate.fx").write_bytes(legacy)
def pre(file,mode):
    return subprocess.check_output(["./pp",file,mode]).decode()
def normalized(s):
    return re.sub(r"\s+", "", re.sub(r"(?m)^\s*#line[^\n]*","",s))
def check(mode):
    old,a,b,bridge,legacy = [pre(p,mode) for p in ["original.fx","Copy A.fx","Copy B.fx","bridge_candidate.fx","legacy_candidate.fx"]]
    all_owned = {x.decode() for x in names}
    actual_a = set(re.findall(r"\bX36_([A-Za-z_]\w*?)_(\d+)\b",a))
    actual_b = set(re.findall(r"\bX36_([A-Za-z_]\w*?)_(\d+)\b",b))
    assert {n for n,_ in actual_a} == {n for n,_ in actual_b}
    assert {n for n,_ in actual_a} <= all_owned
    assert actual_a.isdisjoint(actual_b)
    if mode=="all":
        assert {n for n,_ in actual_a} == all_owned
    if mode!="sdr":
        assert len({h for _,h in actual_a}) == len({h for _,h in actual_b}) == 1
        assert actual_a and actual_b
    for x in [a,b]:
        restored = re.sub(r"\bX36_([A-Za-z_]\w*?)_(\d+)\b",lambda m:m.group(1),x)
        assert normalized(restored)==normalized(old), f"{mode}: preprocessed shader changed beyond resource names"
    assert normalized(bridge)==normalized(legacy),f"{mode}: bridge candidate changed beyond isolation"
    print(f"{mode}: {len(actual_a)} independent resources, rendering tokens identical")
for mode in ["default","all","sdr"]:check(mode)
print("All official preprocessor and bridge isolation checks passed.")
