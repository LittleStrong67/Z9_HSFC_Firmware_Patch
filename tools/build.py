"""Z9 5.31 / 5.32 build script.

5.31 uses tools/profile-531.json and -DZ9_FW_531 (see firmware/sys/z9_target_vas.h).
5.32 uses tools/profile-532.json. Outputs are private and outside this repo.
"""
from pathlib import Path
import argparse, hashlib, json, struct, subprocess, sys, os
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from package_support import get_profile_name
from features import BuildContext, apply_features
from features import debug_menu as debug_menu_feature

P = Path(__file__).resolve().parents[1]
ap = argparse.ArgumentParser()
ap.add_argument('--module', type=Path, help='extracted eg1990_0531/0532 module')
ap.add_argument('--from-source', action='store_true', help='compile from source; requires aarch64 GCC toolchain')
ap.add_argument('--prebuilt', action='store_true', help='use shipped prebuilt resources (default when available)')
ap.add_argument('--stock', type=Path, help='full original Z9 5.31/5.32 stock BIN; extracts the module and builds the complete patched BIN')
ap.add_argument('--tables', type=Path, help='optional local key.json override; default: recover XOR tables from the stock BIN')
ap.add_argument('--integrity-material', type=Path, help='optional local sig.json override; default: built-in Z9 digest suffix')
ap.add_argument('--pack', action='store_true', help='build complete patched container (default when --stock is used)')
ap.add_argument('--no-pack', action='store_true', help='with --stock, build payload only')
ap.add_argument('--package-output', type=Path, help='complete patched BIN output path')
ap.add_argument('--check', action='store_true', help='check the stock BIN identity and exit without building')
ap.add_argument('--strict-output-sha256', action='store_true',
                help='enforce profile prefix/MAIN/length/package output hashes (release mode; default: warning only for debug)')
ap.add_argument('--debug-menu', action='store_true',
                help='build the Debug page and z9_debug ring (default off; debug source remains in tree)')
ap.add_argument('--c120-nef-shift', action='store_true',
                help='0.7.1 experiment: compute C120 NEF shift (MakerNote 0x0054 + NEFInfo block 8) via leaf 0x406e7114')
ap.add_argument('--hsfc-sound-test', action='store_true',
                help='QEMU validation build: mount the HSFC submenu in the shutter-sound menu')
ap.add_argument('--f2call-flat', action='store_true',
                help='QEMU test build: flat release page CH/CL/S/C15/C30/C60/C120')
ap.add_argument('--f2call-no-refresh', action='store_true',
                help='diagnostic: leave stock release page refresh callback')
ap.add_argument('--f2call-no-lookup', action='store_true',
                help='diagnostic: do not install the HSFC leaf lookup hook')
ap.add_argument('--f2call-hsfc-stock-label', action='store_true',
                help='diagnostic: HSFC row uses stock CH label instead of 0x7EA7')
ap.add_argument('--f2call-hsfc-label-7eaa', action='store_true',
                help='diagnostic: HSFC row label uses authored ID 0x7EAA (HSFC text)')
ap.add_argument('--output', type=Path)
ap.add_argument('--version', choices=['5.31', '5.32'], required=True, help='target firmware version (5.31 or 5.32); required, not auto-detected')
args = ap.parse_args()

if not __debug__:
    ap.error('Do not use Python -O')
if not args.module and not args.stock:
    ap.error('provide --module <module> or --stock <stock BIN>')
if args.module and args.stock:
    ap.error('provide only one of --module and --stock')
if args.pack and args.module:
    ap.error('--pack requires --stock')
if args.no_pack and args.module:
    ap.error('--no-pack requires --stock')
if args.from_source and args.prebuilt:
    ap.error('use only one of --from-source and --prebuilt')
if args.prebuilt and (args.module or not args.stock):
    ap.error('--prebuilt requires --stock')
if args.check and (not args.stock or args.module):
    ap.error('--check requires --stock only')
if args.debug_menu and args.hsfc_sound_test:
    ap.error('use only one of --debug-menu and --hsfc-sound-test')

