/*
 * native_codec_live.c - Native codec/Tenc/E-size bridge for HSFC RAW capture.
 *
 * Namespaces are deliberately distinct:
 *   menu option enum (0/2/4/8/10), native codec class (3=HE*, 4=HE),
 *   MakerNote codec codes and the native processing-profile selector.
 *
 * Selection is resolved per frame by mode_selected_codec() from the stock
 * HSFC policy (release mode, grade and G_RAWREC).
 * Tenc raises the native budget 2->4 only for an enabled HE* arm.
 * E_size maps the stock request to the selected HE* / HE request.
 * C60/C120 carry their own selector/area/request rules; C60/C120 support is
 * always enabled, with the former Z9_SUPPORT_C60120 guards commented for trace.
 *
 * Phase/call graph for HSFC C15/C30/C60/C120:
 *   Phase 1 - pre-capture cache, before the shutter (per encoded frame):
 *     stock Tenc init -> m3_codec_tenc_config()
 *       -> mode_selected_codec / info_scope / tenc_commit_budget()
 *     stock E factory -> m3_codec_E_alloc()
 *       -> normal_e request mapping -> original factory
 *     stock E_SIZE sites -> m3_codec_E_size()
 *       -> same selected codec / request mapping
 *   Phase 2 - post-shutter image generation (drain then save):
 *     stock Tdec selector -> m3_codec_decoder_selector()
 *       -> packet-capacity decoder fallback.
 *     Tdec release -> m3_probe_retain() in native_he_backend.c; then
 *     JPEG compose -> m3_probe_compose(); writer -> m3_probe_write().
 *   Tenc/E_alloc/E_size are phase 1; decoder/retain/compose/write are phase 2.
 *   Geometry helpers are shared by both phases and are not a phase marker.
 */
#include "native_codec_geometry.h"
#include "native_hsfc_policy.h"
#include "native_c120_constants.h"
#include "z9_debug.h"
#ifndef FN
#define FN(a, t) ((t)(uintptr_t)(a))
#endif
typedef uint32_t u32;
typedef uint64_t u64;
/* rd32 - read one 32-bit word from a fixed stock address. */
static u32 rd32(u64 a) { return *(const u32 *)(uintptr_t)a; }
/* rd64 - read one 64-bit word from a fixed stock address. */
static u64 rd64(u64 a) { return *(const u64 *)(uintptr_t)a; }

/* Native request/Info layout. */
#define M3_REQ_BUDGET_ADDR   0xa03d4ae10ull /* G_REQ+0xb8: Z9_REQ_BUDGET_HE=2, Z9_REQ_BUDGET_HE_STAR=4 */
#define M3_CTX_KIND_OFF      0x10u
#define M3_CTX_INFO_OFF      0x9e0u
#define M3_INFO_RELEASE_OFF  0x48u
#define M3_INFO_AREA_OFF     0x398u
#define M3_INFO_SELECTOR_OFF 0x8u
#define M3_TENC_KIND         11u
#define M3_HSFC_POOL         0x39u

/* Tenc selector values used by the stock HSFC arms. */
#define M3_SELECTOR_FX       0u
#define M3_SELECTOR_DX       4u

/* C60 uses its own base DX request; C15/C30 use the common HE request. */
/* #if Z9_SUPPORT_C60120 */
#define Z9_IS_C60_DX_REQUEST(mode, size) \
    (m3_codec_c60(mode) && (size) == M3_HE_DX_REQUEST)
/* #else
#define Z9_IS_C60_DX_REQUEST(mode, size) 0
#endif */

/*
 * mode_selected_codec - resolve the target codec for one frame release mode
 * from stock HSFC policy (grade and G_RAWREC).
 * mode: release mode (C15/C30/C60/C120).
 * Returns 3=HE*, 4=HE; 0 for FINE/stock fallback or an unsupported mode.
 * Per-mode selector/area/release gates remain at the callers.
 */
