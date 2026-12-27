/*
 * native_hsfc_policy.h - Stock-menu HSFC mode/grade policy interface.
 *
 * Shared by capture, HUD, DCF and C120 live-view modules when the stock HSFC
 * menu is active.  All decisions are derived from read-only stock state
 * (applied release mode, HSFC grade, G_RAWREC) and compile-time mode support;
 * the interface keeps no state of its own.
 *
 * The API is layered:
 *   stock_raw_codec   - G_RAWREC normalization (HE if 4, otherwise HE*)
 *   policy            - support, FINE/stock fallback, RAW-only codec (original HSFC NORMAL)
 *   use_stock         - true for unsupported mode or FINE/stock fallback
 *   target_allowed    - custom target eligibility for a mode + image area
 *   effective_area    - deterministic area normalization for C60/C120
 *
 * target filtering is done by callers using target_metadata()/target_allowed().
 */

#ifndef NATIVE_HSFC_POLICY_H
#define NATIVE_HSFC_POLICY_H
#include <stdint.h>
#include "z9_build_features.h"
#include "z9_definitions.h"
#ifndef Z9_HSFC_FN
#define Z9_HSFC_FN(a,t) ((t)(uintptr_t)(a))
#endif

/* HSFC mode capability.  C15/C30 and C60/C120 are all supported; the former
 * Z9_SUPPORT_C60120 guard is kept commented for trace. */
/* #if Z9_SUPPORT_C60120 */
#define Z9_HSFC_MODE_SUPPORTED(mode) \
    ((mode) == Z9_MODE_C30 || (mode) == Z9_MODE_C15 || \
     (mode) == Z9_MODE_C60 || (mode) == Z9_MODE_C120)
/* #else
#define Z9_HSFC_MODE_SUPPORTED(mode) ((mode) == Z9_MODE_C30 || (mode) == Z9_MODE_C15)
#endif */
/* Policy snapshot for one call: unsupported/FINE/RAW (original HSFC NORMAL) state. */
struct z9_hsfc_policy {
    uint32_t supported;       /* this is an HSFC mode we know about */
    uint32_t stock_fallback;  /* 1: leave the frame to stock (FINE) */
    uint32_t codec;           /* 3=HE*, 4=HE, 0=stock */
};

/* Backend mode cache: while any C-mode frame is retained (TABLE->active),
 * backend applied-mode decisions use the cached G_MODE from the last idle
 * read.  Grade is live (getter every read); a mid-burst grade change may
 * fall back to stock JPG.  GUI/DCF keep using the getter/direct state. */
#ifndef M3_BACKEND_MODE_CACHE
#define M3_BACKEND_MODE_CACHE 1
#endif
/* HSFC grade is read through the native property getter, like V39
 * native_live_settings.c: 0x403e74a8(0x04006F10). */
#define Z9_HSFC_STOCK_VALUE(addr) \
    (*(const volatile uint32_t *)(uintptr_t)(addr))
/* HSFC grade: 0=FINE, 1=RAW (original HSFC NORMAL). */
#define Z9_HSFC_GRADE_VALUE() \
    ((uint32_t (*)(uint32_t))(uintptr_t)Z9_NATIVE_PROP_GET_STUB)(Z9_PROP_HSFC_GRADE)
/* Stock HSFC grade semantics: 1=RAW (original HSFC NORMAL); any other value is treated as
 * FINE/stock fallback.  Single source for selection/policy/use_stock. */
#define Z9_HSFC_GRADE_IS_NORMAL() (Z9_HSFC_GRADE_VALUE() == 1u)
#define Z9_HSFC_GRADE_IS_FINE()   (!Z9_HSFC_GRADE_IS_NORMAL())
/* GUI/menu property reads use the native getter (0x406A3F54), like V39.
 * Backend capture/identity decisions use the direct applied words:
 *   G_MODE  = 0xa03d9d218 (applied release mode; not G_RELMODE/GUI getter)
 *   G_PHOTO = 0xa03f4a838 (applied photo state)
 *   G_RAREA = 0xa03d9d118 (applied image area)
 * G_RAWREC and area use the direct stock words like Z8. */
