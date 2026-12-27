/* Z8 HN10 port: NEF-aware DCF remaining-count plan (Z9 5.31/5.32).
 *
 * Feature policy
 * --------------
 * DCF models RAW-only remaining counts.  DCF has no RAW+JPEG item model, so
 * when policy allows the frame a RAW+JPEG (Fine/Normal) selection is counted
 * as RAW too: the rewritten plan always contains one NEF item (files=1) and
 * an empty second slot.  There is no JPEG item, no JPEG_EST call and no
 * RAW+JPEG DCF branch.  FINE/unsupported modes fall back to the stock JPEG
 * plan through the shared policy gate.
 *
 * Patch hooks and runtime call order
 * ----------------------------------
 *   setting change (QTYPE/RAWREC)
 *     -> stock DCF subscription callback
 *     -> m3_dcf_item_callback(): calls original Z9_DCF_ITEM first, preserves its
 *        result, then ORs Z9_DCF_RECOUNT_FLAG (0x100) when the display policy
 *        allows this frame.  It never calls HUD refresh.
 *     -> DB_REMAIN recompute
 *     -> m3_dcf_plan_expand(): validates the policy and stock global plan
 *        (count=1, files=1, type=JPEG), copies the global plan to stack,
 *        writes the one-NEF plan, then calls original Z9_DCF_EXPAND.
 *        On any policy/plan mismatch it calls original Z9_DCF_EXPAND(plan,out)
 *        unchanged.  The global plan is never modified.
 *
 * Hook sites (5.31 / 5.32):
 *   m3_dcf_item_callback        0x408731cc / 0x40873274  -> DCF_ITEM  0x40872eb8 / 0x40872f60
 *   m3_dcf_plan_expand 0x40867750 / 0x408677f8  -> EXPAND    0x408726e4 / 0x4087278c
 * Subscription: stock 5 + QTYPE + RAWREC (7-ID); installed by
 * features/gui_display.py.
 *
 * NEF estimate is mode-explicit, not order-dependent: C120 always uses its
 * own C120 S payload; C60 always uses DX; C15/C30 take the common FX path
 * first and use DX only for an explicit DX image area; everything else uses
 * FX.  HE/HE* follows the raw selection.  The branches are mutually exclusive
 * by mode.
 */
#include <stdint.h>
#include "native_live_settings.h"
#include "native_dcf_plan.h"
#include "z9_target_vas.h"

#define M3_DCF_PLAN_COPY_EXTRA 0x08u
/* plan+0 count; plan+0x08 files; item type/flags/bytes at +0x10/+0x14/+0x18;
 * second item starts at +0x20. */
#define M3_DCF_PLAN_OFF_COUNT  0x00u
#define M3_DCF_PLAN_OFF_FILES  0x08u
#define M3_DCF_PLAN_OFF_TYPE   0x10u
#define M3_DCF_PLAN_OFF_FLAGS  0x14u
#define M3_DCF_PLAN_OFF_BYTES  0x18u

#define M3_DCF_FN(a,t) ((t)(uintptr_t)(a))
#define M3_DCF_PROP_GET(id) M3_DCF_FN(Z9_NATIVE_PROP_GET, uint32_t (*)(uint32_t))(id)

/* Pure expression helpers are macros, not wrapper functions. */
#define M3_DCF_RD32(p) \
    ((uint32_t)((const uint8_t *)(p))[0] | \
     (uint32_t)((const uint8_t *)(p))[1] << 8 | \
     (uint32_t)((const uint8_t *)(p))[2] << 16 | \
     (uint32_t)((const uint8_t *)(p))[3] << 24)
#define M3_DCF_MODE() \
    M3_DCF_PROP_GET(0x1c26u)
#define M3_DCF_PLAN_RD32(plan, off) \
    M3_DCF_RD32((const void *)(uintptr_t)((plan) + (off)))
#define M3_DCF_RECOUNT_ID(id) \
    ((id) == Z9_DCF_ID_QTYPE || (id) == Z9_DCF_ID_RAWREC)

static inline void dcf_wr32(void *p, uint32_t v)
{
    uint8_t *s = p;

    s[0] = (uint8_t)v;
    s[1] = (uint8_t)(v >> 8);
    s[2] = (uint8_t)(v >> 16);
    s[3] = (uint8_t)(v >> 24);
}

static inline void dcf_wr64(void *p, uint64_t v)
{
    dcf_wr32(p, (uint32_t)v);
    dcf_wr32((uint8_t *)p + 4, (uint32_t)(v >> 32));
}

/* NEF-aware payload: live codec HE/HE*, current area for C15/C30,
 * C60 fixed DX and C120 fixed FX under their respective switches. */
