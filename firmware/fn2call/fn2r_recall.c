/*
 * fn2r_recall.c - minimal Fn2/Fn1 recall release-mode extension.
 *
 * Scope: only the stock "Recall shooting functions" release target page
 * (CH / CL / S + C15 / C30 / C60 / C120).  No VR/anti-shake, no custom HSFC
 * menu, no runtime heap and no audio dependency.
 *
 * The private release override is carried in the existing 32-bit recall mask:
 *   bits 0..11   original checkbox bits (untouched)
 *   bits 12..14  remembered HSFC choice (last_hsfc) used when the active mode is
 *                native: 0 none, 1 C15, 2 C30, 3 C60, 7 C120.  Values 4..6 are
 *                legacy v39 VR encodings and are ignored on decode (last=0).
 *                Active HSFC masks encrypt bits12..14 as zero, so v39 C15/C30
 *                active override bits stay readable; native-with-last masks
 *                use the legacy VR bit positions and are 0.6-only.
 *   bits 15..17  active release override (0 native, 1 C15, 2 C30, 3 C60, 4 C120)
 *                This keeps v39 release bits: v39 C15=1/C30=2 at bits15..16
 *                decode identically here even when v39 VR bits are set.
 *                v39 reserved bit17 is our C120=4.
 *   bits 18..31  TAG 0xB054
 * Legacy masks keep their native meaning.
 */
#include "fn2r_recall.h"
#include "fn2r_quick_values.h"
#include <stddef.h>
#include <stdint.h>

#define FN(a, t) ((t)(uintptr_t)(a))
#define u16(p) ((uint32_t)(p)[0] | ((uint32_t)(p)[1] << 8))

extern uint32_t fn2r_original_get(uint32_t id, uint32_t *out);

#define FN2R_TAG            0xb0540000u
#define FN2R_TAG_MASK       0xfffc0000u
#define FN2R_NATIVE_BITS    0x00000fffu
#define FN2R_OVERRIDE_SHIFT 15u
#define FN2R_LAST_SHIFT     12u
#define FN2R_LAST_MASK      0x00007000u  /* last HSFC Cxx; raw4..6 are legacy v39 VR */

#define FN2R_MASK_NORMAL    0x060014d7u
#define FN2R_MASK_HOLD      0x06007929u
#define FN2R_TARGET_NORMAL  0x06001792u
#define FN2R_TARGET_HOLD    0x0600793du

#define FN2R_RELEASE_CONTEXT 0xa02909d90ull
#if defined(Z9_FW_531)
#define FN2R_SAVE_BATCH 0x410e43a8u
#else
#define FN2R_SAVE_BATCH 0x410e43a0u
#endif
#define FN2R_PARENT_CONTEXT  0xa02909790ull

#define FN2R_UI_HSFC 0x7ea0u
#define FN2R_UI_C15  0x7ea1u
#define FN2R_UI_C30  0x7ea2u
#define FN2R_UI_C60  0x7ea3u
#define FN2R_UI_C120 0x7ea4u
/* v39 uses stock labels 0x95e/0x753 for C15/C30.  C60/C120 need authored
 * labels, but must NOT reuse the row UI IDs as label IDs. */
#define FN2R_LABEL_C15  0x95eu
#define FN2R_LABEL_C30  0x753u
/* Authored labels live in the v39 new-label ranges, NOT in the UI ID space
 * (v39 UI IDs are 0x7EA0..).  v39 uses 0xC84/0xC85, debug uses 0xC86..0xC9A,
 * and v39's custom HSFC menu uses 0xC9C..0xC9F.  0xC9B is left to stock (not
 * intercepted); 0xCA0 is the next authored slot above the v39 new-label range.
 * The current stock menu does not use any of these IDs. */
#define FN2R_LABEL_C60  0xc9cu
#define FN2R_LABEL_C120 0xc9du
#define FN2R_LABEL_HSFC 0xc9eu
/* Trailing/return value labels for the flat release rows.  The S-row donor
 * carries 0x166c (S icon); Cxx rows must return fps text, not single-shot. */
