"""Minimal Fn2/Fn1 recall release-target extension (5.32).

Scope: stock "Recall shooting functions" release page only.  Adds C15/C30/C60/
C120 rows, release-target getter overlay, save/notify extension and the native
CH2 -> Quick mapping.  No VR, no HSFC menu, no audio/runtime heap.
"""
import hashlib
import struct


def apply(c):
    if c.args.version not in ('5.31', '5.32'):
        return
    batch_pc = 0x410dc73c if c.args.version == '5.31' else 0x410dc734
    notify_pc = 0x410dc768 if c.args.version == '5.31' else 0x410dc760
    s = c.symbols
    base = c.base

    def at(a):
        if 0xa02808000 <= a < 0xa02acf000:
            return a - 0x9fdd0b000
        return a - base

    def rd(a, n):
        return c.orig[at(a):at(a) + n]

    def q(a):
        return struct.unpack('<Q', rd(a, 8))[0]

    def p(a, new, why):
        key = hex(a)
        guard = c.profile['patches'].get(key)
        if guard is None:
            old = c.orig[at(a):at(a) + len(new)]
            c.profile['patches'][key] = {
                'bytes': len(new),
                'original_SHA256': hashlib.sha256(old).hexdigest(),
                'consumer': 'FN2R ' + why,
            }
        elif key in c.profile['patches'] and guard.get('bytes') == len(new) and guard.get('original_SHA256'):
            # Existing baseline patch: verify it is not in the way.
            old = c.orig[at(a):at(a) + len(new)]
            if hashlib.sha256(old).hexdigest() != guard['original_SHA256']:
                raise AssertionError(('FN2R patch overlaps changed site', key, why))
        c.patch(a, new, None, 'FN2R ' + why)

    def event_table(ptr):
        rows = []
        for i in range(40):
            row = bytearray(rd(ptr + i * 32, 32))
            event = struct.unpack_from('<Q', row)[0]
            if event > 0xffff:
                raise AssertionError(('FN2R bad event', hex(ptr), i))
            rows.append(row)
            if event == 0x3ca:
                return rows
        raise AssertionError(('FN2R missing event terminator', hex(ptr)))

    # ---- stock release page: CH / CL / S / Cxx ---------------------------
    # Default restored layout: Release page CH/CL/S/HSFC, then HSFC submenu
    # with C15/C30/C60/C120.  Direct flat layout is opt-in via --f2call-flat
    # (QEMU/test builds only); FLAT is false in the normal build.
    h = 0xa028c2e70
    old = rd(q(h + 16), 3 * 44)
    original_ptrs = list(struct.unpack('<3Q', rd(q(h + 24), 24)))
    FLAT = bool(getattr(c.args, 'f2call_flat', False))
    if FLAT:
        cxx_rows = []
        # row+0x14 is the trailing/return value label.  The S-row donor carries
        # 0x166c (the "S" single-shot icon); each Cxx row must return its own
        # fps value instead: 15fps/30fps/60fps/120fps.
        for label, ui, value in (
                (0x95e, 0x7ea1, 0xc9f), (0x753, 0x7ea2, 0xc84),
                (0xc9c, 0x7ea3, 0xc85), (0xc9d, 0x7ea4, 0xca0)):
            row = bytearray(old[2 * 44:3 * 44])  # S row donor
            struct.pack_into('<I', row, 0, label)
            struct.pack_into('<I', row, 20, value)
            struct.pack_into('<I', row, 24, ui)
            cxx_rows.append(bytes(row))
        new_ptrs = []
        for i in range(7):
            source = original_ptrs[min(i, 2)]
            table = event_table(source)
            for row in table:
                if struct.unpack_from('<Q', row, 8)[0] == 0x4051121c:
                    struct.pack_into('<Q', row, 8, s['fn2r_release_submit'])
            new_ptrs.append(c.append(b''.join(table), 8))
        rows_va = c.append(old + b''.join(cxx_rows), 4)
        ev_va = c.append(struct.pack('<7Q', *new_ptrs), 8)
        p(h + 16, struct.pack('<Q', rows_va), 'flat release rows 3->7 (CH/CL/S/C15/C30/C60/C120)')
        p(h + 24, struct.pack('<Q', ev_va), 'flat release event pointers 7 rows')
        p(h + 32, struct.pack('<H', 7), 'flat release row count 7')
        print('FN2R FLAT release layout: CH/CL/S/C15/C30/C60/C120')
    else:
        hsfc_row = bytearray(old[0:44])          # submenu-link donor row (CH)
        if getattr(c.args, 'f2call_hsfc_stock_label', False):
            hsfc_label = 0x433
        else:
            hsfc_label = 0xc9e  # v39 new-label range; maps to "HSFC"
        struct.pack_into('<I', hsfc_row, 0, hsfc_label)  # label "HSFC" (or stock CH debug)
        struct.pack_into('<I', hsfc_row, 20, 0x166c)     # S donor; refresh clears it (v39)
        struct.pack_into('<I', hsfc_row, 24, 0x7ea0)     # HSFC row UI
        new_ptrs = []
        for i in range(4):
            source = original_ptrs[i] if i < 3 else original_ptrs[0]
            table = event_table(source)
            for row in table:
                event = struct.unpack_from('<Q', row)[0]
                action = struct.unpack_from('<Q', row, 8)[0]
                if i < 3:
                    if action == 0x4051121c:
                        struct.pack_into('<Q', row, 8, s['fn2r_release_submit'])
                else:
                    # v39/1220 reference: 0x298/0x2b1 open a child link,
                    # 0x29d/0x2c0 commit; 0x2b2 stays stock (not an open event).
                    if event in (0x298, 0x29d, 0x2b1, 0x2c0):
                        struct.pack_into('<Q', row, 8, s['fn2r_hsfc_open'])
                        struct.pack_into('<Q', row, 16, 0)
                        struct.pack_into('<Q', row, 24, 0x6c6)
            new_ptrs.append(c.append(b''.join(table), 8))
        rows_va = c.append(old + hsfc_row, 4)
        ev_va = c.append(struct.pack('<4Q', *new_ptrs), 8)
        p(h + 16, struct.pack('<Q', rows_va), 'release rows 3->4 (CH/CL/S/HSFC)')
        p(h + 24, struct.pack('<Q', ev_va), 'release event pointers 4 rows')
        p(h + 32, struct.pack('<H', 4), 'release row count 3->4')

    if not FLAT and not getattr(c.args, 'f2call_no_lookup', False):
        # Custom stock-menu leaf lookup: only slot2/id 0x6C6 returns our HSFC page.
        # Keep the original v39 free leaf ID; stock release-page lookup remains intact.
        p(0x403d6618, c.branch(0x403d6618, s['fn2r_menu_lookup_hook'], False),
          'stock menu lookup routes HSFC leaf 0x6C6')

    # Release page refresh callback: stock values first, then Cxx selection mark.
    if not getattr(c.args, 'f2call_no_refresh', False):
        p(0xa028f2258, struct.pack('<Q', s['fn2r_release_refresh']),
          'release page refresh callback')

    # Parent "Release mode" row summary (UI 0x342f): v39 C15/C30 did this via
    # extras; do the same for C15/C30/C60/C120 without adding a VR row.
    p(0xa028f1fd8, struct.pack('<Q', s['fn2r_parent_refresh']),
      'parent release-mode summary refresh')
    p(0xa028f1ff8, struct.pack('<Q', s['fn2r_parent_values']),
      'parent release-mode summary values')

    # Native CH/CL right-navigation speed children: wrap their stock submit
    # callbacks so an accepted native speed clears our private override.
    for state, old_action, name in [(0x236, 0x405110e0, 'fn2r_ch_submit'),
                                    (0x237, 0x40511184, 'fn2r_cl_submit')]:
        va = 0xa02909790 + (state - 0x225) * 96
        h = q(va + 80)
        n = struct.unpack('<H', rd(h + 32, 2))[0]
        old_ptrs = struct.unpack('<' + 'Q' * n, rd(q(h + 24), n * 8))
        seen = {}
        new_ptrs = []
        replaced = 0
        for ptr in old_ptrs:
            if ptr not in seen:
                table = event_table(ptr)
                for row in table:
                    if struct.unpack_from('<Q', row, 8)[0] == old_action:
                        struct.pack_into('<Q', row, 8, s[name])
                        replaced += 1
                seen[ptr] = c.append(b''.join(table), 8)
            new_ptrs.append(seen[ptr])
        assert replaced > 0, ('FN2R speed child action not found', hex(state))
        ep = c.append(struct.pack('<' + 'Q' * n, *new_ptrs), 8)
        p(h + 24, struct.pack('<Q', ep),
          'speed child %03x submit -> %s' % (state, name))

    # ---- native hooks ----
    p(0x41019238, c.branch(0x41019238, s['fn2r_getter_hook'], False),
      'getter trampoline: release target overlay')
    p(0x40ed81bc, c.branch(0x40ed81bc, s['fn2r_quick_normal_extend'], False),
      'normal CH2 Quick compare: C15/C30/C60/C120')
    p(0x40ed81f4, c.branch(0x40ed81f4, s['fn2r_quick_hold_extend'], False),
      'hold CH2 Quick compare: C15/C30/C60/C120')
    p(batch_pc, c.branch(batch_pc, s['fn2r_save_batch'], True),
      'save current: append private recall mask field')
    p(notify_pc, c.branch(notify_pc, s['fn2r_save_notify'], True),
      'save notify: include private recall mask field')

    # Label resolver: authored labels 0xC9C/0xC9D/0xC9E and fps values 0xC84/0xC85/0xC9F/0xCA0 (
    # HSFC parent, fps subpage labels, and flat-row fps return values).
    # --debug-menu owns the same label dispatch site; its generated chain routes
    # the same range to fn2r_label_lookup (features/debug_menu.py).
    if not getattr(c.args, 'debug_menu', False):
        p(0x4032e57c, c.branch(0x4032e57c, s['fn2r_label_hook'], False),
          'new-label resolver for C15/C30/C60/C120 rows')
