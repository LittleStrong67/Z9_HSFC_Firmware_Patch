"""Standalone Debug page for --debug-menu builds.

The old WITH_MODEL_WEIGHTS code is reference-only under ref/model_weights.
This feature keeps only test-output content: it repurposes the stock audio
menu rows as the Debug page, publishes the fixed z9_debug ring, and disables
native sound-row actions.  It never scans E7Weights, loads a model or writes
card/NOR.  Enabled only by tools/build.py --debug-menu.

The patch sites are the original audio-menu rows/labels/page/list hooks; the
same sites the historical E7 feature used, now owned by debug-only code.
"""
import struct


PAGE_REFRESH_SITE = 42992616104
LIST_REFRESH_SITE = 42992616152
OUTER_TYPE_SITE = 1079661956
LABEL_DISPATCH_SITE = 1077077372
TITLE_LABEL_SITE = 0x42790492
ROWS_SITE = 42992478656
EVENTS_SITE = 42992478664
COUNT_SITE = 42992478672
RECT_SITES = [42992478680, 42992478688]
SUBMIT_SITES = [1125916664, 1125916696, 1125916856]


def prepare(orig, output_dir, repo_root):
    """Generate the C86..C9A label hook used by the debug rows."""
    base = 0x40160000
    label_word = struct.unpack_from('<I', orig, 0x4032e57c - base)[0]
    asm = ['.section .text.labels,"ax"',
           '.global mark2_discovery_label', 'mark2_discovery_label:',
           'str x8,[sp,#-16]!',
           'cmp w1,#0xc84', 'b.lo .Ldbg_stock',
           'cmp w1,#0xc85', 'b.ls .Ldbg_auth',
           'cmp w1,#0xc9c', 'b.lo .Ldbg_stock',
           'cmp w1,#0xc9f', 'b.ls .Ldbg_auth',
           'cmp w1,#0xca0', 'b.ne .Ldbg_stock',
           '.Ldbg_auth:',
           'ldr x8,[sp],#16', 'b fn2r_label_lookup',
           '.Ldbg_stock:',
           'ldr x8,[sp],#16',
           'cmp w1,#0xc86', 'b.lo 3f', 'cmp w1,#0xc9b', 'b.lo mark2_picker_label', '3:',
           f'.inst {label_word}', 'b native_text_continue']
    (output_dir / 'audio_hooks.S').write_text('\n'.join(asm) + '\n')


def add_names(names):
    for n in ['native_debug_menu', 'z9_debug']:
        if n not in names:
            names.append(n)


def flags(repo_root):
    return ['-I' + str(repo_root / 'firmware' / 'debug_menu')]


def compile_units(run, flags, output_dir, repo_root):
    """Compile only the generated label hook; units come from add_names."""
    run(['aarch64-linux-gnu-gcc', *flags, '-c', 'audio_hooks.S', '-o', 'audio_hooks.o'])
    return ['audio_hooks.o']


def symbols(repo_root):
    return {}


def apply(c):
    base = c.base
    orig = c.orig
    title = 'Debug'

    def patch(a, new, why):
        c.patch(a, new, None, why)

    # Match the working E7 page: initial five native Type rows/count=5.
    # The Debug page's scan/publish then replaces them with 5 native + status
    # row + dynamic debug rows (the old working E7 filename layout).
    rows = orig[1125685156 - base:1125685156 - base + 5 * 44]
    patch(TITLE_LABEL_SITE, ((title + ' ' * 8)[:13]).encode('utf-16-le'),
          'Debug menu title/parent row label')
    rp = c.append(rows, 16)
    ep = c.append(orig[1125685376 - base:1125685376 - base + 40]
                  + 21 * orig[1125685376 - base + 8:1125685376 - base + 16],
                  16)
    patch(ROWS_SITE, struct.pack('<Q', rp), 'Debug initial five native rows')
    patch(EVENTS_SITE, struct.pack('<Q', ep), 'Debug informational row event bindings')
    patch(COUNT_SITE, struct.pack('<H', 5), 'Initial five native rows (E7 form)')
    for pc in RECT_SITES:
        patch(pc, struct.pack('<H', 416), 'Bound native scrolling list rectangle')

    # Keep C86..C9A labels resolvable; all original entries stay unchanged.
    classes = orig[1114585893 - base:1114585893 - base + 3204]
    cp = c.append(classes + 28 * classes[2366:2367], 1)
    words = memoryview(orig[:20709376]).cast('I')
    sites = []
    for i, w in enumerate(words):
        if w & 4286578688 != 3531603968 or w >> 5 & 65535 != 15141:
            continue
        reg = w & 31
        value = w >> 5 & 65535
        pcs = [base + i * 4]
        for j in range(i + 1, min(i + 10, len(words))):
            n = words[j]
            if n & 4286578719 == 4068474880 | reg:
                shift = (n >> 21 & 3) * 16
                value = value & ~(65535 << shift) | (n >> 5 & 65535) << shift
                pcs.append(base + j * 4)
                if shift == 48:
                    break
        if value != 1114585893:
            continue
        sites.append(pcs)
        for pc in pcs:
            word = struct.unpack_from('<I', orig, pc - base)[0]
            shift = (word >> 21 & 3) * 16
            patch(pc, struct.pack('<I', word & ~(65535 << 5) | (cp >> shift & 65535) << 5),
                  'Extended debug label classifier; original entries unchanged')
    assert sites

    # Debug owns the C86..C9A label dispatch in the current stock-menu build.
    patch(LABEL_DISPATCH_SITE, c.branch(LABEL_DISPATCH_SITE, c.symbols['mark2_discovery_label']),
          'C86..C9A debug labels from the standalone debug page')
    for pc in SUBMIT_SITES:
        assert struct.unpack_from('<Q', orig, c.off(pc))[0] == 1079662560
        patch(pc, struct.pack('<Q', c.symbols['mark2_discovery_submit']),
              'Debug row selection is informational (no load/save/native fallback)')
    patch(PAGE_REFRESH_SITE, struct.pack('<Q', c.symbols['mark2_sound_page_refresh']),
          'Debug page entry: prepare state, refresh ring, original page handler, publish rows')
    patch(LIST_REFRESH_SITE, struct.pack('<Q', c.symbols['mark2_sound_refresh']),
          'Debug list refresh: publish current ring snapshot; native rows skipped')
    patch(OUTER_TYPE_SITE, c.branch(OUTER_TYPE_SITE, c.symbols['mark2_outer_type_text'], True),
          'Debug parent Type text; native enum preserved')