#define FN2R_LABEL_C15_FPS_VALUE  0xc9fu
#define FN2R_LABEL_C30_FPS_VALUE  0xc84u
#define FN2R_LABEL_C60_FPS_VALUE  0xc85u
#define FN2R_LABEL_C120_FPS_VALUE 0xca0u
#define FN2R_PARENT_RELEASE_UI 0x342fu

struct fn2r_menu_event {
    void *context;
    uint32_t event;
    uint32_t target;
    uint16_t control;
    uint8_t reserved[6];
};

static uint32_t last_hsfc_to_raw(uint32_t last)
{
    switch (last) {
    case FN2R_RELEASE_C15:  return 1u;
    case FN2R_RELEASE_C30:  return 2u;
    case FN2R_RELEASE_C60:  return 3u;
    case FN2R_RELEASE_C120: return 7u;
    default:                return 0u;
    }
}

static uint32_t last_hsfc_from_raw(uint32_t raw)
{
    switch (raw) {
    case 1u: return FN2R_RELEASE_C15;
    case 2u: return FN2R_RELEASE_C30;
    case 3u: return FN2R_RELEASE_C60;
    case 7u: return FN2R_RELEASE_C120;
    default: return FN2R_RELEASE_NATIVE; /* 0 and legacy v39 VR 4..6 */
    }
}

int fn2r_fields_decode(uint32_t word, struct fn2r_fields *out)
{
    if (!out)
        return 0;
    uint32_t upper = word & ~FN2R_NATIVE_BITS;
    if ((word & FN2R_TAG_MASK) != FN2R_TAG) {
        /* Initialized native mask (upper zero) and all-ones hold/default
         * masks are legacy values: no private override. */
        if (upper != 0u && upper != ~FN2R_NATIVE_BITS)
            return 0;
        out->native_mask = word & FN2R_NATIVE_BITS;
        out->release_override = FN2R_RELEASE_NATIVE;
        out->last_hsfc = FN2R_RELEASE_NATIVE;
        return 1;
    }
    out->native_mask = word & FN2R_NATIVE_BITS;
    out->release_override = (word >> FN2R_OVERRIDE_SHIFT) & 7u;
    out->last_hsfc = last_hsfc_from_raw((word & FN2R_LAST_MASK) >> FN2R_LAST_SHIFT);
    if (out->release_override > FN2R_RELEASE_C120)
        return 0;
    return 1;
}

int fn2r_fields_encode(uint32_t source, const struct fn2r_fields *target, uint32_t *out)
{
    struct fn2r_fields prior;
    uint32_t last_raw;
    if (!out || !target)
        return 0;
    if (target->release_override > FN2R_RELEASE_C120 ||
        target->last_hsfc > FN2R_RELEASE_C120)
        return 0;
    if (!fn2r_fields_decode(source, &prior))
        return 0;
    (void)prior;
    /* Active C15/C30 masks keep bits12..14 zero for v39 compatibility.  When
     * the active mode is native, bits12..14 remember the last HSFC choice so
     * the HSFC row can keep showing it across mode switches / reboot. */
    last_raw = target->release_override == FN2R_RELEASE_NATIVE
                   ? last_hsfc_to_raw(target->last_hsfc)
                   : 0u;
    *out = FN2R_TAG | (source & FN2R_NATIVE_BITS) |
           (target->release_override << FN2R_OVERRIDE_SHIFT) |
           (last_raw << FN2R_LAST_SHIFT);
    return 1;
}

static int raw(uint32_t id, uint32_t *out)
{
    return (fn2r_original_get(id, out) & 1u) != 0u;
}

static uint32_t column(void)
{
    uint32_t id = FN(0x4050d134, uint32_t (*)(uint32_t))(0);
    if (id == FN2R_MASK_HOLD)
        return 1u;
    if (id == FN2R_MASK_NORMAL)
        return 0u;
    return 2u;
}

static uint32_t mask_id(unsigned c)
{
    return c ? FN2R_MASK_HOLD : FN2R_MASK_NORMAL;
}

static uint32_t target_id(unsigned c)
{
    return c ? FN2R_TARGET_HOLD : FN2R_TARGET_NORMAL;
}

static int fields(unsigned c, uint32_t *word, struct fn2r_fields *f)
{
    if (c > 1u || !raw(mask_id(c), word))
        return 0;
    return fn2r_fields_decode(*word, f);
}