STOCK_VERSIONS = {
    '9c36cd41e190175b6345b0d03501ede6cfeaa892b99b3536fbf24d383391e868': '5.31',
    '2f13e75d38cd5b65da5b1f21a7828bc8a65ab17dc4c1b435b040ee62d2ed1d81': '5.32',
}
stock_bytes = None
if args.stock is not None:
    stock_bytes = args.stock.read_bytes()
    detected = STOCK_VERSIONS.get(hashlib.sha256(stock_bytes).hexdigest())
    if detected is None:
        ap.error('unsupported stock BIN SHA-256; expected a stock Z9 5.31/5.32 container')
    if args.version != detected:
        ap.error('stock BIN does not match selected --version (BIN is ' + detected + ')')
if args.check:
    print(json.dumps({'checked': True, 'stock': str(args.stock), 'version': args.version, 'sha256': hashlib.sha256(stock_bytes).hexdigest()}))
    raise SystemExit(0)
if args.output is None:
    ap.error('--output is required for build')

if args.stock is not None and not args.from_source:
    from build_prebuilt import try_prebuilt
    if try_prebuilt(args, stock_bytes):
        raise SystemExit(0)
    if args.prebuilt:
        ap.error('prebuilt resources are not available for this version')

# Fixed build configuration: stock HSFC menu, C60/C120 and RAW+RAW dual-card,
# NEF-aware DCF; READY_MARGIN recalibration enabled.
FEATURE_BUILD = True


profile = json.loads((P / get_profile_name(args.version)).read_text())
stock_tables = stock_key = stock_plain = stock_modules_map = None
if args.stock is not None:
    from package_support import read_material, stock_modules, recover_tables, Z9_K8
    from container import transform
    if (args.tables is None) != (args.integrity_material is None):
        ap.error('provide both --tables and --integrity-material, or neither')
    if args.tables is not None:
        stock_tables, stock_key = read_material(args.tables, args.integrity_material)
    else:
        stock_tables = recover_tables(stock_bytes)
        stock_key = Z9_K8
    stock_plain = transform(stock_bytes, stock_tables)
    stock_modules_map = stock_modules(stock_plain, stock_key)
    module_name = 'eg1990_053100.bi' if args.version == '5.31' else 'eg1990_053200.bi'
    raw = stock_modules_map.get(module_name)
    if raw is None:
        raise SystemExit('module not found in stock BIN: ' + module_name)
    print('input source: stock BIN', args.stock, '-> extracted', module_name, len(raw), 'bytes')
else:
    raw = args.module.read_bytes()
print("the input bin hexdigest ", hashlib.sha256(raw).hexdigest())
print("original_module_SHA256", profile['original_module_SHA256'])
assert hashlib.sha256(raw).hexdigest() == profile['original_module_SHA256'], 'Exact original module required'
for name, h in profile['sources'].items():
    assert hashlib.sha256((P / name).read_bytes()).hexdigest() == h, name

B = args.output.resolve()
assert not B.exists() and not B.is_relative_to(P), 'New private output outside repo required'
B.mkdir(parents=True)

F = P / 'firmware'
BASE = 0x40160000
ENTRY = 0x44f6c000
orig = raw[:-2]
commands = []


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


recipe = json.loads((P / 'tools/template-recipe.json').read_text())
chunks = [orig[c['offset']:c['offset'] + c['bytes']] if 'offset' in c else bytes(c['zero_bytes']) for c in recipe['menu_chunks']]
blob = b''.join(chunks) + struct.pack('<3I', *recipe['event_counts'])
assert hashlib.sha256(blob).hexdigest() == recipe['template_SHA256']
(B / 'original532-menu-templates.bin').write_bytes(blob)

h = orig[recipe['header_offset']:recipe['header_offset'] + recipe['header_bytes']]
headers = []
for edit in recipe['header_edits']:
    b = bytearray(h)
    struct.pack_into('<I', b, edit['offset'], edit['value'])
    headers.append(b)
