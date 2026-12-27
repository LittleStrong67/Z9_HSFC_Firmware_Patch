/*
 * native_he_backend.c - HE backend mainline: retain, compose and top-level write.
 *
 * Flow:
 *   1. m3_probe_retain: validate R/E/M, target mode/area, RAW option/class and
 *      crop/E shape; claim a slot and publish HELD (dual frames -> RAW-only).
 *   2. m3_probe_compose: claim HELD, allocate work/private M, build the private
 *      NEF, run stock finalize, apply the C120 CropHiSpeed patch, publish PREPARED.
 *   3. m3_probe_write: claim PREPARED, publish WRITING; RAW-only writes NEF then
 *      cancels JPEG; RAW+JPEG (compat option 2/4; not produced by the current
 *      stock HSFC menu) writes JPEG then NEF; other paths dispose.
 *      Dual RAW+RAW: only the primary frame runs retain and compose.  The primary
 *      writes its NEF and publishes its own completion, then leaves the slot
 *      PREPARED for handoff.  The secondary enters at write only (its own writer
 *      entry/jid), claims the same PREPARED slot, writes the second card's NEF
 *      and completion from the shared private NEF view, then disposes the slot
 *      to DONE.  A missing/stale secondary disposes the PREPARED slot (terminal
 *      33); the shared slot is DONE only after secondary cleanup.
 *   4. Completion: RAW-only event 0x041b0002 is held until commit/cancel; other
 *      events use the stock dispatcher.  Dual cards use completion/completion2
 *      for primary/secondary respectively.
 *   5. Resource release: dispose() frees header/M/work/E and publishes DONE;
 *      m3_probe_native_free() marks CANCEL_FLAG and disposes HELD/PREPARED slots.
 *
 * State: FREE -> CLAIMING -> HELD -> COMPOSING -> PREPARED -> WRITING -> DONE;
 *        CANCEL_FLAG -> DISPOSING -> DONE.  A slot is reused only after dispose.
 *
 * Resource lifecycle: native_he_backend_resource.c
 * Card/DCF/completion: native_he_backend_write.c
 * Shared ABI/helpers: native_he_backend_common.h
 */
#include "native_he_backend_common.h"

/* Internal C15/C30 private-M normalization switch.
 *
 * Z9 flow: stock capture fills R/E/M/Y, we copy M/Y and call stock_nef_job.
 * C15/C30 have FX and DX geometries; derive the effective area from the
 * actual E descriptor (5408x3608 -> DX, 8280x5520 -> FX) instead of trusting
 * stale stock M area, then normalize the private M and the preview/crop
 * descriptors that stock_nef_job checks.  Default-on; can be overridden with
 * -DM3_NORMALIZE_C1530_PRIVATE=0 for A/B builds. */
#ifndef M3_NORMALIZE_C1530_PRIVATE
#define M3_NORMALIZE_C1530_PRIVATE 1
#endif
#if M3_NORMALIZE_C1530_PRIVATE
#define M3_PRIVATE_NORMALIZE_MODE(mode) \
    (m3_codec_mode(mode) || m3_codec_c60(mode) || m3_codec_c120(mode))
#define m3_effective_area_for_frame(mode, raw_area, dims, bytes) \
    m3_effective_area_for_frame_impl((mode), (raw_area), (dims), (bytes))
#else
#define M3_PRIVATE_NORMALIZE_MODE(mode) (m3_codec_c60(mode) || m3_codec_c120(mode))
#endif


/* Admission/geometry helpers are defined at the end of this file. */
static int mode_geometry(u32 mode, u32 dimensions);
static u32 raw_bytes_for_packet(u32 dimensions, u32 capacity);
static int crop_for_dimensions(u32 dimensions, u32 bytes, u32 *lo, u32 *hi);
static int crop_for_area(u32 dimensions, u32 bytes, u32 area, u32 *lo, u32 *hi);
static int target_metadata(u64 m);

#if M3_NORMALIZE_C1530_PRIVATE
static u32 m3_effective_area_for_frame_impl(u32 mode, u32 raw_area, u32 dims, u32 bytes)
{
    if (m3_codec_c60(mode)) return 1u;
    if (m3_codec_c120(mode)) return 0u;
    if (!m3_codec_mode(mode)) return raw_area;
    if (dims == ((3608u << 16) | 5408u)) return 1u;   /* native DX */
    if (dims == ((5520u << 16) | 8280u)) {
#if M3_PROBE_ALLOW_FULL_HE_DX
        if (raw_area == 1u && bytes == 17139200u) return 1u;
#else
        (void)bytes;
#endif
        return 0u;                                     /* FX */
    }
    return raw_area;
}
#endif

/* Upstream panorama for m3_probe_retain() (C15/C30/C60/C120 HSFC):
 *   Phase 1, pre-capture cache before the shutter: stock Tenc config ->
 *   codec_live Tenc/E_alloc/E_size -> encoder fills the E ring.  No
 *   probe_state slot is created here; only codec policy Info/E latches exist.
 *   Phase 2, after the shutter: stock drains selected cached frames ->
 *   Tdec decoder selector (codec_live) -> Tdec release calls this retain hook.
 *   Inputs: R (Tdec), R+0x748=E (native RAW packet), R+0x790=M (metadata),
 *   R+0x6a8=Y (private/original auxiliary view).  Retain validates the frame,
 *   claims one slot and publishes HELD.  The same frame later reaches compose
 *   (JPEG composer return) and write (writer entry/jid), then dispose.
 *   Retain is therefore the post-shutter admission point, not a cache-phase
 *   hook; pre-cache frames never occupy probe slots. */