static uint32_t row_of(const void *ctx)
{
    const uint8_t *p = (const uint8_t *)ctx;
    return u16(p + 0x32) + u16(p + 0x58);
}

static int commit_fields(unsigned c, uint32_t word, const struct fn2r_fields *f)
{
    uint32_t next = 0, after = 0;
    struct fn2r_fields prior;
    if (c > 1u || !fn2r_fields_encode(word, f, &next))
        return 0;
    if (!FN(0x403e74ac, uint32_t (*)(uint32_t, uint32_t))(mask_id(c), next))
        return 0;
    if (!raw(mask_id(c), &after) || after != next)
        return 0;
    /* The native release target subscribers cache the last published value.
     * If only the mask/getter view changes, their stale target can survive and
     * the next native speed/target path sees a mixed state.  Mirror the
     * validated recall commit: notify the target property after an override
     * transition. */
    if (fn2r_fields_decode(word, &prior) &&
        prior.release_override != f->release_override) {
        uint32_t id = target_id(c);
        FN(0x40ec85c4, void (*)(uint32_t, const uint32_t *, uint32_t))(1u, &id, 0u);
    }
    return 1;
}

/* Stock release-target getter is wrapped by fn2r_getter_hook (see the asm
 * trampoline).  Only the two recall release target IDs are overlaid. */
uint32_t fn2r_getter_post(uint32_t id, uint32_t *out, uint32_t status)
{
    if (!(status & 1u) || !out)
        return status;
    if (id != FN2R_TARGET_NORMAL && id != FN2R_TARGET_HOLD)
        return status;
    unsigned c = id == FN2R_TARGET_HOLD;
    uint32_t word = 0;
    struct fn2r_fields f;
    if (!raw(mask_id(c), &word) || !fn2r_fields_decode(word, &f))
        return status;
    if (f.release_override != FN2R_RELEASE_NATIVE)
        *out = 2u; /* native CH2 is the admission target; Quick supplies Cxx */
    return status;
}

static void set_parent_value(void *ctx, uint32_t ui, uint32_t label);
static void fn2r_clear_row_value(void *ctx, uint32_t ui);
void fn2r_hsfc_update_row(void *ctx);
void fn2r_parent_values(void *ctx);

static uint32_t override_label(uint32_t ov)
{
    switch (ov) {
    case FN2R_RELEASE_C15:
        return FN2R_LABEL_C15;
    case FN2R_RELEASE_C30:
        return FN2R_LABEL_C30;
    case FN2R_RELEASE_C60:
        return FN2R_LABEL_C60;
    case FN2R_RELEASE_C120:
        return FN2R_LABEL_C120;
    default:
        return 0u;
    }
}

void fn2r_release_refresh(void *ctx)
{
    FN(0x40531aa4, void (*)(void *))(ctx);
    if (ctx != (void *)(uintptr_t)FN2R_RELEASE_CONTEXT)
        return;
    uint32_t word = 0, native = 0;
    struct fn2r_fields f;
    unsigned c = column();
    if (!fields(c, &word, &f))
        return;
#ifdef FN2R_FLAT
    uint32_t ids[7] = {0x3430u, 0x3435u, 0x343eu,
                       FN2R_UI_C15, FN2R_UI_C30, FN2R_UI_C60, FN2R_UI_C120};
    uint32_t selected = 0;
    if (f.release_override != FN2R_RELEASE_NATIVE)
        selected = f.release_override + 2u;
    else if (raw(target_id(c), &native) && native <= 2u)
        selected = 2u - native;
    for (unsigned i = 0; i < 7u; i++)
        FN(0x403b05d0, void (*)(void *, uint32_t, uint32_t))(ctx, ids[i], i == selected);
    /* Do not call fn2r_hsfc_update_row() during the Release page refresh:
     * its parent-row value setter (0x40503de8/0x403f1400) is not valid on
     * the fresh release page and can prevent the page from opening.  The
     * HSFC row uses its authored label 0xC9E; parent summary is
     * updated separately by fn2r_parent_refresh/values. */
    if (FN(0x403ae600, uint32_t (*)(void))() != 1u)
        FN(0x403b0560, void (*)(void *, uint32_t))(ctx, ids[selected]);
#else
    uint32_t ids[4] = {0x3430u, 0x3435u, 0x343eu, FN2R_UI_HSFC};
    uint32_t selected = 0;
    if (f.release_override != FN2R_RELEASE_NATIVE)
        selected = 3u;
    else if (raw(target_id(c), &native) && native <= 2u)
        selected = 2u - native;
    for (unsigned i = 0; i < 4u; i++)
        FN(0x403b05d0, void (*)(void *, uint32_t, uint32_t))(ctx, ids[i], i == selected);
    /* HSFC parent row summary: selected Cxx, or "HSFC" when native. */
    fn2r_hsfc_update_row(ctx);
    if (FN(0x403ae600, uint32_t (*)(void))() != 1u)
        FN(0x403b0560, void (*)(void *, uint32_t))(ctx, ids[selected]);
#endif
}

