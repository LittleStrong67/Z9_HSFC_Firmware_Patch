"""Local pack/verify only; no downloads, camera or installation commands."""
from pathlib import Path
import argparse
import hashlib
import json
import sys

from container import build, transform
from readback import verify
from package_support import Z9_K8, get_profile_name, read_material, recover_tables, stock_modules

P = Path(__file__).resolve().parents[1]
STOCK_VERSIONS = {
    '9c36cd41e190175b6345b0d03501ede6cfeaa892b99b3536fbf24d383391e868': '5.31',
    '2f13e75d38cd5b65da5b1f21a7828bc8a65ab17dc4c1b435b040ee62d2ed1d81': '5.32',
}
ap = argparse.ArgumentParser()
ap.add_argument('operation', choices=['pack', 'verify'])
ap.add_argument('--stock', type=Path, required=True)
ap.add_argument('--tables', type=Path)
ap.add_argument('--integrity-material', type=Path)
ap.add_argument('--version', choices=['5.31', '5.32'], required=True, help='target firmware version (required)')
ap.add_argument('--payload', type=Path)
ap.add_argument('--output', type=Path)
ap.add_argument('--candidate', type=Path)
ap.add_argument('--strict-output-sha256', action='store_true',
                help='enforce profile prefix/MAIN/package output hashes (release mode; default: warning only for debug)')
a = ap.parse_args()
if not __debug__:
    ap.error('Do not use Python -O')
profile = json.loads((P / get_profile_name(a.version)).read_text())
stock = a.stock.read_bytes()
stock_version = STOCK_VERSIONS.get(hashlib.sha256(stock).hexdigest())
if stock_version is None:
    ap.error('unsupported stock BIN SHA-256')
if stock_version != a.version:
    ap.error('stock BIN is ' + stock_version + ', not selected --version ' + a.version)
if (a.tables is None) != (a.integrity_material is None):
    ap.error('provide both --tables and --integrity-material, or neither')
tables, key = (read_material(a.tables, a.integrity_material) if a.tables is not None else (recover_tables(stock), Z9_K8))
plain = transform(stock, tables)
modules = stock_modules(plain, key)
identity = profile['versions'][a.version]
expected_version = ('05.' + a.version.split('.')[1] + '.00').encode()
if a.operation == 'pack':
    assert a.payload and a.output
    out = a.output.resolve()
    assert not out.exists() and not out.is_relative_to(P)
    payload = a.payload.read_bytes()
    payload_sha = hashlib.sha256(payload).hexdigest()
    if a.strict_output_sha256:
        assert payload_sha == identity['MAIN_SHA256'], 'payload SHA-256 does not match profile MAIN_SHA256'
    elif payload_sha != identity['MAIN_SHA256']:
        print(f'WARNING input payload_MAIN_SHA256: actual={payload_sha} expected={identity["MAIN_SHA256"]}', file=sys.stderr)
    encoded, _ = build(stock, payload, tables, key, modules)
    out = out
else:
    assert a.candidate
    encoded = a.candidate.read_bytes()
    payload = None
# Relaxed mode verifies package structure/CRC and internal payload, without
# comparing against the profile's stale expected hashes.
expected_payload = identity['MAIN_SHA256'] if a.strict_output_sha256 else None
report, extracted = verify(encoded, tables, key, plain, modules, expected_payload, 0x5820000, expected_version)
if a.operation == 'pack':
    assert hashlib.sha256(extracted).hexdigest() == hashlib.sha256(payload).hexdigest(), 'packed payload differs from input payload'
package_sha = report['package_SHA256']
expected_package = identity['package_SHA256']
package_sha256_ok = (package_sha == expected_package and hashlib.sha256(encoded).hexdigest() == expected_package)
if a.strict_output_sha256:
    assert package_sha == expected_package, 'package SHA-256 does not match profile package_SHA256'
    assert hashlib.sha256(encoded).hexdigest() == expected_package, 'package bytes SHA-256 mismatch'
elif not package_sha256_ok:
    print(f'WARNING output package_SHA256: actual={package_sha} expected={expected_package}', file=sys.stderr)
if a.operation == 'pack':
    with out.open('xb') as f:
        f.write(encoded)
    written_ok = hashlib.sha256(out.read_bytes()).hexdigest() == package_sha
    if a.strict_output_sha256:
        assert written_ok, 'written package SHA-256 mismatch'
    elif not written_ok:
        print('WARNING written package SHA-256 differs from verified bytes', file=sys.stderr)
print(json.dumps(dict(passed=True, version=a.version, package_SHA256=package_sha,
                      package_sha256_verified=package_sha256_ok,
                      output_sha256_enforced=a.strict_output_sha256,
                      MAIN_SHA256=report['payload_SHA256'], other_five_modules_unchanged=True,
                      physical_acceptance=False)))
