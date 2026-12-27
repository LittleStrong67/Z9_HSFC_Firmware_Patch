"""Maintainer tool: build from source and emit compact prebuilt resources.

Usage:
  python3 -B tools/make_prebuilt.py \
    --module-531 /path/eg1990_053100.bi \
    --module-532 /path/eg1990_053200.bi
"""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import sys
import tempfile

from prebuilt import apply_delta, encode_delta

P = Path(__file__).resolve().parents[1]
if not __debug__:
    raise SystemExit('Do not use Python -O')
ap = argparse.ArgumentParser()
ap.add_argument('--module-531', type=Path, required=True)
ap.add_argument('--module-532', type=Path, required=True)
ap.add_argument('--output-dir', type=Path, default=P / 'tools' / 'prebuilt')
args = ap.parse_args()
outdir = args.output_dir.resolve()
outdir.mkdir(parents=True, exist_ok=True)
meta = {'schema': 'z9-prebuilt-v1', 'versions': {}}

for ver, module, fname, prof_name in [
    ('5.31', args.module_531, 'z9-531.prebuilt-delta', 'profile-531.json'),
    ('5.32', args.module_532, 'z9-532.prebuilt-delta', 'profile-532.json'),
]:
    with tempfile.TemporaryDirectory(prefix='z9-make-prebuilt-') as tmp:
        out = Path(tmp) / 'out'
        cmd = [sys.executable, '-B', str(P / 'tools' / 'build.py'), '--from-source',
               '--module', str(module), '--output', str(out), '--version', ver]
        q = subprocess.run(cmd, cwd=P, capture_output=True, text=True)
        if q.returncode != 0:
            print(q.stdout)
            print(q.stderr)
            raise SystemExit('source build failed for ' + ver)
        payload = (out / 'payload.bin').read_bytes()
    raw = module.read_bytes()
    prefix = raw[:-2]
    delta = encode_delta(prefix, payload)
    if apply_delta(prefix, delta) != payload:
        raise SystemExit('delta round-trip failed for ' + ver)
    (outdir / fname).write_bytes(delta)
    profile = json.loads((P / 'tools' / prof_name).read_text())
    v = profile['versions'][ver]
    meta['versions'][ver] = {
        'file': 'prebuilt/' + fname,
        'patch_SHA256': hashlib.sha256(delta).hexdigest(),
        'original_module_SHA256': profile['original_module_SHA256'],
        'MAIN_SHA256': v['MAIN_SHA256'],
        'package_SHA256': v['package_SHA256'],
        'prefix_SHA256': v['prefix_SHA256'],
        'prefix_bytes': v['prefix_bytes'],
    }
    print(ver, fname, 'delta', len(delta), 'bytes', 'patch_SHA256', meta['versions'][ver]['patch_SHA256'])

(P / 'tools' / 'prebuilt.json').write_text(json.dumps(meta, indent=2) + '\n')
print('wrote', P / 'tools' / 'prebuilt.json')