void fn2r_release_submit(struct fn2r_menu_event *e)
{
    if (!e || e->context != (void *)(uintptr_t)FN2R_RELEASE_CONTEXT)
        return;
    uint32_t old = e->target;
    e->target = 0x6b8u;
    if (old != 0x6b9u || (e->event != 0x298u && e->event != 0x29du && e->event != 0x2c0u))
        return;
    unsigned c = column();
    uint32_t i = row_of(e->context);
    uint32_t word = 0;
    struct fn2r_fields f;
    if (!fields(c, &word, &f))
        return;
    uint32_t old_override = f.release_override;
    uint32_t old_last = f.last_hsfc;
#ifdef FN2R_FLAT
    if (i >= 7u)
        return;
    if (i >= 3u) {
        f.release_override = i - 2u;
        f.last_hsfc = FN2R_RELEASE_NATIVE;
        if (!commit_fields(c, word, &f))
            return;
        e->target = 0x6b9u;
        return;
    }
#else
    if (i >= 3u)
        return;
#endif
    f.release_override = FN2R_RELEASE_NATIVE;
    /* Keep the previous Cxx as the HSFC row's remembered choice; the active
     * target becomes CH/CL/S. */
    f.last_hsfc = old_override ? old_override : old_last;
    uint32_t next = 0;
    if (!fn2r_fields_encode(word, &f, &next))
        return;
    uint32_t ids[2] = {target_id(c), mask_id(c)};
    uint32_t values[2] = {2u - i, next};
    if (!FN(0x403e74d8, uint32_t (*)(const uint32_t *, const uint32_t *, uint32_t))(
            ids, values, 2u))
        return;
    uint32_t a = 0, b = 0;
    if (!raw(ids[0], &a) || a != values[0] || !raw(ids[1], &b) || b != values[1])
        return;
    e->target = 0x6b9u;
    /* Selecting CH/CL/S clears the Cxx override: restore the stock native
     * Release-mode summary in the parent instead of leaving the old Cxx. */
    fn2r_parent_values((void *)(uintptr_t)FN2R_PARENT_CONTEXT);
}

/* v39 C15/C30 parent summary: after the stock parent refresh/values, show the
 * selected Cxx in the parent "Release mode" row (UI 0x342f).  This is the
 * same work for all four Cxx values; C15/C30 use stock labels, C60/C120 use
 * the authored labels.  No VR row is present in this minimal build. */
static void set_parent_value(void *ctx, uint32_t ui, uint32_t label)
{
    void *p = FN(0x40503de8, void *(*)(void *, uint32_t, uint32_t))(ctx, ui, 0x4bec);
    if (!p)
        return;
    uint32_t kind = 0, old_label = 0;
    FN(0x403f1400, void (*)(void *, uint32_t *, uint32_t *))(p, &kind, &old_label);
    if (kind != 0u && kind != 2u)
        FN(0x403eca24, void (*)(void *, uint32_t))(p, 0u);
    FN(0x403f13ec, uint32_t (*)(void *, uint32_t, uint32_t))(p, 2u, label);
}

static void fn2r_clear_row_value(void *ctx, uint32_t ui)
{
    void *p = FN(0x40503de8, void *(*)(void *, uint32_t, uint32_t))(ctx, ui, 0x4bec);
    if (p)
        FN(0x403f141c, void (*)(void *, uint32_t))(p, 0u);
}

