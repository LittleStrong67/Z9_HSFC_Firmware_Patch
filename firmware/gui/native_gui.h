#ifndef MARK3_NATIVE_GUI_H
#define MARK3_NATIVE_GUI_H

#include <stdint.h>
#include "z9_definitions.h"

/* Shared 32-bit memory helpers for the GUI/new display modules. */
static inline uint32_t r32(const void *p) { return *(const uint32_t *)p; }
static inline void w32(void *p, uint32_t v) { *(uint32_t *)p = v; }

/*
 * native_gui.h - Unified display/GUI publication layer.
 *
 * Z8 reference: the HN8 block in z9precapture/src/z9_precapture.c (the live-view
 * quality indicator and i-menu tile use GUI property records), plus HN10/HN11
 * DCF remaining-count and C120 size records.
 *
 * How the stock GUI works
 *   The GUI property service walks the RAM record table (0x41d records,
 *   stride 0x68).  When a record's source changes it calls the record callback
 *   as cb(value, record).
 *   The callback writes the record value through +0x48 (pointer) or +0x44
 *   (inline), sets the changed byte at +0x58, and returns 1 when the value
 *   changed.  The service then publishes the record to its target property
 *   (+0x5c bit 0) and GUI slot (+0x5c bit 1).  Records are initialised RAM;
 *   augmentation replaces callback pointers, not the table.
 *
 * What the display layer owns here
 *   native_hud_publish.c   records 24/93/112/113/129/130 callbacks, plus
 *                          record 114 (ordinary JPEG grade, C120 always enabled);
 *                          publish helper, bounded GUI queue/wake, and exact
 *                          record pointer hooks.  Original callbacks stay the
 *                          fallback for unrelated records.
 *   native_hud_quality.c   quality-code plan for records 112/113 (star 116 is
 *                          not hooked; its callback helper remains unused).
 *   native_hud_remaining.c record-24 conservative remaining-count plan.
 *   native_buffer_publish.c native buffer-count publication -> remaining refresh.
 *   native_dcf_plan.c      NEF-aware DCF remaining plan (HN10 shape).
 *   native_c120_live_view.c       C120 QS/QR records 118/120 and PN/PM size getters.
 *   native_frame_grade.c   effective JPEG grade snapshot for preview/display.
 *   native_preview_policy.c NEF preview kind policy for RAW-only reuse.
 *
 *   features/gui_display.py installs these pointers (quality/mode/C120/remaining records).
 *   Record 114 (ordinary JPEG grade) is active (C120 is always enabled): its
 *   original callback runs first, then effective file type 113 and C120 size
 *   118/120 are requeued.  Ordinary records 115/117 are not used by the
 *   active build.  Definitions marked "NOT USED by the active build" are kept
 *   only as protocol documentation.
 *
 * Queue protocol (shared by HUD refresh and C120 size requeue)
 *   G_QCOUNT  records queued for the next pass; stock appends while <= 0x7e.
 *   G_QLIST   queued record indexes (127 entries); never grow the array.
 *   G_QFULL   set to 1 when the list overflows; next pass scans every record.
 *   G_SVC_EVENT service event object; bit 2 (value 4) requests a list pass.
 *   The GUI service mutex must be held while modifying the queue; a wake is
 *   posted after the queue is prepared and the lock is released.
 *
 * Address source in this firmware (do not substitute reference values)
 *   record table/queue: z9_definitions.h
 *   Z9_GUI_CB_QCODE/STAR/MODE: gui/native_hud_publish.c original fallbacks
 *   Z9_GUI_CB_SIZE/RSIZE: firmware/core/native_c120_constants.h and gui/native_c120_live_view.c
 *   Z9_GUI_CB_OCODE: active original callback for record 114; reference for 115
 */


 /* Record table / generic record access. */
#define Z9_GUI_REC_TABLE          0xa029646a0ull /* GUI record table base */
#define Z9_GUI_REC_STRIDE         0x68u
#define RECORD(i)             ((uint8_t *)(uintptr_t)(Z9_GUI_REC_TABLE + (uint64_t)(i) * Z9_GUI_REC_STRIDE))

/* Bounded GUI queue and service event. */
#define Z9_GUI_QUEUE_FULL_ADDR   0xa03ff6fd4ull /* GUI queue-full flag */
#define Z9_GUI_QUEUE_COUNT_ADDR  0xa03ff6fd8ull /* GUI queue item count */
#define Z9_GUI_QUEUE_LIST_ADDR   0xa03ff6fdcull /* GUI queue index list */
#define Z9_GUI_SERVICE_EVENT_ADDR 0xa03ff6a30ull /* GUI service event anchor */
#define Z9_NATIVE_EVENT_SET      0x406a3ec4u    /* stock event-set helper */