static u32 mode_selected_codec(u32 mode){
    /* Seed/refresh the backend mode cache before retain can activate it. */
    (void)Z9_HSFC_BACKEND_MODE_VALUE();
    struct m3_hsfc_policy pol = Z9_hsfc_policy_for_mode(mode);
    return pol.stock_fallback ? 0u : pol.codec;
}



/*
 * dx_release_selected - confirm the applied DX release identity for C15/C30
 * and C60 (C60 is fixed DX) using backend applied state only.
 * mode is the frame/request mode (ImageInfo+0x48 or E_SIZE mode), not a
 * GUI getter read.  Checks applied photo==1 and mode == G_MODE applied latch,
 * then:
 *   C15/C30 -> applied G_RAREA must be DX;
 *   C60     -> accepted as DX without an area check;
 *   C120/other -> 0.
 * Returns 1 when valid, 0 otherwise.  C120 has no extra identity function.
 */
static int dx_release_selected(u32 mode)
{
    u32 photo = Z9_HSFC_APPLIED_PHOTO_VALUE();
    if (photo != 1u || mode != Z9_HSFC_BACKEND_MODE_VALUE())
        return 0;
    /* C15/C30 first. */
    if (m3_codec_mode(mode))
        return Z9_HSFC_AREA_VALUE() == Z9_IMAGE_AREA_DX;
/* #if Z9_SUPPORT_C60120 */
    /* C60 is always DX (no current C60 caller after the C60 relaxations). */
    if (m3_codec_c60(mode))
        return 1;
/* #endif */
    return 0;
}


/*
 * info_scope - whether an ImageInfo is in the stock HSFC codec scope.
 * info: stock ImageInfo (kind at +0, release mode at +0x48, area at +0x398).
 * Requires kind==3.  C15/C30: FX accepted, DX needs dx_release_selected();
 * C60: dx_release_selected(); C120: FX only (no photo/applied identity).
 * Returns 1/0; selector and Tenc budget are checked separately.
 */
static int info_scope(u64 info)
{
    if (!info || rd32(info) != 3)
        return 0;
    /* Original410695EC/F0 consumes ImageInfo48 as release and398 as area.
     * Word8 is opaque here, not area. Actual DX info is398=1/48=6/8=4;
     * original410537EC allocation still uses raw release6, not profile5. */
    u32 area = rd32(info + M3_INFO_AREA_OFF);
    u32 mode = rd32(info + M3_INFO_RELEASE_OFF);
    /* C15/C30: FX, or DX with the applied release identity. */
    if (m3_codec_mode(mode)) {
        if (!area)
            return 1;
        return area == 1 && dx_release_selected(mode);
    }
/* #if Z9_SUPPORT_C60120 */
    /* C60: Z89 HN23 has no photo/release identity gate here.  Selector and
     * kind are checked by the caller; E geometry/crop are checked later. */
    if (m3_codec_c60(mode))
        return 1;
    /* C120: FX only (checked by Tenc selector/area); no photo/applied
     * identity function, matching Z89. */
    if (m3_codec_c120(mode))
        return 1;
/* #endif */
    return 0;
}

/*
 * tenc_commit_budget - commit the HE* decision to the stock Tenc budget
 * selector (G_REQ+0xb8) after the Tenc gate has accepted the frame.
 * Only the HE target (budget 2) is raised to HE* (budget 4); others stay as-is.
 */
static void tenc_commit_budget(u64 info, u32 md, volatile u32 *budget)
{
    (void)info;
    (void)md;
    if (*budget == Z9_REQ_BUDGET_HE)
        *budget = Z9_REQ_BUDGET_HE_STAR;
}

/*
 * m3_codec_tenc_config - Phase 1 (pre-capture cache) Tenc config hook at both
 * stock Tenc initializers.
 * Calls the original 0x40e91c38 first so request/budget/selector are stock.
 * Only for ctx kind==11, resolves the target codec via mode_selected_codec()
 * and applies the per-mode gate:
 *   C15/C30/C60: selector FX(0)/DX(4) plus info_scope(info);
 *   C120: selector 7, FX area and stock base request (no photo/applied identity).
 * Accepted frames call tenc_commit_budget(); all others leave budget stock.
 * A HE* target is required.
 */