void fn2r_hsfc_update_row(void *ctx)
{
    uint32_t word = 0;
    struct fn2r_fields f;
    if (!fields(column(), &word, &f))
        return;
    uint32_t label = override_label(f.release_override);
    if (!label)
        label = override_label(f.last_hsfc);
    if (!label)
        label = FN2R_LABEL_HSFC;
    set_parent_value(ctx, FN2R_UI_HSFC, label);
}

static void parent_extras(void *ctx)
{
    if (ctx != (void *)(uintptr_t)FN2R_PARENT_CONTEXT)
        return;
    uint32_t word = 0;
    struct fn2r_fields f;
    if (!fields(column(), &word, &f))
        return;
    uint32_t label = override_label(f.release_override);
    if (!label)
        return;  /* v39: native summary stays stock S/CH/CL */
    set_parent_value(ctx, FN2R_PARENT_RELEASE_UI, label);
}

void fn2r_parent_refresh(void *ctx)
{
    FN(0x4053160c, void (*)(void *))(ctx);
    parent_extras(ctx);
}

void fn2r_parent_values(void *ctx)
{
    FN(0x40531704, void (*)(void *))(ctx);
    parent_extras(ctx);
}

/* Native CH/CL right-navigation opens stock speed child pages.  Those pages
 * still submit the native speed callback; if it accepts, clear our private
 * release override so the chosen native speed takes effect, exactly as the
 * original recall variant does. */
static void speed_submit(struct fn2r_menu_event *e, uintptr_t original)
{
    uint32_t accepted = FN(original, uint32_t (*)(struct fn2r_menu_event *))(e);
    if (!(accepted & 1u)) {
        if (e)
            e->target = 0x6b8u;
        return;
    }
    unsigned c = column();
    uint32_t word = 0;
    struct fn2r_fields f;
    if (!fields(c, &word, &f) || !f.release_override)
        return;
    uint32_t old_override = f.release_override;
    f.last_hsfc = old_override;
    f.release_override = FN2R_RELEASE_NATIVE;
    if (!commit_fields(c, word, &f)) {
        if (e)
            e->target = 0x6b8u;
        return;
    }
    fn2r_parent_values((void *)(uintptr_t)FN2R_PARENT_CONTEXT);
}

void fn2r_ch_submit(struct fn2r_menu_event *e)
{
    speed_submit(e, 0x405110e0u);
}

void fn2r_cl_submit(struct fn2r_menu_event *e)
{
    speed_submit(e, 0x40511184u);
}

/* Save-current: append the private mask as field #24, preserving all original
 * 23 IDs/values.  The current native selector/category/selection supplies the
 * override to store, just as the validated recall variant did for C15/C30. */
int32_t fn2r_save_batch(const uint32_t *ids, const uint32_t *values, uint32_t n)
{
    if (!ids || n != 23u)
        return FN(FN2R_SAVE_BATCH, int32_t (*)(const uint32_t *, const uint32_t *, uint32_t))(
            ids, values, n);
    int c = ids[0] == 0x060014d8u ? 0 : ids[0] == 0x0600792au ? 1 : -1;
    if (c < 0)
        return FN(FN2R_SAVE_BATCH, int32_t (*)(const uint32_t *, const uint32_t *, uint32_t))(
            ids, values, n);
    if (!values)
        return -1;
    uint32_t word = 0, next = 0;
    struct fn2r_fields f;
    if (!raw(mask_id((unsigned)c), &word) || !fn2r_fields_decode(word, &f))
        return -1;
#ifdef FN2R_FLAT
    /* Restore the previously validated flat save behavior exactly. */
    {
        uint32_t selector = 0, category = 0, selection = 0;
        if (!raw(0x02000006u, &selector) || !raw(0x06000108u, &category) ||
            !raw(0x06000109u, &selection))
            return -1;
        uint32_t old_override = f.release_override;
        f.release_override = FN2R_RELEASE_NATIVE;
        if (selector == 7u && category == 1u) {
            if (selection == FN2R_QUICK_C15) f.release_override = FN2R_RELEASE_C15;
            else if (selection == FN2R_QUICK_C30) f.release_override = FN2R_RELEASE_C30;
            else if (selection == FN2R_QUICK_C60) f.release_override = FN2R_RELEASE_C60;
            else if (selection == FN2R_QUICK_C120) f.release_override = FN2R_RELEASE_C120;
        }
        if (f.release_override != FN2R_RELEASE_NATIVE)
            f.last_hsfc = FN2R_RELEASE_NATIVE; /* active Cxx: bits12..14 stay 0 */
        else if (old_override != FN2R_RELEASE_NATIVE)
            f.last_hsfc = old_override;        /* native: remember previous Cxx */
    }
#else
    /* Hierarchical HSFC submenu writes the override directly into the mask;
     * the mask is the single source of truth.  Do not re-derive from a stale
     * native Quick selector. */
#endif
    if (!fn2r_fields_encode(word, &f, &next))
        return -1;
    uint32_t all_ids[24], all_values[24];
    for (unsigned i = 0; i < 23u; i++) {
        all_ids[i] = ids[i];
        all_values[i] = values[i];
    }
    all_ids[23] = mask_id((unsigned)c);
    all_values[23] = next;
    return FN(FN2R_SAVE_BATCH, int32_t (*)(const uint32_t *, const uint32_t *, uint32_t))(
        all_ids, all_values, 24u);
}