/*
 * Record / source / target reference (source = GUI property id; record+0x10
 * caches it, and some sources use a 0x500-based alias in the record table).
 *   93  M218C  source Z9_GUI_SRC_M218C (0x218c)         photo/live-view state -> 0x251c mode record
 *   112 QGRADE source Z9_GUI_SRC_QGRADE (0x2119)         effective JPEG grade  -> quality code 0x2503
 *   113 QKIND  source Z9_GUI_SRC_FILETYPE (0x211a)         effective file type   -> quality code 0x2503
 *   114 OGRADE source Z9_GUI_SRC_OGRADE (DS 0x06000605)  ordinary JPEG grade   -> slot 0x86 (C120 only)
 *   115 OTYPE  source Z9_GUI_SRC_OTYPE (DS 0x06000604)  ordinary file type    -> slot 0x86 (reference)
 *   116 QSTAR  source Z9_GUI_SRC_EFFECTIVE_STAR (0x211c)         effective star        -> 0x2504 (not hooked)
 *   117 OSTAR  source Z9_GUI_SRC_OSTAR (DS 0x06000606)  ordinary star         -> slot 0x87 (reference)
 *   118 QSIZE  source 0x0400210e (record+0)     displayed quality size -> 0x2505 slot 0x2e
 *   120 RSIZE  source 0x2117 (record+0)         displayed RAW size     -> 0x2506 slot 0x31
 *   129 MPHOTO source Z9_GUI_SRC_MPHOTO (0x2200)         photo mode             -> 0x251c mode record
 *   130 MREL   source Z9_GUI_SRC_MREL (0x2126)         release mode           -> 0x251c mode record
 *   24  REMAIN source Z9_GUI_SRC_REMAINING_SOURCE (0x2401)         HUD remaining count
 *
 * Mode records 93/129/130 call m3_hud_mode_callback(): queue 112/113/24 and
 * requeue C120 118/120.  Record 114 (C120 FINE -> JPEG NORMAL / RAW) calls
 * Z9_hud_ordinary_grade_callback(): original 0x406a5bd8, then requeue 113 and
 * C120 118/120.  Records 115/117 are not hooked in the active build.
 */
/* Active display records (numbers match the Z8 protocol). */
#define Z9_GUI_REC_REMAINING      24u  /* HUD remaining count */
#define Z9_GUI_REC_M218C          93u  /* source Z9_GUI_SRC_M218C (0x218c) photo/live-view state -> mode record */
#define Z9_GUI_REC_QGRADE         112u /* source Z9_GUI_SRC_QGRADE (0x2119) effective JPEG grade -> quality code */
#define Z9_GUI_REC_QKIND          113u /* source Z9_GUI_SRC_FILETYPE (0x211a) effective file type -> quality code */
#define Z9_GUI_REC_OGRADE         114u /* source Z9_GUI_SRC_OGRADE (DS 0x06000605) ordinary JPEG grade (active) */
#define Z9_GUI_REC_OTYPE          115u /* not used by the active build */
#define Z9_GUI_REC_QSTAR          116u /* source Z9_GUI_SRC_EFFECTIVE_STAR (0x211c); not hooked */
#define Z9_GUI_REC_OSTAR          117u /* not used by the active build */
#define Z9_GUI_REC_QSIZE          118u /* source 0x0400210e (record+0) C120 live-view quality size */
#define Z9_GUI_REC_RSIZE          120u /* source 0x2117 (record+0) C120 live-view raw size */
#define Z9_GUI_REC_MPHOTO         129u /* source Z9_GUI_SRC_MPHOTO (0x2200) photo mode -> mode record */
#define Z9_GUI_REC_MREL           130u /* source Z9_GUI_SRC_MREL (0x2126) release mode -> mode record */

/* Shared native GUI record requeue helper (defined in native_hud_publish.c):
 * write current source, mark dirty, dedup/bounded queue; caller wakes. */
void gui_record_requeue(uint32_t id, uint32_t source);

/* Record state offsets and publication bits. */
#define Z9_GUI_REC_VALUE_PTR_OFF  0x48u /* pointer to 32-bit value */
#define Z9_GUI_REC_VALUE_OFF      0x44u /* inline 32-bit value fallback */
#define Z9_GUI_REC_CHANGED_OFF    0x58u /* callback sets 1 when changed */
#define Z9_GUI_REC_PUBLISH_OFF    0x5cu /* service publish flags */
#define Z9_GUI_REC_PUBLISH_PROP   0x01u /* publish to target property */
#define Z9_GUI_REC_PUBLISH_SLOT   0x02u /* publish to GUI slot */
#define Z9_GUI_REC_SOURCE_OFF     0x10u /* record+0x10 cached source value */
#define Z9_GUI_REC_DIRTY_OFF      0x29u /* record dirty flag */

/* Original stock callbacks (used as fallbacks). */
#define Z9_GUI_CB_QCODE   ((uint32_t (*)(uint32_t, uint64_t))(uintptr_t)0x406a5afcu)
/* Original callback for C120 records 114/115. */
#define Z9_GUI_CB_OCODE   ((uint32_t (*)(uint32_t, uint64_t))(uintptr_t)0x406a5bd8u)
#define Z9_GUI_CB_STAR    ((uint32_t (*)(uint32_t, uint64_t))(uintptr_t)0x406a5cb4u)
#define Z9_GUI_CB_MODE    ((uint32_t (*)(uint32_t, uint64_t))(uintptr_t)0x406a62c8u)
#define Z9_GUI_CB_SIZE    ((uint32_t (*)(uint32_t, uint64_t))(uintptr_t)0x406a5cecu)
#define Z9_GUI_CB_RSIZE   ((uint32_t (*)(uint32_t, uint64_t))(uintptr_t)0x406a5d18u)

/* Stock property getter and event-set helper. */
#define Z9_GUI_PROP_GET   ((uint32_t (*)(uint32_t))(uintptr_t)Z9_NATIVE_PROP_GET)
#define Z9_GUI_EVENT_SET  ((void (*)(uint64_t, uint32_t))(uintptr_t)Z9_NATIVE_EVENT_SET)

/* Bounded GUI queue and service event. */
#define Z9_GUI_QUEUE_LIST_MAX     127u
#define Z9_GUI_SERVICE_PASS_BITS  4u   /* bit 2: pass over the queued list */

#endif /* MARK3_NATIVE_GUI_H */