void m3_codec_tenc_config(u64 ctx)
{
    FN(0x40e91c38, void (*)(u64))(ctx);
    volatile u32 *budget = (volatile u32 *)(uintptr_t)M3_REQ_BUDGET_ADDR;
    if (!ctx || rd32(ctx + M3_CTX_KIND_OFF) != M3_TENC_KIND)
        return;

    u64 info = rd64(ctx + M3_CTX_INFO_OFF);
    u32 md = info ? rd32(info + M3_INFO_RELEASE_OFF) : 0u;
    u32 codec = mode_selected_codec(md);
    if (codec != 3u) {
        return;
    }

    /* C15/C30 and C60: selector FX/DX plus their common HSFC scope. */
    if (info && (m3_codec_mode(md) || m3_codec_c60(md))) {
        u32 selector = rd32(info + M3_INFO_SELECTOR_OFF);
        if (selector != M3_SELECTOR_FX && selector != M3_SELECTOR_DX) {
            
            return;
        }
        if (!info_scope(info)) {
            
            return;
        }
        tenc_commit_budget(info, md, budget);
        return;
    }

/* #if Z9_SUPPORT_C60120 */
    /* C120 last: exact selector 7, FX area 0, stock base E request. */
    if (info && m3_codec_c120(md)) {
        /* Z89 Tenc arm requires the HSFC ImageInfo kind (3) as well. */
        u32 kind = rd32(info);
        u32 selector = rd32(info + M3_INFO_SELECTOR_OFF);
        /* The C120 info-area word (Z89 0x388) is not a reliable gate: the
         * effective area is FX, and E_alloc/retain derive it from the mode.
         * Keep only the selector/kind/base identity needed for the C120 arm. */
        if (kind != 3) {
            
            return;
        }
        u32 base = FN(0x41053880, u32 (*)(u32, u32))(1, Z9_MODE_C120);
        int base_ok = (base == Z9_C120_HE_REQUEST || base == Z9_C120_HE_REQUEST_NEW);
        if (!(selector == Z9_TENC_SELECTOR && base_ok)) {
            
            return;
        }
        tenc_commit_budget(info, md, budget);
        return;
    }
/* #endif */
}


/*
 * m3_codec_E_alloc - Phase 1 (pre-capture cache) E allocation hook at the
 * stock factory 0x4104cd70. Called by the stock E allocation path before the
 * encoder writes a frame.
 * frame/pool/size are the stock allocation request; info is its ImageInfo.
 * Allocates through the original factory and returns its E pointer.
 * hsfc_scope = pool==0x39 && info_scope(info) (C120 checks info mode directly).
 * The normal path maps the stock request to the selected HE/HE* request for a
 * HE* target, RAW kind and budget==4.
 */
u64 m3_codec_E_alloc(u32 frame, u32 pool, u32 size, u64 info)
{
    
    /* C120 E_alloc follows Z89's pool/budget/request gate: do not re-check
     * info kind here.  Tenc already required kind3 to set budget4. */
    int hsfc_scope = pool == M3_HSFC_POOL &&
        ((info && m3_codec_c120(rd32(info + M3_INFO_RELEASE_OFF))) ||
         info_scope(info));
    u32 codec = 0;
    if (hsfc_scope) {
        u32 area = rd32(info + M3_INFO_AREA_OFF);
        u32 mode = rd32(info + M3_INFO_RELEASE_OFF);
        codec = mode_selected_codec(mode);
        if (!codec)
            return FN(0x4104cd70, u64 (*)(u32, u32, u32))(frame, pool, size);

        /* budget==4 only gates HE* enlargement.  HE targets legitimately keep
         * budget selector 2; their DX geometry mapping (especially C15/C30 DX
         * HE) must still run.  The helper keeps E_size/E_alloc rules together. */
        int he_star_ready =
            *(const volatile u32 *)(uintptr_t)M3_REQ_BUDGET_ADDR ==
            Z9_REQ_BUDGET_HE_STAR;
        size = m3_codec_normal_e_request(mode, area, size, codec, he_star_ready);
    }
    return FN(0x4104cd70, u64 (*)(u32, u32, u32))(frame, pool, size);
}