static inline uint32_t Z9_dcf_nef_bytes(uint32_t mode)
{
    int star = Z9_hsfc_raw_he_star_selected();

/* #if Z9_SUPPORT_C60120 */
    if (mode == Z9_MODE_C120)
        return (star ? Z9_C120_HE_STAR_BYTES : Z9_C120_HE_BYTES) + Z9_DCF_NEF_EXTRA;
/* #endif */
    if (mode == Z9_MODE_C60)
        return (star ? M3_HE_STAR_DX_BYTES : M3_HE_DX_BYTES) + Z9_DCF_NEF_EXTRA;
    if (mode == Z9_MODE_C15 || mode == Z9_MODE_C30) {
        /* FX is the common path: only an explicit DX area selects DX payload. */
        if (M3_DCF_RD32((const void *)(uintptr_t)Z9_DCF_G_RAREA) != Z9_IMAGE_AREA_DX)
            return (star ? M3_HE_STAR_BYTES : M3_HE_BYTES) + Z9_DCF_NEF_EXTRA;
        return (star ? M3_HE_STAR_DX_BYTES : M3_HE_DX_BYTES) + Z9_DCF_NEF_EXTRA;
    }
    return (star ? M3_HE_STAR_BYTES : M3_HE_BYTES) + Z9_DCF_NEF_EXTRA;
}

/* Return 1 when the DCF remaining count for this mode is NEF-aware:
 * photo, not special, and not falling back to stock (FINE/unsupported).
 * Both DCF call sites (item callback and plan expander) supply the current
 * G_RELMODE.  The policy is RAW-only. */
static inline int Z9_dcf_nef_count_active(uint32_t mode)
{
    return M3_DCF_PROP_GET(0x1d00u) == Z9_PHOTO_MODE_PHOTO &&
           M3_DCF_PROP_GET(Z9_PROP_HSFC_SPECIAL) == 0u &&
           !Z9_hsfc_should_fallback_to_stock(mode);
}

/* Hook native DCF_ITEM: preserve its result and OR the recount flag for
 * QTYPE/RAWREC when the NEF-aware display is active. */
__attribute__((used)) uint32_t m3_dcf_item_callback(uint64_t id, uint64_t value, uint32_t n)
{
    uint32_t r = M3_DCF_FN(Z9_DCF_ITEM, uint32_t (*)(uint64_t, uint64_t, uint32_t))(id, value, n);
    if (n == 1u && id != 0u) {
        uint32_t idv = M3_DCF_RD32((const void *)(uintptr_t)id);
        uint32_t mode = M3_DCF_MODE();
        int active = Z9_dcf_nef_count_active(mode);
        if (M3_DCF_RECOUNT_ID(idv) && (mode == Z9_MODE_C60 || mode == Z9_MODE_C120)) {
            
        }
        if (M3_DCF_RECOUNT_ID(idv) && active)
            r |= Z9_DCF_RECOUNT_FLAG;
    }
    /* Do not call HUD refresh here; the stock menu's native refresh does it. */
    return r;
}

/* Return 1 when the stock plan may be rewritten as a NEF-aware plan:
 * it is the stock global one-JPEG plan and the current G_RELMODE policy makes
 * the NEF-aware DCF count active. */
static inline int Z9_dcf_nef_plan_rewritable(uint64_t plan, uint32_t mode)
{
    return plan == Z9_DCF_PLAN_GLOBAL &&
           M3_DCF_PLAN_RD32(plan, M3_DCF_PLAN_OFF_COUNT) == 1u &&
           M3_DCF_PLAN_RD32(plan, M3_DCF_PLAN_OFF_FILES) == 1u &&
           M3_DCF_PLAN_RD32(plan, M3_DCF_PLAN_OFF_TYPE) == Z9_DCF_F_TYPE_JPEG &&
           Z9_dcf_nef_count_active(mode);
}

/* Write the first item as NEF.  Keep the second item exactly as copied from
 * the stock plan, matching Z8 HN10's RAW-only branch (it does not clear or
 * rewrite item 2). */
static inline void Z9_dcf_write_plan(uint8_t *p, uint64_t nef_bytes)
{
    dcf_wr32(p + M3_DCF_PLAN_OFF_FILES, 1u);
    dcf_wr32(p + M3_DCF_PLAN_OFF_TYPE, Z9_DCF_F_TYPE_NEF);
    dcf_wr32(p + M3_DCF_PLAN_OFF_FLAGS, 0u);
    dcf_wr64(p + M3_DCF_PLAN_OFF_BYTES, nef_bytes);
}

/* Hook target: the BL to EXPAND inside DB_REMAIN (x0=plan, x1=out list). */
__attribute__((used)) void m3_dcf_plan_expand(uint64_t plan, uint64_t out)
{
    uint8_t plan_copy[Z9_DCF_ITEM_BYTES + M3_DCF_PLAN_COPY_EXTRA] __attribute__((aligned(16)));
    uint32_t mode = M3_DCF_MODE();
    const uint8_t *src;
    uint8_t *dst;
    unsigned n;


    if (!Z9_dcf_nef_plan_rewritable(plan, mode)) {
        M3_DCF_FN(Z9_DCF_EXPAND, void (*)(uint64_t, uint64_t))(plan, out);
        return;
    }

    src = (const uint8_t *)(uintptr_t)plan;
    dst = plan_copy;
    n = sizeof plan_copy;
    while (n--)
        *dst++ = *src++;
    {
        uint32_t nef = Z9_dcf_nef_bytes(mode);
        Z9_dcf_write_plan(plan_copy, nef);
    }
    M3_DCF_FN(Z9_DCF_EXPAND, void (*)(uint64_t, uint64_t))((uint64_t)(uintptr_t)plan_copy, out);
}
