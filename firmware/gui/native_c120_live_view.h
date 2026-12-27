/*
 * native_c120_live_view.h - C120 live-view size labels and playback size hooks.
 *
 * Scope
 *   C120-only UI parameter hooks: QS record 118, QR record 120, and playback
 *   size getters PN/PM.  HUD records (24/112/113/93/129/130) and ordinary grade
 *   114 are owned by native_hud_publish.c; record 116 (star) is not hooked.
 *   Ordinary 115/117 are not used by the active build.
 *
 * Problem and solution (details in native_c120_live_view.c)
 *   C120 RAW is FX-half 4140x2756 / JPEG S 4128x2752, but stock reports L.
 *   The original design kept NEF MakerNote 0x003E=1 (L) and patched only display
 *   values.  0.7.1 camera testing showed that 0x003E=3 (Small) fixes playback
 *   zoom; the NEF header now patches 0x003E to 3.  Records 118/120 still force
 *   S for live-view/i-menu, and PN/PM force S for a C120 NEF-alone playback
 *   object.  Requeue forces 118/120 after mode records 93/129/130 or ordinary
 *   grade record 114 (FINE <-> JPEG NORMAL / RAW).  Source properties and
 *   other getter callers stay stock.
 *
 * Activation / requeue
 *   Hooks are installed by features/gui_display.py (C120 is always enabled).
 *   Z9_c120_live_view_requeue() marks 118/120 dirty and sets QFULL;
 *   the caller posts one GUI wake after all records are prepared.  It is
 *   called from:
 *     - m3_hud_mode_callback() for records 93/129/130 (photo/live-view state,
 *       photo mode, release mode);
 *     - Z9_hud_ordinary_grade_callback() for record 114 (FINE <-> JPEG NORMAL / RAW).
 *   QS/QR callbacks force size S in photo C120 only (Z89 c120_photo parity).
 *   Playback PN/PM follow Z89's geometry/size-only identity (no live mode or
 *   grade check).
 *
 * Implementation and Z8 comparison notes are in native_c120_live_view.c.
 */
#ifndef Z9_C120_LIVE_VIEW_H
#define Z9_C120_LIVE_VIEW_H
#include <stdint.h>

/* Record 118 (QS size) callback: force S in photo C120, then call original
 * CB_SIZE (Z89 parity; no grade/fallback gate). */
uint32_t Z9_c120_quality_size_callback(uint32_t v, uint64_t rec);

/* Record 120 (QR raw size) callback: force S in photo C120, then call original
 * CB_RSIZE (Z89 parity; no grade/fallback gate). */
uint32_t Z9_c120_raw_size_callback(uint32_t v, uint64_t rec);

/* PN playback NEF size getter: report S only when the original NEF size is L,
 * the object is a C120 NEF-alone frame, and its main size is L. */
uint32_t Z9_c120_pb_nef_size(uint64_t o);

/* PM playback main size getter: report S only when the original main size is L,
 * the object is a C120 NEF-alone frame, and its NEF size is L. */
uint32_t Z9_c120_pb_main_size(uint64_t o);

/* Requeue records 118/120: write current QS/QR source values, set dirty and
 * set QFULL.  Caller wakes once after all records are prepared.  Called from
 * the HUD mode callback for records 93/129/130 (photo/live-view state, photo
 * mode, release mode) and the C120 record 114 handler. */
void Z9_c120_live_view_requeue(void);

#endif /* Z9_C120_LIVE_VIEW_H */