assert hashlib.sha256(b''.join(headers)).hexdigest() == recipe['headers_binary_SHA256']
(B / 'native_menu_headers.inc').write_text(
    'static const uint8_t m3_native_page_headers[3][340] = {\n'
    + ',\n'.join('{' + ','.join(hex(x) for x in b) + '}' for b in headers)
    + '\n};\n'
)
(B / 'original-getter.bin').write_bytes(orig[0x403d6618 - BASE:0x403d664c - BASE])
(B / 'original-submenu-link-row.bin').write_bytes(orig[0x431f30b4 - BASE:0x431f30e0 - BASE])

# Fn2 recall getter trampoline prefix (stock getter entry, 5.32 first).
(B / 'fn2r-original-get-prefix.bin').write_bytes(orig[0x41019238 - BASE:0x41019248 - BASE])

# ---- standalone debug page generation (only with --debug-menu) ----
if args.debug_menu:
    debug_menu_feature.prepare(orig, B, P)



def run(argv):
    q = subprocess.run(argv, cwd=B, capture_output=True, text=True)
    commands.append(dict(argv=argv, exit=q.returncode, stdout=q.stdout, stderr=q.stderr))
    (B / 'commands.json').write_text(json.dumps(commands, indent=2))
    assert q.returncode == 0, q.stderr
    return q.stdout


# ---- C compilation units ----
names = [
    'native_he_backend',
    'native_he_backend_resource',
    'native_he_backend_write',
    'stock_nef_job',
    'hsfc_geometry_mode',
    'native_codec_live',
    'native_preview_policy',
    'native_hud_quality',
    'native_hud_publish',
    'native_hud_remaining',
    'native_buffer_publish',
    'native_auxiliary_gate',
    'native_precapture_limit',
    'native_virtual_nrmap',
    'native_live_settings_stock',
    'native_frame_grade',
    'native_hsfc_policy',
    'native_dcf_plan',
    'native_c120_nef',
    'native_c120_live_view',
    'fn2r_recall',
].copy()
if args.debug_menu:
    debug_menu_feature.add_names(names)
if args.hsfc_sound_test:
    names.append('hsfc_sound_test')

# ---- compiler flags ----
flags = [
    '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
    '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
    '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
    '-mgeneral-regs-only', '-mstrict-align', '-fno-pic',
    '-march=armv8-a', '-mno-outline-atomics', '-ffixed-x18',
    '-fstack-usage',
    '-DM3_VIRTUAL_NRMAP=1', '-DM3_VIRTUAL_NRMAP_VALUE=0',
    '-DM3_NEF_S_KIND=1',
    '-DM3_PROBE_ALLOW_FULL_HE_DX=0',
    # C60/C120 are unconditional; removed flag: '-DZ9_SUPPORT_C60120=1'
    '-DZ9_DCF_NEF_COUNT=1',
    '-DZ9_PRECAPTURE_LIMIT_RECAL=1',
    '-I' + str(F), '-I' + str(B),
    '-I' + str(F / 'core'), '-I' + str(F / 'hsfc'),
    '-I' + str(F / 'live_setting'), '-I' + str(F / 'gui'),
    '-I' + str(F / 'fn2call'), '-I' + str(F / 'debug_menu'),
    '-I' + str(F / 'sys'),
    '-DWITH_Z9_DEBUG_MENU=' + ('1' if args.debug_menu else '0'),
    '-DM3_C120_NEF_SHIFT=' + ('1' if args.c120_nef_shift else '0'),
    '-DM3_DISPLACED_ORR_WORD=' + hex(struct.unpack_from('<I', orig, recipe['displaced_word_offset'])[0]),
]
flags += debug_menu_feature.flags(P)
# Default f2call layout is the HSFC parent/submenu version.  The direct flat
# release page is opt-in via --f2call-flat (QEMU/test builds).
if args.f2call_flat:
    flags.append('-DFN2R_FLAT=1')
if args.version == '5.31':
    flags.append('-DZ9_FW_531')