void fn2r_save_notify(uint32_t n, const uint32_t *ids, uint32_t flags)
{
    int c = -1;
    if (ids && n == 23u) {
        if (ids[0] == 0x060014d8u)
            c = 0;
        else if (ids[0] == 0x0600792au)
            c = 1;
    }
    if (c < 0) {
        FN(0x40ec85c4, void (*)(uint32_t, const uint32_t *, uint32_t))(n, ids, flags);
        return;
    }
    uint32_t all[24];
    for (unsigned i = 0; i < 23u; i++)
        all[i] = ids[i];
    all[23] = mask_id((unsigned)c);
    FN(0x40ec85c4, void (*)(uint32_t, const uint32_t *, uint32_t))(24u, all, flags);
}

/* ---- HSFC subpage: C15/C30/C60/C120 under one HSFC parent row ---- */
#define FN2R_HSFC_LEAF_ID   0x6c6u
#define FN2R_HSFC_STATE_ADDR 0xa04e3ef40ull
#define FN2R_HSFC_ROW       3u

static void fn2r_hsfc_nop(void *ctx) { (void)ctx; }
static uint32_t fn2r_hsfc_enabled(void) { return 1u; }
static void fn2r_hsfc_refresh(void *ctx);
static void fn2r_hsfc_submit(struct fn2r_menu_event *e);
void fn2r_hsfc_open(struct fn2r_menu_event *e);

struct fn2r_event_entry { uintptr_t event; uintptr_t action; uintptr_t condition; uintptr_t target; };
static const struct fn2r_event_entry fn2r_hsfc_events[16] = {
    {0x290ull, 0x403b20c4ull, 0x0ull, 0x1ull},
    {0x291ull, 0x403b20c8ull, 0x403b2194ull, 0x6b8ull},
    {0x295ull, 0x403b208cull, 0x0ull, 0x6b8ull},
    {0x296ull, 0x403b20a4ull, 0x0ull, 0x6b8ull},
    {0x297ull, 0x403b20bcull, 0x0ull, 0x6b9ull},
    {0x298ull, (uintptr_t)fn2r_hsfc_submit, 0x0ull, 0x6b9ull},
    {0x29dull, (uintptr_t)fn2r_hsfc_submit, 0x0ull, 0x6b9ull},
    {0x2afull, 0x403b208cull, 0x403b217cull, 0x6b8ull},
    {0x2b0ull, 0x403b20a4ull, 0x403b217cull, 0x6b8ull},
    {0x2b1ull, 0x403b20c0ull, 0x403b2174ull, 0x6b8ull},
    {0x2b2ull, 0x403b20bcull, 0x403b217cull, 0x6b9ull},
    {0x2c0ull, (uintptr_t)fn2r_hsfc_submit, 0x0ull, 0x6b9ull},
    {0x293ull, 0x403b2154ull, 0x403b21d0ull, 0x6b8ull},
    {0x315ull, 0x405065a8ull, 0x0ull, 0x6b8ull},
    {0x318ull, 0x0ull, 0x0ull, 0x6b9ull},
    {0x3caull, 0x0ull, 0x0ull, 0x6b8ull},
};
static const uintptr_t fn2r_hsfc_event_ptrs[4] = {
    (uintptr_t)&fn2r_hsfc_events, (uintptr_t)&fn2r_hsfc_events,
    (uintptr_t)&fn2r_hsfc_events, (uintptr_t)&fn2r_hsfc_events,
};
static const uint8_t fn2r_hsfc_rows[4][44] = {
    {0x5e, 0x09, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x10, 0x00, 0x6c, 0x16, 0x00, 0x00, 0xa1, 0x7e, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x02, 0x00, 0x00, 0x00},
    {0x53, 0x07, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x10, 0x00, 0x6c, 0x16, 0x00, 0x00, 0xa2, 0x7e, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x02, 0x00, 0x00, 0x00},
    {0x9c, 0x0c, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x10, 0x00, 0x6c, 0x16, 0x00, 0x00, 0xa3, 0x7e, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x02, 0x00, 0x00, 0x00},
    {0x9d, 0x0c, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x10, 0x00, 0x6c, 0x16, 0x00, 0x00, 0xa4, 0x7e, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x02, 0x00, 0x00, 0x00},
};

