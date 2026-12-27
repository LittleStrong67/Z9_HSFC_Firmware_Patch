/*
 * native_c120_live_view.c - C120 live-view/playback display-size hooks (Z8 QS/QR/PN/PM).
 *
 * Problem
 *   C120 RAW is FX-half 4140x2756 / JPEG S 4128x2752, but stock reports L:
 *   live-view sources 0x0400210E / 0x2117 are 0.  The original design kept
 *   NEF MakerNote 0x003E=1 (L) and only patched display values.  0.7.1 camera
 *   testing showed that 0x003E=3 (Small) fixes the playback-zoom raw magenta
 *   band; native_he_backend.c now patches 0x003E to 3.  PN/PM still force S
 *   for a C120 NEF-alone frame so labels do not depend on getter values.
 *
 * Implementation
 *   1) Live-view/i-menu (records 118 QS, 120 QR)
 *      - 118: source 0x0400210E (record+0) -> 0x2505, slot 0x2e, callback 0x406a5cec
 *        (i-menu and non-RAW-only live-view element 0x35).
 *      - 120: source 0x2117 (record+0) -> 0x2506, slot 0x31, callback 0x406a5d18
 *        (RAW-only element 0x35 when quality code 0x2503==3).
 *      - In photo C120 both callbacks replace the source with SIZE_S (2) and
 *        call the original callback.
 *   2) Requeue
 *      - Callbacks only run when a source changes; C120 sources stay 0 (L).
 *        Z9_c120_live_view_requeue() writes current source to record+0x10,
 *        dirty+0x29, QFULL=1 (full scan); caller wakes after all records.
 *      - Triggers: mode records 93/129/130 via m3_hud_mode_callback();
 *        ordinary grade 114 (FINE <-> JPEG NORMAL / RAW) via
 *        Z9_hud_ordinary_grade_callback(), which also requeues 113.
 *        115/117 are not used by the active build.
 *   3) Playback (PN NEF size, PM main size)
 *      - PN 5.31 0x4079eb88 / 5.32 0x4079ec30; PM 5.31 0x4079e9cc / 5.32
 *        0x4079ea74.
 *      - If displayed width/height are 4128x2752, area FX, and both NEF/main
 *        getters are L, PN/PM return SIZE_S (2); otherwise return original.
 *        Other callers of the getters stay stock.
 *
 * Scope
 *   HUD owns quality 112/113, remaining 24, mode 93/129/130 and ordinary 114;
 *   record 116 (star) is not hooked.  This module owns 118/120 and PN/PM.
 *   No source properties or NEF metadata are changed.
 *   Z89 parity: QS/QR record callbacks check only Z9_c120_photo() (photo mode
 *   and C120 release identity), with no live grade/stock-fallback gate.
 *   Playback PN/PM follow Z89's geometry/size-only identity (4128x2752, FX,
 *   NEF L, main L): playback has no live release-mode context and both getters
 *   are called from global playback call sites, so they do not inspect live
 *   mode or grade.
 */
#include "native_gui.h"
#include "native_c120_constants.h"
#include "native_hsfc_policy.h"
/* Property getter adapter over shared Z9 address. */
/*
 * True in photo C120.  Same predicate as Z8 c120_photo():
 * G_PHOTO==1 && release mode==C120.  Uses shared Z9 state addresses/modes.
 */
static int Z9_c120_photo(void) {
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z9_NATIVE_PROP_GET)(0x1d00u) == Z9_PHOTO_MODE_PHOTO &&
           ((uint32_t (*)(uint32_t))(uintptr_t)Z9_NATIVE_PROP_GET)(0x1c26u) == Z9_MODE_C120;
}
/*
 * True when playback object `o` describes a C120 NEF-alone frame:
 * displayed 4128x2752, FX area (same tests as Z8 c120_nef_alone()).
 */
static int Z9_c120_nef_alone(uint64_t o) {
    return (Z9_C120_PB_WIDTH(o) & 0xffffu) == Z9_JPEG_S_W &&
           (Z9_C120_PB_HEIGHT(o) & 0xffffu) == Z9_JPEG_S_H &&
           Z9_C120_PB_AREA(o) == Z9_IMAGE_AREA_FX;
}
/*
 * QS record 118 callback.  In photo C120 force size S, then forward to the
 * original CB_SIZE callback (Z8: QS).  Z89 parity: no grade/fallback gate.
 */
uint32_t Z9_c120_quality_size_callback(uint32_t v, uint64_t rec) {
    if (Z9_c120_photo()) v = Z9_JPEG_SIZE_S;
    return Z9_GUI_CB_SIZE(v, rec);
}
/*
 * QR record 120 callback.  In photo C120 force size S, then forward to the
 * original CB_RSIZE callback (Z8: QR).  Z89 parity: no grade/fallback gate.
 */
uint32_t Z9_c120_raw_size_callback(uint32_t v, uint64_t rec) {
    if (Z9_c120_photo()) v = Z9_JPEG_SIZE_S;
    return Z9_GUI_CB_RSIZE(v, rec);
}
/*
 * PN playback NEF size getter.  A C120 NEF-alone frame is S; return S for it
 * regardless of whether the original getter is 0 (L) or already 3 (Small
 * MakerNote 0x003E).  Other objects keep the original getter value.
 */
uint32_t Z9_c120_pb_nef_size(uint64_t o) {
    uint32_t s = Z9_C120_PB_NEF(o);
    if (Z9_c120_nef_alone(o))
        s = Z9_JPEG_SIZE_S;
    return s;
}
/*
 * PM playback main size getter.  A C120 NEF-alone frame's main member is S;
 * force S for the same geometry/NEF-alone identity, independent of the NEF
 * getter (old L or new Small).  Other objects keep the original getter value.
 */
uint32_t Z9_c120_pb_main_size(uint64_t o) {
    uint32_t s = Z9_C120_PB_MAIN(o);
    if (Z9_c120_nef_alone(o))
        s = Z9_JPEG_SIZE_S;
    return s;
}
/*
 * Re-mark C120 size records 118/120 so the next GUI pass republishes their
 * current source values.  Mirrors the Z8 C120 size-label requeue: write value at
 * record+0x10, set dirty at +0x29, set QFULL; the caller wakes once after all
 * records are prepared.  Called from the HUD mode callback for records
 * 93/129/130 (photo/live-view state, photo mode, release mode) and the C120
 * record 114 handler.
 */
void Z9_c120_live_view_requeue(void) {
    /* Same fixed source properties as v60/Z89; do not rely on record+0. */
    gui_record_requeue(Z9_GUI_REC_QSIZE, 0x0400210eu);
    gui_record_requeue(Z9_GUI_REC_RSIZE, 0x2117u);
    /* Caller wakes once after all records  are prepared. */
}