UNIT_SUBDIR = {'native_he_backend': 'core', 'native_he_backend_resource': 'core', 'native_he_backend_write': 'core', 'stock_nef_job': 'core', 'hsfc_geometry_mode': 'hsfc', 'native_codec_live': 'core', 'native_c120_nef': 'core', 'native_preview_policy': 'hsfc', 'native_precapture_limit': 'hsfc', 'native_virtual_nrmap': 'hsfc', 'native_frame_grade': 'hsfc', 'native_auxiliary_gate': 'hsfc', 'native_live_settings_stock': 'live_setting', 'native_hsfc_policy': 'live_setting', 'native_buffer_publish': 'gui', 'native_dcf_plan': 'gui', 'native_hud_publish': 'gui', 'native_hud_quality': 'gui', 'native_hud_remaining': 'gui', 'native_c120_live_view': 'gui', 'fn2r_recall': 'fn2call', 'hsfc_sound_test': 'fn2call', 'native_debug_menu': 'debug_menu', 'z9_debug': 'debug_menu'}

def unit_source(n):
    sub = UNIT_SUBDIR.get(n)
    return (F / sub if sub else F) / (n + '.c')

objects = []

for n in names:
    o = n + '.o'
    run(['aarch64-linux-gnu-gcc', *flags, '-c', str(unit_source(n)), '-o', o])
    objects.append(o)

asm_units = [
    (F / 'hsfc' / 'native_auxiliary_gate.S', 'auxiliary_hooks.o'),
    (F / 'sys' / 'backend_hooks.S', 'backend_hooks.o'),
    (F / 'hsfc' / 'hsfc_grade_hooks.S', 'hsfc_grade_hooks.o'),
    (F / 'fn2call' / 'fn2r_hooks.S', 'fn2r_hooks.o'),
    (F / 'fn2call' / 'fn2r_labels.S', 'fn2r_labels.o'),
    (F / 'fn2call' / 'fn2r_menu_lookup.S', 'fn2r_menu_lookup.o'),
]
# stock mode keeps only native_auxiliary_gate.S and backend_hooks.S from asm_units
for source, n in asm_units:
    run(['aarch64-linux-gnu-gcc', *flags, '-c', str(source), '-o', n])
    objects.append(n)

# ---- standalone debug page generated label hook ----
if args.debug_menu:
    objects += debug_menu_feature.compile_units(run, flags, B, P)


# ---- linker symbol table ----
symbols = dict(
    m3_auxiliary8_allowed=1090937908, m3_auxiliary8_rejected=1090937900,
    codec_decoder_continue=1089130804, native_text_continue=1077077376,
    m3_native_original_core_continue=1087851512, m3_native_original_gate_continue=1087851836,
    m3_native_original_epilogue=1087852412, m3_native_original_space_continue=1087851976,
    m3_native_original_footer_continue=1087852316, m3_original_settings_load=1090609160,
    m3_original_settings_client=1087838012, m3_original_hsfc_fine_continue=1087662532,
    m3_original_imageinfo_grade_continue=1090907492, native_E_release=1090861180,
    native_compose=1080855960, retain_continue=1089131088,
    fn2r_native_get_continue=0x41019248,
    fn2r_quick_normal_cmp_continue=0x40ed81c0,
    fn2r_quick_hold_cmp_continue=0x40ed81f8,
    fn2r_quick_common_continue=0x40ed81c4,
    fn2r_quick_native_ch_continue=0x40ed81fc,
)

(B / 'layout.ld').write_text(
    ' '.join((f'{n} = 0x{v:x};' for n, v in symbols.items()))
    + ' SECTIONS { . = 0x44f6c000; .text : { *(.text*) } .rodata : { *(.rodata*) } /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) } }\n'
)
run(['aarch64-linux-gnu-ld', '--build-id=none', '-T', 'layout.ld', *objects, '-o', 'menu.elf'])
assert not run(['aarch64-linux-gnu-nm', '-u', 'menu.elf']).strip()

s = {v[2]: int(v[0], 16) for line in run(['aarch64-linux-gnu-nm', '-n', 'menu.elf']).splitlines() if len((v := line.split())) == 3}
sections = run(['aarch64-linux-gnu-objdump', '-h', 'menu.elf'])
assert not any((line.split()[1] in ['.bss', '.data', '.got', '.tdata', '.tbss'] and int(line.split()[2], 16) for line in sections.splitlines() if len(line.split()) >= 3 and line.split()[0].isdigit()))

