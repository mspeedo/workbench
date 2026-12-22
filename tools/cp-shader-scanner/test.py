"""End-to-end fixture. Runs entirely outside the game installation."""
from pathlib import Path
from struct import pack
import subprocess
import sys
import tempfile
import shutil

def fnv(blob, seed):
    for byte in blob:
        seed = (seed ^ byte) * 1099511628211 & ((1 << 64) - 1)
    return f'{seed:016x}'

def entry(key):
    blob = b'DXBC' + bytes(range(16)) + pack('<III', 1, 48, 0) + bytes([key]) * 16
    return pack('<QQI', key, 0, len(blob)) + blob

def record(name, vs, ps):
    n = len(name)
    length = bytes([n]) if n < 64 else bytes([64 | n & 63, n >> 6])
    return (b'abcdefgh' + length + name + b'abcd' + pack('<5Q',vs,ps,0,0,0) +
            b'efgh' + pack('<IQI',1,456,0))

def fixture(table):
    blobs = entry(1) + entry(2) + entry(3)
    return blobs + table + pack('<10Q',len(blobs),0,0,0,0,0,len(blobs)+len(table),0,0,0xa53484452)

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    exe = root / Path(sys.argv[1]).name
    shutil.copy(sys.argv[1], exe)
    cache = root/'Cyberpunk 2077'/'engine'/'shader_final.cache'
    cache.parent.mkdir(parents=True)
    name = b'glass_scope CompiledTechnique ' + b'x'*60
    table = record(name,1,2) + record(b'unrelated CompiledTechnique',1,3)
    for payload, code in [(fixture(table),0),(fixture(table[:-3]),2),(fixture(table)[:-1],2),(b'bad',1)]:
        cache.write_bytes(payload)
        r = subprocess.run([exe,cache.parents[1],'--no-pause'],capture_output=True,timeout=10)
        assert r.returncode==code, (r.returncode,r.stdout,r.stderr)
        assert cache.read_bytes()==payload
        if code==1:
            continue
        report = (root/'Cyberpunk-Shader-Report.txt').read_text()
        if code==2:
            assert 'WARNING' in report
            continue
        assert 'technique records 2' in report and name.decode() in report
        assert 'unrelated' not in report and '000102030405060708090a0b0c0d0e0f' in report
        for seed in (14695981039346656037,1469598103934665603):
            assert fnv(entry(2)[20:],seed) in report
            assert fnv(entry(1)[20:],seed) in report
print('Cache discovery, both hashes, record filtering, malformed input and read-only checks passed')
