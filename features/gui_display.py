"""Native GUI display hooks: HUD callbacks, C120 live-view labels, DCF count.

HUD callbacks (112/113/24/93/129/130, and 114)
---------------------------------------------
Installs exact record-callback pointers for effective quality and mode/photo
refresh.  The record 24 HUD remaining callback hook is currently commented out;
its code is kept in native_hud_remaining.c.  Record 116 (QSTAR) is intentionally not hooked;
its helper remains present but unused.  Record 114 (ordinary JPEG grade) is registered in the current build
(C120 is always enabled): its original callback runs first, then effective
file type 113 and C120 size 118/120 are requeued.  Ordinary 115/117 are not used by the active build.

C120 live-view size labels and playback getter hooks (Z8 QS/QR/PN/PM port)
---------------------------------------------------------------------------
C120 hooks; C120 is always enabled:
  record 118 C120 QS quality size -> Z9_c120_quality_size_callback
  record 120 C120 QR raw size     -> Z9_c120_raw_size_callback
  playback PN/PM size getters     -> Z9_c120_pb_nef_size/main_size
These size values are HUD/parameter labels, not live-view image pixels; see
native_c120_live_view.c for the C120 RAW display analysis and FINE-fallback rules.

DCF remaining-count hook (HN10 NEF-aware plan, 7-ID subscription)
-----------------------------------------------------------------
HN10 rewrites the stock one-JPEG DB_REMAIN plan on a stack copy into a one-NEF
plan and installs the DCF subscription item hook for stock 5 + QTYPE + RAWREC
(7-ID).  The two JPEG-only subscription ids (QGRADE/QSTAR) are deliberately
not installed.  The DCF plan itself is RAW-only: RAW-only and RAW+JPEG
selections both count as one NEF; there is no JPEG item and no JPEG estimate.
Z9_DCF_NEF_COUNT=1 installs the hooks; =0 installs none.
"""
import struct

REC_TABLE = 42993075872

def apply(c):
    s = c.symbols
    p = c.patch
    b = c.branch

    # ---------------- DCF HN10 ----------------
    hook = 0x40867750 if c.args.version == '5.31' else 0x408677f8
    p(hook, b(hook, s['m3_dcf_plan_expand'], True), None,
      'Z8 HN10 port: NEF-aware DCF remaining plan; stock EXPAND receives a stack copy, global plan untouched')

    # DCF subscription item hook: stock 5 + QTYPE + RAWREC (7-ID).
    item_hook = 0x408731cc if c.args.version == '5.31' else 0x40873274
    p(item_hook, b(item_hook, s['m3_dcf_item_callback'], True), None,
      'Z8 HN10: DCF subscription item hook; OR 0x100 on quality/RAW-recording changes for active RAW display')

    # stock 5 + QTYPE + RAWREC.
    id_qtype = 0x06000604
    id_rawrec = 0x06000608
    dcf_ids = [0x601, 0x2000682, 0x06000683, 0x200142a, 0x2000600,
               id_qtype, id_rawrec]
    ids_va = c.append(struct.pack('<7I', *dcf_ids), align=16)
    assert ids_va + 28 <= c.payload_end, ('DCF 7-ID table beyond payload_end', hex(ids_va))
    if c.args.version == '5.31':
        movz_va, movk_va, count_va = 0x408716f0, 0x40871700, 0x40871734
    else:
        movz_va, movk_va, count_va = 0x40871798, 0x408717a8, 0x408717dc
    p(movz_va, struct.pack('<I', 0xD2800002 | ((ids_va & 0xffff) << 5)), None,
      'Z8 HN10: DCF subscription 7-id table low address')
    p(movk_va, struct.pack('<I', 0xF2A00002 | (((ids_va >> 16) & 0xffff) << 5)), None,
      'Z8 HN10: DCF subscription 7-id table high address')
    p(count_va, struct.pack('<I', 0x52800003 | (7 << 5)), None,
      'Z8 HN10: DCF subscription count 5 -> 7')

    # ---------------- C120 live-view ----------------
    if getattr(c.args, 'version', '5.32') == '5.31':
        sites = [(0x4079e9cc, 'Z9_c120_pb_main_size'), (0x4079eb88, 'Z9_c120_pb_nef_size')]
    else:
        sites = [(0x4079ea74, 'Z9_c120_pb_main_size'), (0x4079ec30, 'Z9_c120_pb_nef_size')]
    for pc, name in sites:
        p(pc, b(pc, c.symbols[name], True), None, 'C120 playback main/NEF size getter')

    for index, name in [(118, 'Z9_c120_quality_size_callback'),
                        (120, 'Z9_c120_raw_size_callback')]:
        p(REC_TABLE + index * 104 + 48, struct.pack('<Q', c.symbols[name]), None,
          f'C120 GUI size/raw-size record callback {index}')

    # ---------------- HUD record callbacks ----------------
    entries = [
        (112, 'm3_hud_quality_callback'),
        (113, 'm3_hud_quality_callback'),
        (93, 'm3_hud_mode_callback'), (129, 'm3_hud_mode_callback'),
        (130, 'm3_hud_mode_callback'),
        # HUD remaining callback hook disabled; code kept in native_hud_remaining.c.
        # (24, 'm3_hud_remaining_callback'),
        # Stock baseline keeps the Z9 star hook disabled; retain this entry
        # so 116 can be re-enabled without reconstructing it.
        # (116, 'm3_hud_star_callback'),
     ]
    entries.append((114, 'Z9_hud_ordinary_grade_callback'))
    for index, name in entries:
        p(REC_TABLE + index * 104 + 48, struct.pack('<Q', c.symbols[name]), None,
          'Exact native GUI record callback only; scoped private quality, original fallback, native bounded refresh')

# Record / source / target reference (source = GUI property id; record+0x10
# caches it, and some sources use a 0x500-based alias in the record table).
#   93  M218C  source 0x218c         photo/live-view state -> 0x251c mode record
#   112 QGRADE source 0x2119         effective JPEG grade  -> quality code 0x2503
#   113 QKIND  source 0x211a         effective file type   -> quality code 0x2503
#   114 OGRADE source DS 0x06000605  ordinary JPEG grade   -> slot 0x86 (C120 only)
#   115 OTYPE  source DS 0x06000604  ordinary file type    -> slot 0x86 (reference)
#   116 QSTAR  source 0x211c         effective star        -> 0x2504
#   117 OSTAR  source DS 0x06000606  ordinary star         -> slot 0x87 (reference)
#   118 QSIZE  source 0x0400210e     displayed quality size -> 0x2505 slot 0x2e
#   120 RSIZE  source 0x2117         displayed RAW size     -> 0x2506 slot 0x31
#   129 MPHOTO source 0x2200         photo mode             -> 0x251c mode record
#   130 MREL   source 0x2126         release mode           -> 0x251c mode record
#   24  REMAIN source 0x2401         HUD remaining count