/*
 * m3_codec_E_size - Phase 1 (pre-capture cache / pool availability) E-size
 * accounting hook (does not allocate E). Called by stock E_SIZE sites used for
 * Tenc accounting and pool39 free-frame availability; no frame slot is built here.
 * kind: capture kind (1=RAW); mode: release mode.
 * original: stock E_SIZE(0x41053880, kind, mode) request.
 * Only RAW requests with a custom target codec are remapped; otherwise the
 * stock original is returned.  C15/C30: DX identity maps shared M3_HE_REQUEST
 * to DX HE/HE*; FX HE* maps to M3_HE_STAR_REQUEST.  C60 (fixed DX): E_size
 * maps HE* without budget; E_alloc requires Z89 budget selector 4 for the
 * C60 HE* enlargement.  C120 (fixed FX): HE* requires the same budget 4.
 * E_alloc uses the matching HE* / HE request from the selected codec.
 */
u32 m3_codec_E_size(u32 kind, u32 mode)
{
    
    u32 original = FN(0x41053880, u32 (*)(u32, u32))(kind, mode);
    u32 codec = mode_selected_codec(mode);
    int star = codec == 3;

    /* Only RAW requests with a custom target codec can be remapped. */
    if (!codec || kind != 1)
        return original;


    if (m3_codec_mode(mode)) {
        /* C15/C30 DX: stock gives the shared HE request; map it to the DX
         * request only when the DX identity is selected. */
        if (original == M3_HE_REQUEST && dx_release_selected(mode))
            return star ? M3_HE_STAR_DX_REQUEST : M3_HE_DX_REQUEST;

        /* C15/C30 FX: HE* target -> FX HE* request. */
        if (star && original == M3_HE_REQUEST)
            return M3_HE_STAR_REQUEST;
        return original;
    }

/* #if Z9_SUPPORT_C60120 */
    /* C60: fixed DX; Z89 HN23 maps the C60 HE request without a separate
     * photo/release identity gate. */
    if (m3_codec_c60(mode)) {
        u32 result = (star && original == M3_HE_DX_REQUEST)
                         ? Z9_C60_HE_STAR_REQUEST : original;
        return result;
    }

    /* C120: fixed FX.  Accept both the Z9 no-record request and the
     * Z8/Z89-style +0x200 record request; map to the matching HE* request. */
    if (m3_codec_c120(mode)) {
        if (star) {
            if (original == Z9_C120_HE_REQUEST)
                return Z9_C120_HE_STAR_REQUEST;
            if (original == Z9_C120_HE_REQUEST_NEW)
                return Z9_C120_HE_STAR_REQUEST_NEW;
        }
        return original;
    }
/* #endif */

    return original;
}


/*
 * m3_codec_decoder_selector - Phase 2 (post-shutter Tdec, before retain)
 * selector hook; returns 2=HE or 4=HE*.
 * r: Tdec R pointer; E=r+0x748 and its allocation descriptor a=E+8.
 * Missing descriptor -> stock selector 2.  The former E-latch/auto-codec
 * override was removed; m3_codec_decoder() uses the packet descriptor and
 * returns 4 only when type/format/geometry, base/data offset and remaining
 * capacity prove HE*; otherwise it returns the safe HE selector 2.
 */
u32 m3_codec_decoder_selector(u64 r)
{
    
    u64 e = r ? rd64(r + 0x748) : 0;
    u64 a = e ? rd64(e + 8) : 0;
    if (!a)
        return 2;
    return m3_codec_decoder(rd32(e + 0x30), rd32(e + 0x34),
                            rd32(e + 0x38), rd64(a), rd64(e + 0x40),
                            rd32(a + 8), 1);
}