/* m3_probe_retain - post-shutter admission hook at the original Tdec release boundary.
 * r: Tdec R; r+0x748 -> E (native RAW packet), r+0x790 -> M (metadata).
 * Checks E/M and stores R/E/M, generation, crop and scope in one probe_state slot. */
u32 m3_probe_retain(u64 r) {
    if (!r) return 0;
    initialize_table();
    add(&TABLE->retain_calls);
    u64 m = rd64((void *)(uintptr_t)(r + 0x790)), e = rd64((void *)(uintptr_t)(r + 0x748));
    if (!e || !target_metadata(m)) {
        
        return 0;
    }
    u32 counter = rd32((void *)(uintptr_t)(m + 0x250c)), seq = rd32((void *)(uintptr_t)(m + 0x120));
    u32 nslots = frame_slot_count();
    for (unsigned i = 0; i < nslots; i++) {
        volatile struct probe_state *p = slot_at(i);
        if (!p || !active(get_state(p))) continue;
        if (P->E == e && P->R == r && P->M == m && P->counter == counter && P->sequence == seq) {
            add(&TABLE->duplicates);
            
            return 1;
        }
        if (P->E == e || P->R == r) {
            add(&TABLE->identity_conflicts);
            
            __atomic_fetch_or(&P->control, CANCEL_FLAG, __ATOMIC_ACQ_REL);
            return P->E == e;
        }
    }
    u64 a = rd64((void *)(uintptr_t)(e + 8));
    if (!a) {
        
        
        return 0;
    }
    u32 n = rd32((void *)(uintptr_t)(a + 8));
    u64 base = rd64((void *)(uintptr_t)a), data = rd64((void *)(uintptr_t)(e + 0x40));
    const u8 *d = (void *)(uintptr_t)(e + 0x30);
    {
        u32 mode = rd32((const void *)(uintptr_t)(m + Z9_METADATA_RELEASE_MODE_OFF));
        u32 dims = rd32(d + 8);
        if (!mode_geometry(mode, dims)) {
            return 0;
        }
    }
    u32 raw_bytes = raw_bytes_for_packet(rd32(d + 8), n);
    if (!raw_bytes || n < raw_bytes || n > 0x2000000u || rd32(d) != 3 ||
        rd32(d + 4) != 5 || !base || data < base ||
        data - base > n || raw_bytes > n - (data - base)) {
        
        
        return 0;
    }
    u32 crop_lo, crop_hi;
    /* Normalize the effective image area.  C60/C120 are fixed; C15/C30 derive
     * FX/DX from the actual E dimensions when the internal switch is on. */
#if M3_NORMALIZE_C1530_PRIVATE
    u32 area = m3_effective_area_for_frame(
        rd32((const void *)(uintptr_t)(m + Z9_METADATA_RELEASE_MODE_OFF)),
        rd32((const void *)(uintptr_t)(m + Z9_METADATA_IMAGE_AREA_OFF)),
        rd32(d + 8), raw_bytes);
#else
    u32 area = m3_hsfc_effective_area(
        rd32((const void *)(uintptr_t)(m + Z9_METADATA_RELEASE_MODE_OFF)),
        rd32((const void *)(uintptr_t)(m + Z9_METADATA_IMAGE_AREA_OFF)));
#endif
    if (!crop_for_area(rd32(d + 8), raw_bytes, area, &crop_lo, &crop_hi)) {
        
        
        return 0;
    }
    /* target_metadata() above already filtered mode support, FINE fallback
     * and image area.  admit/live_read below only return RAW config values;
     * this path keeps the Z9 admit-then-validate control flow. */
    struct m3_hsfc_settings selected;
    if (!m3_live_admit(&selected)) {
        
        
        return 0;
    }
    /* Keep the packet-class gate consistent for C120 with C15/C30/C60:
     * C120 must match selected.codec to the actual RAW packet class
     * (HE vs HE*).  C120-only safe relaxations elsewhere (area/S/private-M
     * normalization, OLD/NEW E request mapping, CropHiSpeed) remain in place. */
    if ((selected.codec != 3 && selected.codec != 4) ||
        (selected.codec == 3 ? !m3_codec_star_bytes(raw_bytes) : m3_codec_star_bytes(raw_bytes)) ||
        selected.option != Z9_OPT_RAW_ONLY ||
        !Z9_HSFC_RAWREC_IS_VALID(Z9_HSFC_RAWREC_VALUE())) {
        
        
        m3_live_retire();
        return 0;
    }
    /* Original dual handling for RAW+RAW: C15/C30/C60/C120 two-card frames
     * enter the slim dual path.  RAW+JPG (role 2) remains single-card. */
    int dual_scope = 0;
    {
        u32 role = rd32((const void *)(uintptr_t)G_ROLE), pri = rd32((const void *)(uintptr_t)G_PRIMARY);
        u32 id0, id1, rel = rd32((const void *)(uintptr_t)(m + Z9_METADATA_RELEASE_MODE_OFF));
        if (dual_mode_allowed(rel) && role == M3_DUAL_ROLE_RAW_RAW &&
            two_card_frame(r, pri, &id0, &id1)) {
            dual_scope = 1;
        }
    }
    volatile struct probe_state *p = 0;
    enum native_hebackend_slot_result slot_result = native_hebackend_slot_acquire(&p);
    if (slot_result != NATIVE_HEBACKEND_SLOT_OK) {
        add(&TABLE->overflow);
        Z9_DEBUG_EMIT(Z9_DEBUG_CODE(Z9_DEBUG_SUB_BACKEND, Z9_DEBUG_EV_BACKEND_OVERFLOW),
                      Z9_DEBUG_SEV_ERROR, (u32)slot_result,
                      __atomic_load_n(&TABLE->active, __ATOMIC_RELAXED), frame_slot_count());
        debug_slots();
        m3_live_retire();
        return 0;
    }
    P->magic = 0x334d395au;
    P->version = 6;
    P->scope = selected.option == 0 ? M3_SCOPE_RAW_ONLY : M3_SCOPE_RAW_JPEG;
    if (dual_scope) P->scope = M3_SCOPE_RAW_ONLY;
    P->R = r;
    P->E = e;
    P->M = m;
    P->data = data;
    P->allocation = n;
    P->counter = counter;
    P->sequence = seq;
    P->retained = 1;
    P->attempts = 1;
    P->raw_bytes = raw_bytes;
    P->last_capacity = n;
    P->last_format = rd32(d);
    P->last_bits = rd32(d + 4);
    P->last_dimensions = rd32(d + 8);
    P->last_base = base;
    P->last_data = data;
    add(&TABLE->retained);
    u32 count = __atomic_add_fetch(&TABLE->active, 1, __ATOMIC_RELAXED),
        peak = __atomic_load_n(&TABLE->peak, __ATOMIC_RELAXED);
    while (count > peak &&
           !__atomic_compare_exchange_n(&TABLE->peak, &peak, count, 0,
                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
    }
    debug_slots();
    publish(p, HELD);
    return 1;
}

/* Compose the private NEF view after the stock JPEG composer returns in the
 * same construction task.  r: Tdec R (Y at +0x6a8); E: format +0x30, data +0x40;
 * M: copied to private_M; work: private R/Y/job/completion; probe_state: slot. */
/* Stock preview-source wait/retry (5.31/5.32 addresses identical).
 * 0x41052F74(0x2F,0) returns the available preview-source count.  Native
 * preview/backup build paths do not fail immediately when it is 0: they clear
 * the preview event, wait on 0xA03D5FE3C with flag 0x20, then retry.  Stock
 * uses 1000 ms; we use a short 10 ms timeout so compose cannot stall. */
#define M3_PREVIEW_EVENT_ADDR 0xa03d5fe3cull
#define M3_PREVIEW_EVENT_FLAG 0x20u
#define M3_PREVIEW_WAIT_ATTEMPTS 6u
#define M3_PREVIEW_WAIT_TIMEOUT_MS 10u
static u32 preview_source_wait_retry(void)
{
    u32 out = 0;
    FN(0x40d2fd18, void (*)(u64, u32))(M3_PREVIEW_EVENT_ADDR, M3_PREVIEW_EVENT_FLAG);
    /* Bounded retry: at most 6 waits x 10 ms; never an unbounded loop.
     * A timeout/error also consumes an attempt (the stock code returns on
     * timeout with its 1000 ms timeout; with our 10 ms timeout we retry up to
     * the 60 ms total budget instead of failing after the first 10 ms). */
    for (unsigned attempt = 0; attempt < M3_PREVIEW_WAIT_ATTEMPTS; attempt++) {
        u32 count = FN(0x41052f74, u32 (*)(u32, u32))(0x2f, 0);
        if ((int)count > 0) {
            Z9_DEBUG_EMIT(Z9_DEBUG_CODE(Z9_DEBUG_SUB_BACKEND,
                                        Z9_DEBUG_EV_BACKEND_PREVIEW_WAIT),
                          Z9_DEBUG_SEV_INFO, attempt, count, out);
            return count;
        }
        out = 0;
        (void)FN(0x40d2fdb4, u32 (*)(u64, u32, u32 *, u32))(
            M3_PREVIEW_EVENT_ADDR, 0x80000020u, &out,
            M3_PREVIEW_WAIT_TIMEOUT_MS);
        FN(0x40d2fd18, void (*)(u64, u32))(M3_PREVIEW_EVENT_ADDR, M3_PREVIEW_EVENT_FLAG);
        /* Wait success only means an event woke us; count may still be 0.
         * Timeout/error also falls through and consumes the bounded attempt. */
    }
    u32 count = FN(0x41052f74, u32 (*)(u32, u32))(0x2f, 0);
    if ((int)count > 0) {
        Z9_DEBUG_EMIT(Z9_DEBUG_CODE(Z9_DEBUG_SUB_BACKEND,
                                    Z9_DEBUG_EV_BACKEND_PREVIEW_WAIT),
                      Z9_DEBUG_SEV_INFO, M3_PREVIEW_WAIT_ATTEMPTS, count, out);
        return count;
    }
    return 0u;
}

void m3_probe_compose(u64 task, u64 r, u64 j, u32 original_mode) {
    /* Missing writer/frame key: refuse before claiming the held slot. */
    if (!j || original_mode != 0 || !r) return;
    add(&TABLE->compose_calls);
    volatile struct probe_state *p = 0;
    u32 nslots = frame_slot_count();
    for (unsigned i = 0; i < nslots; i++) {
        volatile struct probe_state *q = slot_at(i);
        if (!q || get_state(q) != HELD || !same_frame(q, r) || !claim(q, HELD, COMPOSING)) {
            continue;
        }
        {
            p = q;
            break;
        }
    }
    if (!p) {
        return;
    }
    
    P->jid = rd32((void *)(uintptr_t)j);
    P->nid = (P->jid & ~15u) | 2u;
    /* Native file-ID bit29 selects card2. Keep it in both member IDs;
     * only unsupported slot bits30..31 are a reason to reject this frame.
     * Shifting by30 also retains the original zero scratch value on admission. */
    if ((P->jid & 15u) != 0 || P->jid >> 30) {
        P->fault = 1;
        dispose(p, 11);
        return;
    }
    u64 wu = native_hebackend_work_alloc();
    struct work *w = (void *)(uintptr_t)wu;
    if (!w) {
        P->fault = 2;
        dispose(p, 12);
        return;
    }
    P->node = (u64)(uintptr_t)w;
    copy(w->R, (void *)(uintptr_t)r, sizeof w->R);
    P->private_M = native_hebackend_private_m_alloc();
    if (!P->private_M) {
        P->fault = 14;
        dispose(p, 22);
        return;
    }
    add(&TABLE->private_M_allocated);
    /* The original allocator owns all 0x4480 metadata bytes and its initialized
     * auxiliary buffers. Original copy preserves destination buffer identities
     * and copies the source payloads. A prefix memcpy is not a full M clone. */
    native_hebackend_private_m_copy(P->M, P->private_M);
    u8 *private_M = (void *)(uintptr_t)P->private_M;
    u32 compose_mode = rd32(private_M + Z9_METADATA_RELEASE_MODE_OFF);
    /* Normalize effective image area: C60/C120 fixed; C15/C30 derive FX/DX
     * from the actual E dimensions under M3_NORMALIZE_C1530_PRIVATE. */
#if M3_NORMALIZE_C1530_PRIVATE
    u32 private_area = m3_effective_area_for_frame(
        compose_mode,
        rd32(private_M + Z9_METADATA_IMAGE_AREA_OFF),
        rd32((const void *)(uintptr_t)(P->E + 0x38)),
        P->raw_bytes);
#else
    u32 private_area = m3_hsfc_effective_area(
        compose_mode,
        rd32(private_M + Z9_METADATA_IMAGE_AREA_OFF));
#endif
    /* stock_nef_job still reads the raw ImageArea from this private M and
     * C120 has only an FX (area=0) geometry row.  The native M area can be
     * stale/uninitialized on C120 frames; normalize the private copy before
     * the stock NEF job so a random area cannot turn into M3_JOB_INVALID and
     * a stock FINE-JPG fallback. */
    /* C60 is fixed DX and C120 fixed FX; normalize their private ImageArea
     * before stock_nef_job reads it (native M is left untouched).  C15/C30
     * keep the previous raw-area behavior.  C120 additionally normalizes
     * JPEG S and the guard values stock_nef_job requires. */
    if (M3_PRIVATE_NORMALIZE_MODE(compose_mode)) {
        wr32(private_M + Z9_METADATA_IMAGE_AREA_OFF, private_area);
        /* Common C60/C120 private guards.  C60 JPEG size is L (0); C120 is S
         * (2).  M+0x290 is a valid quality index 0/1: preserve a valid stock
         * value, clamp only out-of-range bytes.  M+0x29c is the ImageSizeRAW
         * source for MakerNote 0x003E (Z89 NEF wants 1, so M+0x29c=0). */
        wr32(private_M + 0x298u, m3_codec_c120(compose_mode) ? Z9_JPEG_SIZE_S : 0u);
        wr32(private_M + 0x2fcu, 0u);
        wr32(private_M + 0x1a10u, 3u);
        wr32(private_M + 0x294u, 3u);
        wr32(private_M + 0x2ceu, 0u);
        wr32(private_M + 0x2570u, 0u);
        if (rd32(private_M + 0x290u) > 1u)
            wr32(private_M + 0x290u, 0u);
        wr32(private_M + 0x2a0u, 0u);
        wr32(private_M + 0x29cu, 0u);
    }
    /* RAW-only removes the original JPEG member after verified NEF commit.
     * Its selected first-image reference must consequently name the NEF.
     * Change only the private same-frame view; native DCF/index consumers and
     * actual camera series playback remain separate qualification gates. */
    if (P->scope == M3_SCOPE_RAW_ONLY &&
        m3_native_raw_burst_reference(private_M, M3_NATIVE_METADATA_BYTES,
                                      P->jid, P->nid) != M3_BURST_REFERENCE_OK) {
        P->fault = 15;
        dispose(p, 23);
        return;
    }
    u64 y = rd64((void *)(uintptr_t)(r + 0x6a8));
    if (!y) {
        P->fault = 3;
        dispose(p, 13);
        return;
    }
    copy(w->Y, (void *)(uintptr_t)y, sizeof w->Y);
    if (M3_PRIVATE_NORMALIZE_MODE(compose_mode)) {
        /* Unlike Z89 (which builds its own NEF from stock streams), our flow
         * calls Z9 stock_nef_job, which hard-checks the preview dimensions.
         * Normalize all four widths/heights on the private Y view; preserve
         * stock JPEG data pointers/lengths.  C15/C30 FX 8256x5504, DX
         * 5392x3592; C60 DX 5392x3592; C120 S 4128x2752. */
        u32 pw, ph;
        if (m3_codec_c120(compose_mode)) {
            pw = Z9_JPEG_S_W; ph = Z9_JPEG_S_H;
        } else if (m3_codec_c60(compose_mode) || private_area != 0u) {
            pw = 5392u; ph = 3592u;
        } else {
            pw = 8256u; ph = 5504u;
        }
        struct { u32 off, w, h; } pv[4] = {
            {0xe0u, 160u, 120u},
            {0x100u, pw, ph},
            {0x120u, 640u, 424u},
            {0x140u, 1620u, 1080u},
        };
        for (unsigned i = 0; i < sizeof pv / sizeof pv[0]; i++) {
            u8 *d = w->Y + pv[i].off;
            if (rd32(d) == 1u) {
                d[4] = (u8)pv[i].w; d[5] = (u8)(pv[i].w >> 8);
                d[6] = (u8)pv[i].h; d[7] = (u8)(pv[i].h >> 8);
            }
        }
    }
    /* Only a private same-frame NEF view changes. The original JPEG metadata
     * remains byte-identical. The configured native class is bound to its packet.
     * No Z8 field offsets or invented positive sensor values are imported. */
    P->initialization_class = rd32(private_M + 0x2ac);
    wr32(private_M + 0x2ac, m3_codec_star_bytes(P->raw_bytes) ? 4 : 2);
    wr64(w->R + 0x790, P->private_M);
#if M3_NEF_S_KIND
    /* Original 406E62E4 persists kind 0 as ShutterMode10h, whose original
     * reader406DB34C restores ordinary RAW preparation. Do not change the
     * original M or its C15/C30 release/sequence fields. Existing files are
     * unaffected. Decoder/NR/ISP numerical acceptance remains separate. */
    wr32(private_M, 0);
#endif
    copy(w->Y + 0x58, (void *)(uintptr_t)(P->E + 0x30), 0x20);
    wr32(w->Y + 0x58 + 0x18, P->raw_bytes);
    copy(w->Y + 0x100, (void *)(uintptr_t)(y + 0x38), 0x18);
    copy(w->Y + 0x120, (void *)(uintptr_t)(y + 0xa0), 0x18);
    copy(w->Y + 0x140, (void *)(uintptr_t)(y + 0xc0), 0x18);
    /* Original completion flag and exact native descriptor are required before
     * borrowing a byte. The private frame owns the full stride/crop canvas until
     * NEF write/commit/cancellation join. Incomplete auxiliaries remain absent. */
    uintptr_t auxiliary = ((uintptr_t)w->auxiliary8 + 63u) & ~(uintptr_t)63u;
    if (!m3_auxiliary8_copy((const void *)(uintptr_t)y, 0x300,
                            private_area,
                            w->Y + 0x158, (void *)auxiliary, 0x22200)) {
#if M3_VIRTUAL_NRMAP
        /* A completed but malformed native map is a failure, not permission to
         * hide a bad buffer. The synthetic producer replaces only an uncompleted
         * private view and publishes fully initialized owned pixels, never a DSP
         * completion claim. Native R/M/Y and JPEG stay untouched. */
        if (__atomic_load_n((const u8 *)(uintptr_t)(y + 0x21), __ATOMIC_ACQUIRE) ||
            !m3_virtual_nrmap_fill(w->Y, sizeof w->Y,
                                   private_area,
                                   (void *)auxiliary, 0x22200, M3_VIRTUAL_NRMAP_VALUE)) {
            P->fault = 17;
            dispose(p, 24);
            return;
        }
#else
        zero(w->Y + 0x158, 0x20);
#endif
    }
    wr64(w->R + 0x6a8, (uintptr_t)w->Y);
    /* Exact original S FX/DX RAW crop corners, derived only for the private
     * NEF view of an otherwise zero native JPEG CropArea. The actual retained
     * E descriptor selects the row; a later global menu change cannot resize it.
     * This does not qualify physical Cxx DX spatial sampling or cancel lifetime.
     */
    u32 crop_lo, crop_hi;
    if (!crop_for_area(P->last_dimensions, P->raw_bytes,
                       private_area,
                       &crop_lo, &crop_hi)) {
        P->fault = 8;
        dispose(p, 18);
        return;
    }
    if (M3_PRIVATE_NORMALIZE_MODE(compose_mode)) {
        /* C15/C30 (derived FX/DX), C60 DX and C120 FX-S all have a known
         * CropArea; always fill private M+0x280/0x284.  The old zero-only
         * branch turned stale nonzero CropArea into fault8 and a fallback. */
        wr32(private_M + 0x280, crop_lo);
        wr32(private_M + 0x284, crop_hi);
    } else if (!rd64(private_M + 0x280) && !rd32(private_M + 0x29c)) {
        wr32(private_M + 0x280, crop_lo);
        wr32(private_M + 0x284, crop_hi);
    } else if (rd32(private_M + 0x280) != crop_lo || rd32(private_M + 0x284) != crop_hi) {
        P->fault = 8;
        dispose(p, 18);
        return;
    }
    /* Preview source reuse is limited to this diagnostic. Final fine/normal
     * NEFs still require the original NEF preview encodes and regressions.
     * All HSFC modes (C15/C30/C60/C120) and all roles (single, RAW+RAW,
     * RAW+JPG): if the preview-source count is transiently 0, follow the stock
     * path and wait/retry for the preview-source event before fault4.  The
     * helper is bounded (max 6 waits x 10 ms). */
    u32 preview_count = FN(0x41052f74, u32 (*)(u32, u32))(0x2f, 0);
    if ((int)preview_count <= 0)
        preview_count = preview_source_wait_retry();
    if ((int)preview_count <= 0) {
        P->fault = 4;
        dispose(p, 14);
        return;
    }
    u64 h = FN(0x41052bfc, u64 (*)(u32, u32, u32))(rd32((void *)(uintptr_t)task), 0x2f, 0);
    if (!h) {
        P->fault = 5;
        dispose(p, 15);
        return;
    }
    P->header = h;
    struct m3_stock_job_api api = {FN(0x40eb58c8, u32 (*)(u32, void *, void *, void *, void *)),
                                   FN(0x406c8d94, u32 (*)(u32))};
    struct m3_stock_job_inputs in = {P->nid,
                                     w->R,
                                     sizeof w->R,
                                     private_M,
                                     M3_NATIVE_METADATA_BYTES,
                                     w->Y,
                                     sizeof w->Y,
                                     w->Y,
                                     sizeof w->Y,
                                     (void *)(uintptr_t)h,
                                     0x10,
                                     (void *)(uintptr_t)rd64((void *)(uintptr_t)(h + 8)),
                                     0x10};
    P->adapter_rc = m3_stock_native_nef_job(&api, &in, &w->job);
    if (P->adapter_rc) {
        P->fault = 6;
        dispose(p, 16);
        return;
    }
    P->prepared++;
    /* The original initializer always supplies Y+158, even for JPEG-only
     * sources. All-zero original C15 auxiliary bytes mean absent, not a zero
     * sized image at a nonzero strip offset. Original 406CA050 tests array[5]
     * for directory kind 7. Normalize only this proven absent descriptor. */
    u32 auxiliary_nonzero = 0;
    for (unsigned i = 0; i < 0x20; i++)
        auxiliary_nonzero |= w->Y[0x158 + i];
    if (!auxiliary_nonzero) wr64(w->job.native_entry + 0x28, 0);
    FN(0x406c8d98, void (*)(u32, u32, void *))(0, 1, w->job.native_entry + 0x48);
    /* Z8 patches C120 MakerNote 0x001b inside its own NEF header build
     * (Z9_precapture_write.c prepare() -> build() -> Z9_precapture_nef.c
     * fix1b_c120()), before the header is emitted.  This project keeps the stock NEF
     * job/finalize, so the equivalent point is immediately after stock
     * finalize 0x406c8d98 and before total/write.  Only a C120 release-mode
     * frame (M+0x24a0 == Z9_MODE_C120) needs the 4140x2756 CropHiSpeed; a
     * failed patch aborts the private NEF compose instead of writing it. */
    {
        const u8 *c120_raw = (const u8 *)(uintptr_t)(w->Y + 0x58);
        int c120_frame = m3_codec_c120(compose_mode) && private_area == 0u &&
            rd32(c120_raw + 8u) == (((u32)Z9_C120_RAW_H << 16) | (u32)Z9_C120_RAW_W) &&
            (rd32(c120_raw + 0x18u) == Z9_C120_HE_BYTES ||
             rd32(c120_raw + 0x18u) == Z9_C120_HE_STAR_BYTES);
        if (c120_frame) {
        /* Strict C120 gate above: release mode C120 + FX area + raw 4140x2756
         * + C120 HE/HE* byte count.  Non-C120 frames keep normal stock output.
         * Z9 header descriptor layout (same as Z8 prepare() lp/hp/hcap):
         * h+8 -> descriptor; descriptor+0 = header data; +8 = capacity. */
        u64 dsc = rd64((void *)(uintptr_t)(h + 8));
        if (!dsc) {
            
            P->fault = Z9_FAULT_C120_NEF_PATCH_FAIL;
            dispose(p, 24);
            return;
        }
        u8 *hdr = (u8 *)(uintptr_t)rd64((void *)(uintptr_t)dsc);
        u32 room = rd32((void *)(uintptr_t)(dsc + 8));
        if (!hdr || !room || !c120_nef_patch_crop_hi_speed(hdr, room)) {
            
            P->fault = Z9_FAULT_C120_NEF_PATCH_FAIL;
            dispose(p, 24);
            return;
        }
        /* C120 NEF MakerNote 0x003e = 3 (Small).  This call is on the strict
         * C120 path above (release mode C120 + FX area + raw 4140x2756 +
         * C120 HE/HE* bytes) and only after the exact-C120 CropHiSpeed patch. */
        if (!c120_nef_patch_image_size_small(hdr, room)) {
            P->fault = Z9_FAULT_C120_NEF_PATCH_FAIL;
            dispose(p, 24);
            return;
        }
#if M3_C120_NEF_SHIFT
        /* Z89 HN15 nef_shift.  The shift leaf reads M+0x2578, which stock NEF
         * finalize 0x406c8d98 populates (it writes private_M+0x2578).  Compute
         * it here, after finalize, on the same private_M the header was built
         * from; computing before finalize read stale M and produced the wrong
         * 0x0054/block8 shift.  A failed leaf keeps the stock/JPEG shift
         * (Z89 fallback); a found shift that cannot be applied is fault19. */
        {
            uint8_t c120_shift[20];
            if (c120_nef_compute_shift((uint64_t)(uintptr_t)private_M, c120_shift) &&
                !c120_nef_patch_shift(hdr, room, c120_shift)) {
                P->fault = Z9_FAULT_C120_NEF_PATCH_FAIL;
                dispose(p, 24);
                return;
            }
        }
#endif
        }
    }
    P->total = rd64(w->job.native_entry + 0x48 + 0x30);
    P->header_capacity = w->job.header_capacity;
    if (P->total < P->raw_bytes || P->total > P->raw_bytes + 0x2000000ull) {
        P->fault = 7;
        dispose(p, 17);
        return;
    }
    P->composed++;
    add(&TABLE->composed);
    publish(p, PREPARED);
    if (cancelled(p) && claim(p, PREPARED, DISPOSING)) dispose(p, 31);
}

/* m3_probe_write - top-level card writer hook.
 * probe_state: R/E/M, scope, jid/nid, fault/status; work: job and completion_event
 * records; j: writer file id; r: original Tdec R.  Claims PREPARED, then runs
 * the RAW-only or RAW+JPEG path; a dual primary keeps PREPARED for the secondary. */
u32 m3_probe_write(u32 slot, u32 mode, u64 j, u64 r) {
    if (!j || !r) return 1u; /* fail cleanly, never dereference a missing writer key */
    /* Writer role/primary state is read when the writer is entered.  If it
     * changes after the primary entry, the stale-PREPARED cleanup below aborts
     * handoff and lets the secondary fall back to stock. */
    u64 job = rd64((const void *)(uintptr_t)G_WRITER_JOB);
    u32 jid = rd32((void *)(uintptr_t)j), role = rd32((const void *)(uintptr_t)G_ROLE),
        pri = rd32((const void *)(uintptr_t)G_PRIMARY);
    u64 rw = 0;
    u32 entries = 0, id0 = 0, id1 = 0, wrel = 0;
    int dual = 0, first = 0, second = 0;
    int jpg_secondary = 0;
    volatile struct probe_state *p = 0;
    u32 st = 0, fault;
    if (job && !(*(const volatile uint8_t *)(uintptr_t)(job + M3_DUAL_WRITER_BUSY_OFF)) &&
        role == M3_DUAL_ROLE_RAW_RAW) {
        entries = rd32((const void *)(uintptr_t)(job + M3_DUAL_WRITER_ENTRIES_OFF));
        rw = rd64((const void *)(uintptr_t)(job + M3_DUAL_WRITER_RW_OFF));
        {
            u64 mm = r ? rd64((void *)(uintptr_t)(r + 0x790)) : 0;
            wrel = mm ? rd32((void *)(uintptr_t)(mm + Z9_METADATA_RELEASE_MODE_OFF)) : 0;
            if (dual_mode_allowed(wrel) && two_card_frame(rw, pri, &id0, &id1)) {
                first = (entries == M3_DUAL_ENTRY_COUNT_BOTH && jid == id0) ? 1 : 0;
                second = (entries == M3_DUAL_ENTRY_COUNT_SECOND && jid == id1) ? 1 : 0;
                dual = first || second;
            }
        }
    }
    /* For RAW+JPG, the normal secondary JPG writer is not a fallback.  Read
     * the rw list only to identify that secondary job for the JPG-fallback
     * counter; this does not alter slot matching or dual handoff. */
    if (job && !(*(const volatile uint8_t *)(uintptr_t)(job + M3_DUAL_WRITER_BUSY_OFF)) &&
        role == M3_DUAL_ROLE_RAW_JPEG) {
        u32 je = rd32((const void *)(uintptr_t)(job + M3_DUAL_WRITER_ENTRIES_OFF));
        u64 jr = rd64((const void *)(uintptr_t)(job + M3_DUAL_WRITER_RW_OFF));
        u32 j0 = 0, j1 = 0;
        if (je == M3_DUAL_ENTRY_COUNT_SECOND &&
            two_card_frame(jr, pri, &j0, &j1) && jid == j1)
            jpg_secondary = 1;
    }
    add(&TABLE->write_calls);
    u32 wslots = frame_slot_count();
    for (unsigned i = 0; i < wslots; i++) {
        volatile struct probe_state *q = slot_at(i);
        int same;
        if (!q || get_state(q) != PREPARED || !q->node) continue;
        same = same_frame(q, r) || (rw && q->R == rw);
        if (!same) continue;
        {
            int second_by_id = (jid == id1) && rw && q->R == rw;
            if (!second && !second_by_id && jid != q->jid) continue;
        }
        if (claim(q, PREPARED, WRITING)) {
            p = q;
            break;
        }
    }
    if (!p) {
        /* Role/primary changed between entries (or secondary identity failed):
         * abort the pending handoff instead of leaving the primary slot stranded.
         * The secondary entry then takes the original stock fallback path. */
        if (rw && entries == 1u) {
            
            for (unsigned i = 0; i < wslots; i++) {
                volatile struct probe_state *q = slot_at(i);
                if (q && get_state(q) == PREPARED && q->R == rw && q->jid != jid &&
                    claim(q, PREPARED, DISPOSING)) {
                    
                    dispose(q, 33);
                }
            }
        }
        u32 missing = 0;
        int custom_target = 0;
        if (mode == 0 && r) {
            u64 m = rd64((void *)(uintptr_t)(r + 0x790));
            if (target_metadata(m)) {
                custom_target = 1;
                struct m3_hsfc_settings selected = {0};
                int read_ok = m3_live_read(0, &selected);
                if (!read_ok || selected.option < 8) {
                    add(&TABLE->missing_HE_writes);
                    missing = 1;
                    
                }
            }
        }
        if (custom_target && !jpg_secondary)
            add(&TABLE->jpg_fallbacks);
        u32 status = FN(0x406c8d9c, u32 (*)(u32, u32, u64))(slot, mode, j);
        return missing && !status ? 1u : status;
    }
    publish(p, WRITING);
    
    P->before_state = 0xffffffffu;
    if (dual) P->scope = M3_SCOPE_RAW_ONLY; /* slim dual: RAW+RAW (role 1) writes NEF only */
    int nef_ok = 0;
    if (!P->node) {
        P->fault = 21;
        if (P->M && target_metadata(P->M) && !jpg_secondary)
            add(&TABLE->jpg_fallbacks);
        st = FN(0x406c8d9c, u32 (*)(u32, u32, u64))(slot, mode, j);
        P->jpeg_status = st;
        u32 fault = dispose(p, 20);
        return fault && !st ? 1u : st;
    }
    if (P->scope == M3_SCOPE_RAW_ONLY) {
        nef_ok = nef_card(p, jid, second, 1);
        if (!nef_ok) {
            if (P->M && target_metadata(P->M) && !jpg_secondary)
                add(&TABLE->jpg_fallbacks);
            st = FN(0x406c8d9c, u32 (*)(u32, u32, u64))(slot, mode, j);
            P->jpeg_status = st;
        }
    } else {
        st = native_hebackend_write_raw_jpeg(p, slot, mode, j);
    }
    if (dual && first && P->scope == M3_SCOPE_RAW_ONLY && nef_ok && !P->fault) {
        publish(p, PREPARED);
        
        return 0;
    }
    fault = dispose(p, 20);
    return fault && !st ? 1u : st;
}

/* ---- Admission and geometry helpers ---- */
/* Z8 mode_geometry: C120 frames use the C120 readout only; other HSFC modes
 * must never arrive with C120 dimensions. */
static int mode_geometry(u32 mode, u32 dimensions) {
    return m3_codec_c120(mode) == (dimensions == Z9_C120_DIMS);
}

/* Packet capacity binds the native class. Selected settings are checked
 * independently at admission, before a job can write its private NEF. */
static u32 raw_bytes_for_packet(u32 dimensions, u32 capacity) {
    /* FX: raw-payload threshold selects the class; no capacity upper bound
     * here, the caller enforces n <= 0x2000000.  A capacity below HE bytes is
     * rejected later by n < raw_bytes. */
    if (dimensions == Z9_FX_DIMS)
        return capacity >= M3_HE_STAR_BYTES ? M3_HE_STAR_BYTES : M3_HE_BYTES;
    /* DX: only the HE* capacity is bounded; a capacity below HE bytes is
     * rejected later by n < raw_bytes. */
    if (dimensions == Z9_DX_DIMS) {
        if (capacity > M3_HE_STAR_DX_CAPACITY) return 0;
        return capacity >= M3_HE_STAR_DX_BYTES ? M3_HE_STAR_DX_BYTES : M3_HE_DX_BYTES;
    }
    if (dimensions == Z9_C120_DIMS) {
        /* Z9 C120 E has no per-E record.  Do not use tight upper bounds tied
         * to one pool allocation rounding: accept any capacity that can hold
         * the C120 HE or HE* request.  HE* wins when its request is present. */
        if (capacity >= Z9_C120_HE_STAR_REQUEST)
            return Z9_C120_HE_STAR_BYTES;
        if (capacity >= Z9_C120_HE_REQUEST)
            return Z9_C120_HE_BYTES;
        return 0;
    }
    return 0;
}

/* Resolve crop lo/hi corners from exact dimensions and RAW bytes. */
static int crop_for_dimensions(u32 dimensions, u32 bytes, u32 *lo, u32 *hi) {
    if (dimensions == ((2756u << 16) | 4140u)) {
        if (bytes != Z9_C120_HE_BYTES && bytes != Z9_C120_HE_STAR_BYTES) return 0;
        *lo = Z9_C120_CROP_LO;
        *hi = Z9_C120_CROP_HI;
        return 1;
    }
    if (!bytes || bytes != raw_bytes_for_packet(dimensions, bytes)) return 0;
    u32 w = dimensions & 65535u, h = dimensions >> 16, x = w == 8280u ? 12u : 8u;
    *lo = (8u << 16) | x;
    *hi = ((h - 8u) << 16) | (w - x);
    return 1;
}

/* The accepted DX contract uses native small HE. The default-off full HE
 * experiment is retained for reproducibility: Adobe ignored its DX crop.
 * Native area remains independent of compressed canvas dimensions. */
static int crop_for_area(u32 dimensions, u32 bytes, u32 area, u32 *lo, u32 *hi) {
    if (dimensions == ((2756u << 16) | 4140u))
        return area == 0u && crop_for_dimensions(dimensions, bytes, lo, hi);
    if (area == 0)
        return dimensions == ((5520u << 16) | 8280u) &&
               crop_for_dimensions(dimensions, bytes, lo, hi);
    if (area != 1) return 0;
    if (dimensions == ((3608u << 16) | 5408u)) return crop_for_dimensions(dimensions, bytes, lo, hi);
    if (M3_PROBE_ALLOW_FULL_HE_DX && M3_PROBE_NATIVE_CLASS == 2u && dimensions == ((5520u << 16) | 8280u) &&
        bytes == 17139200u) {
        *lo = (964u << 16) | 1444u;
        *hi = (4556u << 16) | 6836u;
        return 1;
    }
    return 0;
}

/* Per-frame admission gate: M kind, HSFC mode/area and FINE fallback. */
static int target_metadata(u64 m) {
    if (!m || rd32((const void *)(uintptr_t)m) != 3u)
        return 0;
    u32 mode = rd32((const void *)(uintptr_t)(m + Z9_METADATA_RELEASE_MODE_OFF));
    /* C60/C120 support and fallback come from the policy; FINE is rejected ->
     * stock JPEG FINE.  C120 RAW capture does not require stock JPEG-size S at
     * admission time (M+0x298 can be stale on pre-capture/transition frames).
     * With M3_NORMALIZE_C1530_PRIVATE, C15/C30 raw M area may be stale too; the
     * effective area is derived/validated from actual E dimensions in retain().
     * target_allowed() ignores M area for C60/C120, but only C15/C30 replace the
     * stale M area with 0 here; other modes keep the real area. */
#if M3_NORMALIZE_C1530_PRIVATE
    u32 area = m3_codec_mode(mode)
        ? 0u
        : rd32((const void *)(uintptr_t)(m + Z9_METADATA_IMAGE_AREA_OFF));
#else
    u32 area = rd32((const void *)(uintptr_t)(m + Z9_METADATA_IMAGE_AREA_OFF));
#endif
    return Z9_hsfc_target_allowed(mode, area) != 0;
}
