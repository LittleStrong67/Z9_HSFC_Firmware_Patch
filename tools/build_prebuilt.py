"""No-compiler build path: apply shipped prebuilt patch resources to a stock BIN."""
from pathlib import Path
import binascii
import hashlib
import json

from prebuilt import apply_delta, load_meta
from package_support import Z9_K8, get_profile_name, read_material, recover_tables, stock_modules
from container import build as container_build, transform
from readback import verify as readback_verify

P = Path(__file__).resolve().parents[1]
STOCK_VERSIONS = {
    '9c36cd41e190175b6345b0d03501ede6cfeaa892b99b3536fbf24d383391e868': '5.31',
    '2f13e75d38cd5b65da5b1f21a7828bc8a65ab17dc4c1b435b040ee62d2ed1d81': '5.32',
}


def try_prebuilt(args, stock_bytes):
    if args.module is not None or args.from_source or args.stock is None:
        return False
    meta = load_meta(P)
    if not meta:
        return False
    entry = (meta.get('versions') or {}).get(args.version)
    if not entry:
        return False
    stock_version = STOCK_VERSIONS.get(hashlib.sha256(stock_bytes).hexdigest())
    if stock_version is None:
        raise SystemExit('unsupported stock BIN SHA-256')
    if stock_version != args.version:
        raise SystemExit('stock BIN is ' + stock_version + ', not selected --version ' + args.version)
    profile = json.loads((P / get_profile_name(args.version)).read_text())
    v = profile['versions'][args.version]
    prebuilt_dir = (P / 'tools' / 'prebuilt').resolve()
    patch_path = (P / 'tools' / entry['file']).resolve()
    if not patch_path.is_relative_to(prebuilt_dir):
        raise SystemExit('invalid prebuilt resource path')
    blob = patch_path.read_bytes()
    if hashlib.sha256(blob).hexdigest() != entry['patch_SHA256']:
        raise SystemExit('prebuilt patch resource SHA-256 mismatch: ' + str(patch_path))
    if (args.tables is None) != (args.integrity_material is None):
        raise SystemExit('provide both --tables and --integrity-material, or neither')
    if args.tables is not None:
        tables, key = read_material(args.tables, args.integrity_material)
    else:
        tables, key = recover_tables(stock_bytes), Z9_K8
    plain = transform(stock_bytes, tables)
    modules = stock_modules(plain, key)
    module_name = 'eg1990_053100.bi' if args.version == '5.31' else 'eg1990_053200.bi'
    raw = modules.get(module_name)
    if raw is None:
        raise SystemExit('module not found in stock BIN: ' + module_name)
    if hashlib.sha256(raw).hexdigest() != entry['original_module_SHA256']:
        raise SystemExit('original module SHA-256 mismatch')
    final = apply_delta(raw[:-2], blob)
    if len(final) != entry['prefix_bytes']:
        raise SystemExit('prebuilt payload length mismatch')
    if hashlib.sha256(final).hexdigest() != entry['MAIN_SHA256']:
        raise SystemExit('prebuilt payload SHA-256 mismatch')
    prefix = final[:-13]
    if hashlib.sha256(prefix).hexdigest() != entry['prefix_SHA256']:
        raise SystemExit('prebuilt prefix SHA-256 mismatch')
    expected_ver = ('Ver.0' + args.version + '.00\0').encode()
    if final[-13:] != expected_ver:
        raise SystemExit('prebuilt version suffix mismatch')

    B = args.output.resolve()
    assert not B.exists() and not B.is_relative_to(P), 'New private output outside repo required'
    B.mkdir(parents=True)

    report = dict(
        passed=True,
        version=args.version,
        prefix_SHA256=hashlib.sha256(prefix).hexdigest(),
        MAIN_SHA256=hashlib.sha256(final).hexdigest(),
        bytes=len(final),
        patches=[],
        prebuilt=True,
        device_qualified=False,
        C120_SIZE_UI=True,
        Z9_DCF_NEF_COUNT=1,
        WITH_SHOTINFO=0,
        FEATURE_BUILD=True,
        verification=dict(prefix_sha256_ok=True, payload_sha256_ok=True, package_sha256_ok=False),
    )

    if args.no_pack:
        (B / 'prefix.bin').write_bytes(prefix)
        (B / 'payload.bin').write_bytes(final)
        output_name = 'eg1990_053100.bi' if args.version == '5.31' else 'eg1990_053200.bi'
        (B / output_name).write_bytes(final + binascii.crc_hqx(final, 0).to_bytes(2, 'big'))
        assert hashlib.sha256((B / 'prefix.bin').read_bytes()).hexdigest() == entry['prefix_SHA256'], 'prefix file SHA-256 mismatch'
        assert hashlib.sha256((B / 'payload.bin').read_bytes()).hexdigest() == entry['MAIN_SHA256'], 'payload file SHA-256 mismatch'
        report['verification']['payload_file_sha256_ok'] = True
    else:
        default_pkg = {'5.31': 'Z_9_0531_patch.bin', '5.32': 'Z_9_0532_patch.bin'}[args.version]
        pkg_out = (args.package_output or (B / default_pkg)).resolve()
        assert not pkg_out.exists() and not pkg_out.is_relative_to(P), 'new package output outside repo required'
        encoded, _info = container_build(stock_bytes, final, tables, key, modules)
        expected_ver_bin = ('05.' + args.version.split('.')[1] + '.00').encode()
        preport, _ = readback_verify(encoded, tables, key, plain, modules, hashlib.sha256(final).hexdigest(), 0x5820000, expected_ver_bin)
        with pkg_out.open('xb') as f:
            f.write(encoded)
        expected_package = v['package_SHA256']
        assert preport['package_SHA256'] == expected_package, 'package SHA-256 mismatch'
        assert hashlib.sha256(encoded).hexdigest() == expected_package, 'encoded package SHA-256 mismatch'
        assert hashlib.sha256(pkg_out.read_bytes()).hexdigest() == expected_package, 'package file SHA-256 mismatch'
        report['package'] = dict(
            passed=preport['passed'],
            version=args.version,
            MAIN_SHA256=preport['payload_SHA256'],
            package_SHA256=preport['package_SHA256'],
            package_sha256_verified=True,
            package_bytes=preport['package_bytes'],
            package_output=str(pkg_out),
            other_five_modules_unchanged=True,
            physical_acceptance=False,
        )
        report['verification']['package_sha256_ok'] = True

    (B / 'build-report.json').write_text(json.dumps(report, indent=2))
    if not args.no_pack and args.package_output is None:
        assert {p.name for p in B.iterdir()} == {default_pkg, 'build-report.json'}, 'unexpected output files'
    print(json.dumps({k: v for k, v in report.items() if k != 'patches'}))
    return True
