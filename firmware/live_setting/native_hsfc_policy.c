/*
 * native_hsfc_policy.c - Stock-menu HSFC policy for the RAW capture path.
 *
 * The unit reads stock live state
 * (HSFC grade and G_RAWREC) and compile-time mode capability; it keeps no
 * cache, snapshot or latch.  Each call reflects current stock values.
 *
 * API layers:
 *   stock_raw_codec - G_RAWREC normalization (HE if 4, otherwise HE*)
 *   policy          - supported mode; FINE -> stock_fallback; RAW (original HSFC NORMAL) -> codec
 *   use_stock       - unsupported mode OR policy stock_fallback
 *   target_allowed  - !use_stock AND the mode's allowed image area
 *   effective_area  - deterministic C60/C120 area normalization (header macro)
 *
 * m3_live_read()/m3_live_admit() are configuration readers; policy filtering
 * stays at target_metadata(), retain validation and the query callers.
 */
#include "native_hsfc_policy.h"
#include "native_live_settings.h"

/*
 * Z9_hsfc_stock_raw_codec
 *   Normalize stock G_RAWREC: 1=lossless, 3=HE*, 4=HE.
 *   Reads G_RAWREC directly once; no mode or grade filtering.
 *   Returns: 4 -> Z9_CODEC_HE; 1/3 -> Z9_CODEC_HE_STAR; any other value -> 0
 *   (invalid rawrec; caller must treat it as stock fallback).
 */
uint32_t Z9_hsfc_stock_raw_codec(void)
{
    uint32_t rawrec = Z9_HSFC_RAWREC_VALUE();
    if (!Z9_HSFC_RAWREC_IS_VALID(rawrec))
        return 0u;
    return (rawrec == Z9_CODEC_HE) ? Z9_CODEC_HE : Z9_CODEC_HE_STAR;
}

/*
 * Z9_hsfc_policy_for_mode
 *   Build a policy snapshot for one release mode from current stock state.
 *   mode: Z9_MODE_C15/C30, or C60/C120 when compiled in.
 *   Returns: all-zero policy for an unsupported mode; supported=1 and
 *   stock_fallback=1 for supported FINE (grade 0); supported=1 and
 *   codec=stock_raw_codec for supported RAW (original HSFC NORMAL).  No side effects; no
 *   image-area check (see Z9_hsfc_target_allowed).
 */
#if M3_BACKEND_MODE_CACHE
/* Strong implementation lives in backend resource (TABLE context).  Weak
 * fallback keeps host policy tests linkable and behaves like the applied
 * mode direct word. */
__attribute__((weak)) uint32_t Z9_hsfc_backend_mode_value(void)
{
    return Z9_HSFC_APPLIED_MODE_VALUE();
}
#endif

struct z9_hsfc_policy Z9_hsfc_policy_for_mode(uint32_t mode)
{
    struct z9_hsfc_policy p = {0u, 0u, 0u};
    if (!Z9_HSFC_MODE_SUPPORTED(mode))
        return p;
    p.supported = 1u;
    /* Stock HSFC has only JPG-only and RAW-only options.  RAW custom capture
     * accepts only Z9_OPT_RAW_ONLY (0); JPG-only is stock fallback. */
    if (Z9_SEL_OPTION(Z9_live_condition_selection()) != Z9_OPT_RAW_ONLY) {
        p.stock_fallback = 1u;
        return p;
    }
    /* G_RAWREC must be 4(HE), 3(HE*) or 1(lossless->HE*); others invalid. */
    p.codec = Z9_hsfc_stock_raw_codec();
    if (!p.codec) {
        p.stock_fallback = 1u;
        return p;
    }
    return p;
}

/*
 * Z9_hsfc_should_fallback_to_stock
 *   Decide whether the custom RAW path must yield to stock.
 *   mode: target release mode.
 *   Returns 1 for an unsupported mode or supported FINE (grade 0); 0 for
 *   supported RAW (original HSFC NORMAL).  Area-independent; 0 does not by itself allow an area.
 */
int Z9_hsfc_should_fallback_to_stock(uint32_t mode)
{
    if (!Z9_HSFC_MODE_SUPPORTED(mode))
        return 1;
    if (Z9_SEL_OPTION(Z9_live_condition_selection()) != Z9_OPT_RAW_ONLY)
        return 1;
    return Z9_hsfc_stock_raw_codec() == 0u;
}

/*
 * Z9_hsfc_target_allowed
 *   Check whether mode + image area may enter the custom RAW target path.
 *   mode: target release mode; area: 0=FX, 1=DX.
 *   Returns 1 only when Z9_hsfc_should_fallback_to_stock(mode)==0 and:
 *     C60      -> no raw-area gate (E geometry is normalized to DX later)
 *     C120     -> no raw-area gate (effective area is normalized to FX later)
 *     C15/C30  -> FX or DX
 *   Does not check metadata kind; target_metadata() performs that check first.
 */
int Z9_hsfc_target_allowed(uint32_t mode, uint32_t area)
{
    /* C60 keeps the HSFC FINE/RAW grade gate, but has no M-area gate in Z89
     * HN23: its E is DX by mode, and the effective area is normalized to DX
     * later. */
    if (Z9_hsfc_should_fallback_to_stock(mode))
        return 0;
    if (mode == Z9_MODE_C60)
        return 1u;
    if (mode == Z9_MODE_C120) return 1u; /* raw metadata area is not a reliable gate */
    return area == 0u || area == 1u;
}

/*
 * Z9_hsfc_raw_he_star_selected
 *   Check the stock READY_MARGIN/HE* selection: returns 1 when the current
 *   stock RAW selection resolves to HE* (G_RAWREC HE if 4, otherwise HE*
 *   including the default).  Deliberately mode- and area-independent; it does
 *   not test release mode or image area.
 */
int Z9_hsfc_raw_he_star_selected(void)
{
    return Z9_HSFC_RAW_HE_STAR_SELECTED();
}
