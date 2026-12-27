"""QEMU-only HSFC submenu validation mounted in the stock shutter-sound menu.

Enabled only by tools/build.py --hsfc-sound-test.  The normal f2call build is
unchanged; this test build additionally replaces the audio/shutter-sound submenu
rows and page/list refreshes with a one-row HSFC parent opening the same
custom leaf 0x6C6.  The parent row0 Shutter-sound label stays stock; the
Type A..E value strings are changed to HSFC so the user selects the stock
'Type' row to enter the test page.  It writes the recall mask when a Cxx is chosen (same
fn2r_hsfc_submit path) so the parent summary can be observed.
"""
import struct


PAGE_REFRESH_SITE = 0xa028f42a8
LIST_REFRESH_SITE = 0xa028f42d8
TYPE_LABEL_SITES = [0x4200b5e2, 0x4200b5e9, 0x4200b60a, 0x4200c1c0, 0x4200c1c7]
TITLE_LABEL_SITE = 0x42790492


def add_names(names):
    if 'hsfc_sound_test' not in names:
        names.append('hsfc_sound_test')


def apply(c):
    s = c.symbols
    def p(a, new, why):
        guard = c.profile['patches'].get(hex(a))
        if guard is None:
            old = c.orig[c.off(a):c.off(a) + len(new)]
            import hashlib
            c.profile['patches'][hex(a)] = {
                'bytes': len(new),
                'original_SHA256': hashlib.sha256(old).hexdigest(),
                'consumer': 'HSFC-SOUND-TEST ' + why,
            }
        c.patch(a, new, None, 'HSFC-SOUND-TEST ' + why)

    # Keep the stock Shutter-sound toggle untouched.  Rename the Type A..E
    # parent values instead; selecting the 'Type' row enters the sound page.
    # Each original ASCII Type string is 7 bytes, so 'HSFC\0' fits.
    for site in TYPE_LABEL_SITES:
        p(site, b'HSFC\x00', 'audio Type parent value -> HSFC (select Type to enter test page)')
    # 1220 debug-menu pattern (QEMU-safe): keep the Camera sounds parent
    # native, override the Type submenu page/list refresh, and publish one
    # HSFC row.  The list refresh intentionally skips stock 0x405a575c, which
    # reaches the audio/DSP MMIO save path; no 0x1508 shim is needed.
    p(PAGE_REFRESH_SITE, struct.pack('<Q', s['hsfc_sound_page_refresh']),
      'audio page refresh publishes HSFC row and updates summary (stock page handler called)')
    p(LIST_REFRESH_SITE, struct.pack('<Q', s['hsfc_sound_list_refresh']),
      'audio list refresh publishes HSFC row only (stock DSP refresh skipped)')
    # Type submenu title ("Shutter sound"): 1220 debug page patches this same
    # site and documents that the parent Shutter sound row stays native.
    p(TITLE_LABEL_SITE, ('HSFC' + ' ' * 9)[:13].encode('utf-16-le'),
      'Type submenu title -> HSFC (parent Shutter sound row stays native)')