#define Z9_HSFC_PHOTO_VALUE() \
    ((uint32_t (*)(uint32_t))(uintptr_t)Z9_NATIVE_PROP_GET)(0x1d00u)
#define Z9_HSFC_MODE_VALUE() \
    ((uint32_t (*)(uint32_t))(uintptr_t)Z9_NATIVE_PROP_GET)(0x1c26u)
#define Z9_HSFC_APPLIED_MODE_VALUE() Z9_HSFC_STOCK_VALUE(Z9_APPLIED_MODE_ADDR)
#define Z9_HSFC_APPLIED_PHOTO_VALUE() Z9_HSFC_STOCK_VALUE(Z9_G_PHOTO_ADDR)
/* Z8-compatible direct G_RAWREC: 1=lossless, 3=HE*, 4=HE.  Only 1/3/4
 * are legal; 1 is treated as HE* (same as 3). */
#define Z9_HSFC_RAWREC_VALUE() Z9_HSFC_STOCK_VALUE(Z9_STOCK_RAWREC_ADDR)
#define Z9_HSFC_RAWREC_IS_VALID(v) \
    ((v) == 1u || (v) == 3u || (v) == 4u)
#define Z9_HSFC_AREA_VALUE()  Z9_HSFC_STOCK_VALUE(Z9_G_RAREA_ADDR)

/* Decode packed (codec << 32) | option selections.  Arguments must be
 * side-effect-free reads; macros may evaluate them more than once. */
#define Z9_SEL_CODEC(s)  ((uint32_t)((uint64_t)(s) >> 32))
#define Z9_SEL_OPTION(s) ((uint32_t)(s))
#define Z9_SEL_CODEC_OK(s) \
    (Z9_SEL_CODEC(s) == Z9_CODEC_HE_STAR || \
     Z9_SEL_CODEC(s) == Z9_CODEC_HE)
#define Z9_SEL_HAS_RAW(s) (Z9_SEL_OPTION(s) == Z9_OPT_RAW_ONLY)

/* Normalize stock G_RAWREC: 4 -> HE; 1/3 -> HE*; other values -> 0
 * (invalid selection).  Reads G_RAWREC once; no mode or grade policy. */
uint32_t Z9_hsfc_stock_raw_codec(void);
/* Build a policy snapshot for one release mode: unsupported -> zero;
 * supported FINE -> stock_fallback; supported RAW (original HSFC NORMAL) -> codec.
 * No side effects; no image-area check. */
struct z9_hsfc_policy Z9_hsfc_policy_for_mode(uint32_t mode);
/* 1 when the custom RAW path must yield to stock: unsupported mode,
 * non-RAW_ONLY option, invalid G_RAWREC, or FINE/stock fallback.
 * Area-independent; 0 does not by itself allow an area. */
int Z9_hsfc_should_fallback_to_stock(uint32_t mode);
/* Effective image area: C60 is fixed DX (1), C120 fixed FX (0), others
 * unchanged.  Arguments must be side-effect-free reads at the call sites. */
#define Z9_HSFC_EFFECTIVE_AREA(mode, area) \
    ((mode) == Z9_MODE_C60 ? 1u : ((mode) == Z9_MODE_C120 ? 0u : (uint32_t)(area)))
/* 1 when mode may enter the custom RAW target path:
 * C15/C30/C60/C120 keep the FINE fallback; C60 has no M-area gate (E geometry
 * is normalized to DX later); C120 has no raw-area gate either: its effective
 * area is normalized to FX later (stock M-area can be stale on C120 frames);
 * C15/C30 allow FX/DX.  Does not check metadata kind; callers such as
 * target_metadata() do that. */
int Z9_hsfc_target_allowed(uint32_t mode, uint32_t area);
/* 1 when the current stock RAW selection resolves to HE* for READY_MARGIN
 * reduction.  Independent of release mode and image area. */