run(['aarch64-linux-gnu-objcopy', '-O', 'binary', 'menu.elf', 'menu.bin'])
(B / 'disassembly.txt').write_text(run(['aarch64-linux-gnu-objdump', '-d', 'menu.elf']))

code = (B / 'menu.bin').read_bytes()
end = ENTRY + len(code) + 4095 & ~4095
assert BASE + len(orig) < ENTRY and end < 1167589376

out = bytearray(orig)
out.extend(bytes(ENTRY - BASE - len(out)))
out.extend(code)
patches = []


def off(a):
    return a - 42913017856 if 42991648768 <= a < 42994561024 else a - BASE


def branch(pc, to, link=False):
    d = to - pc
    assert not d % 4 and -(1 << 27) <= d < 1 << 27
    return struct.pack('<I', (2483027968 if link else 335544320) | d // 4 & 67108863)


def patch(a, new, expected, consumer):
    i = off(a)
    old = orig[i:i + len(new)]
    guard = profile['patches'][hex(a)]
    assert len(new) == guard['bytes'] and hashlib.sha256(old).hexdigest() == guard['original_SHA256'] and (out[i:i + len(new)] == old)
    out[i:i + len(new)] = new
    patches.append(dict(VA=hex(a), bytes=len(new), original_SHA256=hashlib.sha256(old).hexdigest(), new_SHA256=hashlib.sha256(new).hexdigest(), consumer=consumer))



def append(blob, align=16):
    out.extend(bytes(-len(out) % align))
    p = len(out)
    out.extend(blob)
    return BASE + p


# ---- build hook feature modules ----
ctx = BuildContext(
    orig=orig, out=out, patches=patches, patch=patch, append=append,
    branch=branch, off=off, symbols=s, profile=profile, args=args,
    base=BASE, entry=ENTRY, output_dir=B, code_end=end,
)
apply_features(ctx)

payload = B / 'payload.bin'
ver = profile['versions'][args.version]
expected_prefix = ver.get('prefix_SHA256', profile.get('expected_prefix_SHA256'))
expected_prefix_bytes = ver.get('prefix_bytes', profile.get('expected_prefix_bytes'))
if not FEATURE_BUILD:
    assert expected_prefix and hashlib.sha256(out).hexdigest() == expected_prefix
    assert expected_prefix_bytes is None or len(out) == expected_prefix_bytes
payload.write_bytes(out)

import binascii
prefix = bytes(out)
if not FEATURE_BUILD:
    assert hashlib.sha256(prefix).hexdigest() == expected_prefix
    assert expected_prefix_bytes is None or len(prefix) == expected_prefix_bytes
(B / 'prefix.bin').write_bytes(prefix)
if args.version == '5.31':
    final = bytearray(prefix + b'Ver.05.31.00\0')
else:
    final = bytearray(prefix + b'Ver.05.32.00\0')

if not FEATURE_BUILD:
    assert hashlib.sha256(final).hexdigest() == ver['MAIN_SHA256']
(B / 'payload.bin').write_bytes(final)
output_name = 'eg1990_053100.bi' if args.version == '5.31' else 'eg1990_053200.bi'
(B / output_name).write_bytes(final + struct.pack('>H', binascii.crc_hqx(final, 0)))

actual_prefix_sha = hashlib.sha256(prefix).hexdigest()
actual_main_sha = hashlib.sha256(final).hexdigest()
actual_payload_file_sha = hashlib.sha256(payload.read_bytes()).hexdigest()
expected_prefix_sha = ver.get('prefix_SHA256', profile.get('expected_prefix_SHA256'))
expected_main_sha = ver.get('MAIN_SHA256')
expected_payload_len = ver.get('prefix_bytes', profile.get('expected_prefix_bytes'))
output_checks = {
    'prefix_sha256_ok': expected_prefix_sha is None or actual_prefix_sha == expected_prefix_sha,
    'payload_sha256_ok': expected_main_sha is None or actual_main_sha == expected_main_sha,
    'payload_file_sha256_ok': expected_main_sha is None or actual_payload_file_sha == expected_main_sha,
    'payload_length_ok': expected_payload_len is None or len(final) == expected_payload_len,
}
if args.version in ('5.31', '5.32'):
    if args.strict_output_sha256:
        assert output_checks['prefix_sha256_ok'], 'prefix SHA-256 mismatch'
        assert output_checks['payload_sha256_ok'], 'payload SHA-256 mismatch'
        assert output_checks['payload_length_ok'], 'payload length mismatch'
        assert output_checks['payload_file_sha256_ok'], 'payload file SHA-256 mismatch'
    else:
        for label, ok, actual, expected in [
            ('prefix_SHA256', output_checks['prefix_sha256_ok'], actual_prefix_sha, expected_prefix_sha),
            ('MAIN_SHA256', output_checks['payload_sha256_ok'], actual_main_sha, expected_main_sha),
            ('payload_length', output_checks['payload_length_ok'], len(final), expected_payload_len),
        ]:
            if not ok:
                print(f'WARNING output {label}: actual={actual} expected={expected}', file=sys.stderr)

report = dict(
    passed=True,
    version=args.version,
    prefix_SHA256=actual_prefix_sha,
    MAIN_SHA256=actual_main_sha,
    bytes=len(final),
    patches=patches,
    device_qualified=False,
    C120_SIZE_UI=True,
    Z9_DCF_NEF_COUNT=1,
    WITH_Z9_DEBUG_MENU=bool(args.debug_menu),
    C120_NEF_SHIFT=bool(args.c120_nef_shift),
    C120_STRICT_CROP=True,
    NEF_FAIL_CANCEL=True,
    C120_IMAGE_SIZE_SMALL=True,
    WITH_SHOTINFO=0,
    FEATURE_BUILD=FEATURE_BUILD,
    verification=dict(output_sha256_enforced=args.strict_output_sha256, **output_checks, package_sha256_ok=False),
)

if args.stock is not None and not args.no_pack:
    default_pkg = {'5.31': 'Z_9_0531_patch.bin', '5.32': 'Z_9_0532_patch.bin'}[args.version]
    pkg_out = (args.package_output or (B / default_pkg)).resolve()
    assert not pkg_out.exists() and not pkg_out.is_relative_to(P), 'new package output outside repo required'
    from container import build as pack_container
    from readback import verify as readback_verify
    encoded, _pack_info = pack_container(stock_bytes, bytes(final), stock_tables, stock_key, stock_modules_map)
    expected_ver = ('05.' + args.version.split('.')[1] + '.00').encode()
    preport, _ = readback_verify(encoded, stock_tables, stock_key, stock_plain, stock_modules_map, hashlib.sha256(final).hexdigest(), 0x5820000, expected_ver)
    with pkg_out.open('xb') as f:
        f.write(encoded)
    expected_package = ver.get('package_SHA256')
    package_sha256_ok = (
        expected_package is not None and
        preport['package_SHA256'] == expected_package and
        hashlib.sha256(encoded).hexdigest() == expected_package and
        hashlib.sha256(pkg_out.read_bytes()).hexdigest() == expected_package
    )
    if args.strict_output_sha256:
        assert preport['package_SHA256'] == expected_package, 'package SHA-256 mismatch'
        assert hashlib.sha256(encoded).hexdigest() == expected_package, 'encoded package SHA-256 mismatch'
        assert hashlib.sha256(pkg_out.read_bytes()).hexdigest() == expected_package, 'package file SHA-256 mismatch'
    elif not package_sha256_ok:
        print(f"WARNING output package_SHA256: actual={preport['package_SHA256']} expected={expected_package}", file=sys.stderr)
    report['package'] = dict(
        passed=preport['passed'],
        version=args.version,
        MAIN_SHA256=preport['payload_SHA256'],
        package_SHA256=preport['package_SHA256'],
        package_sha256_verified=package_sha256_ok,
        package_bytes=preport['package_bytes'],
        package_output=str(pkg_out),
        other_five_modules_unchanged=True,
        physical_acceptance=False,
    )
    report['verification']['package_sha256_ok'] = package_sha256_ok

(B / 'build-report.json').write_text(json.dumps(report, indent=2))
print(json.dumps({k: v for k, v in report.items() if k != 'patches'}))