static const uintptr_t fn2r_hsfc_callbacks[5] = {
    (uintptr_t)fn2r_hsfc_refresh,
    (uintptr_t)fn2r_hsfc_nop,
    0x403b2748ull,
    (uintptr_t)fn2r_hsfc_enabled,
    (uintptr_t)fn2r_hsfc_nop,
};

static void fn2r_hsfc_w16(volatile uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void fn2r_hsfc_w32(volatile uint8_t *p, uint32_t v)
{
    fn2r_hsfc_w16(p, v);
    fn2r_hsfc_w16(p + 2, v >> 16);
}

static void fn2r_hsfc_w64(volatile uint8_t *p, uint64_t v)
{
    fn2r_hsfc_w32(p, (uint32_t)v);
    fn2r_hsfc_w32(p + 4, (uint32_t)(v >> 32));
}

void fn2r_hsfc_init(void)
{
    volatile uint8_t *state = (volatile uint8_t *)(uintptr_t)FN2R_HSFC_STATE_ADDR;
    volatile uint8_t *holder = state + 96;
    const volatile uint8_t *release_state =
        (const volatile uint8_t *)(uintptr_t)FN2R_RELEASE_CONTEXT;
    const volatile uint8_t *release_holder =
        (const volatile uint8_t *)(uintptr_t)0xa028c2e70ull;

    for (uint32_t i = 0; i < 96u; i++)
        state[i] = release_state[i];
    for (uint32_t i = 0; i < 80u; i++)
        holder[i] = release_holder[i];

    fn2r_hsfc_w32(state, (FN2R_HSFC_LEAF_ID << 16) | 2u);
    fn2r_hsfc_w64(state + 0x28, (uintptr_t)fn2r_hsfc_callbacks);
    fn2r_hsfc_w64(state + 0x50, (uintptr_t)holder);
    fn2r_hsfc_w64(holder + 16, (uintptr_t)fn2r_hsfc_rows);
    fn2r_hsfc_w64(holder + 24, (uintptr_t)fn2r_hsfc_event_ptrs);
    fn2r_hsfc_w16(holder + 32, 4u);
}

static void fn2r_hsfc_refresh(void *ctx)
{
    if (ctx != (void *)(uintptr_t)FN2R_HSFC_STATE_ADDR)
        return;
    FN(0x405317a8, void (*)(void *))(ctx);
    uint32_t word = 0;
    struct fn2r_fields f;
    if (!fields(column(), &word, &f))
        return;
    uint32_t ids[4] = {FN2R_UI_C15, FN2R_UI_C30, FN2R_UI_C60, FN2R_UI_C120};
    /* Active Cxx wins; when the active mode is CH/CL/S, still highlight the
     * remembered HSFC choice so the subpage agrees with the HSFC row. */
    uint32_t effective = f.release_override ? f.release_override : f.last_hsfc;
    uint32_t selected = effective ? effective - 1u : 0u;
    for (uint32_t i = 0; i < 4u; i++)
        FN(0x403b05d0, void (*)(void *, uint32_t, uint32_t))(
            ctx, ids[i], effective != 0u && i == selected);
    for (uint32_t i = 0; i < 4u; i++)
        fn2r_clear_row_value(ctx, ids[i]);
    if (FN(0x403ae600, uint32_t (*)(void))() != 1u)
        FN(0x403b0560, void (*)(void *, uint32_t))(ctx, ids[selected]);
}

static void fn2r_hsfc_submit(struct fn2r_menu_event *e)
{
    if (!e || e->context != (void *)(uintptr_t)FN2R_HSFC_STATE_ADDR)
        return;
    uint32_t old = e->target;
    e->target = 0x6b8u;
    if (old != 0x6b9u ||
        (e->event != 0x298u && e->event != 0x29du && e->event != 0x2c0u))
        return;
    unsigned c = column();
    uint32_t i = row_of(e->context);
    uint32_t word = 0;
    struct fn2r_fields f;
    if (i >= 4u || !fields(c, &word, &f))
        return;
    f.release_override = i + 1u;
    f.last_hsfc = FN2R_RELEASE_NATIVE;
    if (!commit_fields(c, word, &f))
        return;
    uint32_t label = override_label(f.release_override);
    if (label)
        set_parent_value((void *)(uintptr_t)FN2R_PARENT_CONTEXT,
                         FN2R_PARENT_RELEASE_UI, label);
    e->target = 0x6b9u;
}

void fn2r_hsfc_open(struct fn2r_menu_event *e)
{
    if (!e || e->context != (void *)(uintptr_t)FN2R_RELEASE_CONTEXT)
        return;
    uint32_t old = e->target;
    e->target = 0x6b8u;
    if (old != FN2R_HSFC_LEAF_ID || row_of(e->context) != FN2R_HSFC_ROW ||
        (e->event != 0x298u && e->event != 0x29du && e->event != 0x2b1u &&
         e->event != 0x2c0u))
        return;
    uint32_t word = 0;
    struct fn2r_fields f;
    if (!fields(column(), &word, &f))
        return;
    fn2r_hsfc_init();
    FN(0x403adbac, void (*)(uint32_t, uint32_t))(2u, FN2R_HSFC_LEAF_ID);
}


/* Authored labels: C60/C120/HSFC and the flat-row fps return values. */
void fn2r_label_lookup(uint32_t language, uint32_t label,
                       const uint16_t **out, uint32_t *bytes)
{
    static const uint16_t c60[] = {'C', '6', '0', 0};
    static const uint16_t c120[] = {'C', '1', '2', '0', 0};
    static const uint16_t hsfc[] = {'H', 'S', 'F', 'C', 0};
    static const uint16_t fps15[] = {'1', '5', 'f', 'p', 's', 0};
    static const uint16_t fps30[] = {'3', '0', 'f', 'p', 's', 0};
    static const uint16_t fps60[] = {'6', '0', 'f', 'p', 's', 0};
    static const uint16_t fps120[] = {'1', '2', '0', 'f', 'p', 's', 0};
    *out = 0;
    *bytes = 0;
    if (language >= 29u)
        return;
    if (label == FN2R_LABEL_C60) {
        *out = c60;
        *bytes = 6u;
    } else if (label == FN2R_LABEL_C120) {
        *out = c120;
        *bytes = 8u;
    } else if (label == FN2R_LABEL_HSFC) {
        *out = hsfc;
        *bytes = 8u;
    } else if (label == FN2R_LABEL_C15_FPS_VALUE) {
        *out = fps15;
        *bytes = 10u;
    } else if (label == FN2R_LABEL_C30_FPS_VALUE) {
        *out = fps30;
        *bytes = 10u;
    } else if (label == FN2R_LABEL_C60_FPS_VALUE) {
        *out = fps60;
        *bytes = 10u;
    } else if (label == FN2R_LABEL_C120_FPS_VALUE) {
        *out = fps120;
        *bytes = 12u;
    }
}