int Z9_hsfc_raw_he_star_selected(void);
/* Inline equivalent for production hot paths: grade RAW (original HSFC NORMAL) and G_RAWREC !=
 * HE (4). */
#define Z9_HSFC_RAW_HE_STAR_SELECTED() \
    (Z9_HSFC_GRADE_IS_NORMAL() && \
     (Z9_HSFC_RAWREC_VALUE() == 1u || Z9_HSFC_RAWREC_VALUE() == 3u))
/* Backend MODE-ONLY cache.
 * Fn Recall added HSFC release modes; users may switch mode rapidly (on
 * purpose or accidentally) while retained HSFC frames are still in flight.
 * Freezing applied G_MODE while active keeps partly-finished burst frames on
 * the mode that admitted them instead of judging them against a later mode.
 *   - idle: refresh from applied G_MODE;
 *   - busy (retained C frame active): return cached mode;
 *   - grade, rawrec, photo, area, role/primary are NOT cached here:
 *     grade is read live from the stock getter each time (FINE fallback to
 *     stock JPG is acceptable). */
#if M3_BACKEND_MODE_CACHE
uint32_t Z9_hsfc_backend_mode_value(void);
#define Z9_HSFC_BACKEND_MODE_VALUE() Z9_hsfc_backend_mode_value()
#else
#define Z9_HSFC_BACKEND_MODE_VALUE() Z9_HSFC_APPLIED_MODE_VALUE()
#endif
#define Z9_HSFC_BACKEND_GRADE_VALUE() Z9_HSFC_GRADE_VALUE()
#define Z9_HSFC_BACKEND_RAW_HE_STAR_SELECTED() Z9_HSFC_RAW_HE_STAR_SELECTED()

/* Mode/selection portion of the custom-HSFC gate.  Shared by callers that do
 * not carry a photo-state argument (preview) and by the full photo gate. */
static inline int Z9_hsfc_mode_choice_allowed(uint32_t mode, uint32_t special,
                                              uint64_t choice)
{
    /* Cheap fields first; the fallback call reads a stock property getter. */
    return Z9_SEL_CODEC_OK(choice) &&
           special == 0u &&
           !Z9_hsfc_should_fallback_to_stock(mode);
}

/* 1 when a caller is in an eligible custom-HSFC context: photo mode, no
 * special processing, supported mode with RAW (original HSFC NORMAL) grade (not stock fallback),
 * and a committed HE* or HE selection.  Callers still own option/area/latch
 * checks.  The null out-pointer check stays local to each caller. */
static inline int Z9_hsfc_context_allowed(uint32_t photo, uint32_t mode,
                                          uint32_t special, uint64_t choice)
{
    return photo == Z9_PHOTO_MODE_PHOTO &&
           Z9_hsfc_mode_choice_allowed(mode, special, choice);
}

/* Legacy aliases for original Z9 callers.  New files use the Z9_ names above;
 * old project files are intentionally not renamed. */
#define m3_hsfc_mode_supported(mode) Z9_HSFC_MODE_SUPPORTED(mode)
#define m3_hsfc_grade_value() Z9_HSFC_GRADE_VALUE()
#define m3_hsfc_grade_is_normal() Z9_HSFC_GRADE_IS_NORMAL()
#define m3_hsfc_grade_is_fine() Z9_HSFC_GRADE_IS_FINE()
#define m3_hsfc_rawrec_value() Z9_HSFC_RAWREC_VALUE()
#define m3_hsfc_effective_area(mode, area) Z9_HSFC_EFFECTIVE_AREA(mode, area)
#define m3_sel_codec(s) Z9_SEL_CODEC(s)
#define m3_sel_option(s) Z9_SEL_OPTION(s)
#define m3_sel_codec_ok(s) Z9_SEL_CODEC_OK(s)
#define m3_sel_has_raw(s) Z9_SEL_HAS_RAW(s)
#define m3_hsfc_policy z9_hsfc_policy
#define M3_HSFC_FN(a,t) Z9_HSFC_FN(a,t)

#endif /* NATIVE_HSFC_POLICY_H */
