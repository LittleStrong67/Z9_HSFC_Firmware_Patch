/*
 * native_he_backend_resource.c - resource ownership and frame-slot lifecycle.
 *
 * Owns work/private-M allocation helpers, slot state helpers, dispose() and the
 * native E-free observer.  End-to-end flow: see native_he_backend.c.
 */
#include "native_he_backend_common.h"
#include "native_hsfc_policy.h"


/* Allocate and zero one owned work block (struct work). */
u64 native_hebackend_work_alloc(void) {
    u64 w = (u64)(uintptr_t)FN(0x40d30458, void *(*)(u32, u32))(sizeof(struct work), 0);
    if (!w) return 0;
    zero((void *)(uintptr_t)w, sizeof(struct work));
    return w;
}

/* Allocate the owned private M metadata view via the stock allocator. */
u64 native_hebackend_private_m_alloc(void) {
    return FN(0x4104cc68, u64 (*)(u32, u32))(1, 1);
}

/* Copy the native M metadata view into the owned private M. */
void native_hebackend_private_m_copy(u64 dst, u64 src) {
    FN(0x4104cec4, void (*)(u64, u64))(dst, src);
}


/* Establish frame_table (TABLE): magic, version and slot count.
 * 48-slot build: allocate 23 extra probe_state slots (7,176 B) once from the
 * native allocator.  The 25 inline slots in the two fixed pages remain the
 * fallback if allocation fails.  slot_ext_init_state is an atomic init state
 * (0=uninitialized, 1=allocating, 2=done) so two threads cannot both allocate
 * or observe a half-written extension pointer. */
void initialize_table(void) {
    /* Fast path: the table is fully initialized once magic/version/slots are
     * published.  m3_probe_retain() calls this for every retained frame;
     * avoid rewriting header fields and debug_slots on the hot path. */
    u32 slots = __atomic_load_n(&TABLE->slots, __ATOMIC_ACQUIRE);
    if ((slots == FRAME_INLINE_SLOTS || slots == FRAME_SLOTS) &&
        __atomic_load_n(&TABLE->magic, __ATOMIC_ACQUIRE) == 0x334d395au &&
        __atomic_load_n(&TABLE->version, __ATOMIC_ACQUIRE) == 6u)
        return;
    u32 state = __atomic_load_n(&TABLE->slot_ext_init_state, __ATOMIC_ACQUIRE);
    if (state == 0u) {
        u32 expected = 0u;
        if (__atomic_compare_exchange_n(&TABLE->slot_ext_init_state, &expected, 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            const u32 bytes = (FRAME_SLOTS - FRAME_INLINE_SLOTS) * (u32)sizeof(struct probe_state);
            void *ext = FN(0x40d30458, void *(*)(u32, u32))(bytes, 0);
            u64 va = 0;
            if (ext) {
                zero((void *)(uintptr_t)ext, bytes);
                va = (u64)(uintptr_t)ext;
            }
            __atomic_store_n(&TABLE->slot_ext_lo, (u32)va, __ATOMIC_RELAXED);
            __atomic_store_n(&TABLE->slot_ext_hi, (u32)(va >> 32), __ATOMIC_RELAXED);
            __atomic_store_n(&TABLE->slot_ext_init_state, 2u, __ATOMIC_RELEASE);
            state = 2u;
        }
    }
    /* Another thread may be performing the one-time allocation; reload after
     * a failed CAS (the local state may still be 0) before waiting. */
    state = __atomic_load_n(&TABLE->slot_ext_init_state, __ATOMIC_ACQUIRE);
    while (state == 1u)
        state = __atomic_load_n(&TABLE->slot_ext_init_state, __ATOMIC_ACQUIRE);
    TABLE->magic = 0x334d395au;
    TABLE->version = 6;
    __atomic_store_n(&TABLE->slots, state == 2u && slot_ext_va() ? FRAME_SLOTS : FRAME_INLINE_SLOTS,
                     __ATOMIC_RELEASE);
    debug_slots();
}

#if M3_BACKEND_MODE_CACHE
/* 1 while any retained HSFC frame is still in HELD/COMPOSING/PREPARED/WRITING.
 * Reads only the startup-zeroed active counter; full slot-table initialization
 * is performed later by m3_probe_retain(), so callers do not need to initialize
 * TABLE just to query busy/mode cache. */
static inline u32 m3_probe_busy(void)
{
    /* Only retained C frames; pre-capture buffer units are handled by stock. */
    return __atomic_load_n(&TABLE->active, __ATOMIC_ACQUIRE) != 0u;
}

/*
 * Backend HSFC release-mode cache - the ONLY cached setting in backend.
 *
 * Why mode is cached:
 *   Fn Recall added HSFC release modes (C15/C30/C60/C120) alongside the stock
 *   CH/CL/S modes, so a user can switch release mode quickly - deliberately or
 *   accidentally - while retained HSFC frames are still being generated and
 *   written.  Re-reading live G_MODE for those in-flight frames can make the
 *   backend's applied-mode identity / READY_MARGIN checks see a different mode
 *   than the one that admitted the burst, rejecting or misclassifying frames
 *   (FINE JPG fallback or worse image errors).  Freezing the applied mode while
 *   TABLE->active != 0 keeps those checks bound to the burst's mode.  Grade is
 *   intentionally NOT cached: a live grade change may fall back to stock FINE
 *   JPG, which is acceptable.
 *
 * Default policy (M3_BACKEND_MODE_CACHE=1):
 *   - Idle (TABLE->active == 0): read G_MODE applied latch and refresh cached_mode.
 *   - Busy (TABLE->active != 0, at least one retained C-mode frame): return cached_mode.
 *   - After all retained C frames drain (active == 0), next backend read refreshes.
 *   - GUI/HUD/DCF display reads keep using the stock applied/getter state.
 *   - Grade, G_RAWREC, photo state, image area, card role/primary and
 *     pre-capture buffer units are NOT cached here; backend trusts their
 *     live/applied values.  A live grade change may fall back to stock JPG.
 */
u32 Z9_hsfc_backend_mode_value(void)
{
    /* Frame-table header/cache fields are startup-zeroed; avoid full table
     * initialization on every mode read.  initialize_table() runs at the
     * first retained frame and deliberately does not clear the mode cache. */
    u32 valid = __atomic_load_n(&TABLE->cached_mode_valid, __ATOMIC_ACQUIRE);
    if (m3_probe_busy() && (valid & 1u))
        return __atomic_load_n(&TABLE->cached_mode, __ATOMIC_ACQUIRE);
    uint32_t mode = Z9_HSFC_APPLIED_MODE_VALUE();
    __atomic_store_n(&TABLE->cached_mode, mode, __ATOMIC_RELEASE);
    if (!(valid & 1u))
        __atomic_store_n(&TABLE->cached_mode_valid, M3_CACHE_VALID_MODE, __ATOMIC_RELEASE);
    return mode;
}
#endif

/* Initialize one probe_state slot and publish CLAIMING after its identity
 * fields; returns 0 if the 32-bit generation is exhausted. */
int initialize_frame(volatile struct probe_state *p, u32 slot) {
    /* Keep CLAIMING published until every identity field has been initialized. */
    volatile u8 *b = (volatile u8 *)p;
    for (unsigned i = 0; i < sizeof *p; i++)
        if ((i < 8 || i >= 12) && (i < offsetof(struct probe_state, control) ||
                                   i >= offsetof(struct probe_state, control) + sizeof P->control))
            b[i] = 0;
    P->slot = slot;
    P->generation = __atomic_add_fetch(&TABLE->next_generation, 1, __ATOMIC_RELAXED);
    if (P->generation > 0xffffffffull) {
        publish(p, DONE);
        return 0;
    }
    __atomic_store_n(&P->control, (P->generation << 32) | CLAIMING, __ATOMIC_RELEASE);
    return 1;
}

/* Acquire one FREE/DONE probe_state slot, claim it CLAIMING and initialize it.
 * Returns OK with *out set, INIT_FAILED on generation exhaustion, or NONE when
 * no slot is free.  No field fill, counters, publish or live retirement
 * happen here; the caller handles frame semantics from the result. */
enum native_hebackend_slot_result
native_hebackend_slot_acquire(volatile struct probe_state **out) {
    *out = 0;
    u32 n = frame_slot_count();
    u32 first = __atomic_fetch_add(&TABLE->next_slot, 1, __ATOMIC_RELAXED) % n;
    for (unsigned j = 0; j < n; j++) {
        unsigned i = (first + j) % n;
        volatile struct probe_state *p = slot_at(i);
        if (!p) continue;
        u32 st = get_state(p);
        if ((st != FREE && st != DONE) || !claim(p, st, CLAIMING)) continue;
        if (!initialize_frame(p, i))
            return NATIVE_HEBACKEND_SLOT_INIT_FAILED;
        *out = p;
        return NATIVE_HEBACKEND_SLOT_OK;
    }
    return NATIVE_HEBACKEND_SLOT_NONE;
}

/* Release header/M/work/E in order, then publish DONE.
 * probe_state: R/E, private_M, header, node, fault/terminal, control;
 * E link lives at R+0x748; E is freed last. */
u32 dispose(volatile struct probe_state *p, u32 terminal) {
    /* Never make a slot reusable until native free and private cleanup return.
     * DISPOSING also prevents a duplicate native cancellation from double-free. */
    u64 e = P->E, r = P->R, h = P->header, node = P->node;
    P->terminal = terminal;
    publish(p, DISPOSING);
    P->cancel_requested = cancelled(p);
    P->native_cancel = P->cancel_requested;
    if (P->cancel_requested && !P->fault) P->fault = 12;
    P->header = 0;
    P->node = 0;
    if (h) {
        FN(0x41052f20, void (*)(u64))(h);
        /* Stock releases the NEF preview header and then signals the 0x2F
         * preview-source event (0x40D2FCDC(event, 0x20)); 0x41052F20 does not
         * signal it itself.  Without this set, our preview_source_wait_retry()
         * never wakes after our own header is released and times out to
         * fault4. */
        FN(0x40d2fcdc, void (*)(u64, u32))(0xa03d5fe3cull, 0x20u);
    }
    if (P->private_M && !P->private_M_released) {
        P->private_M_release_rc = FN(0x4104d084, u32 (*)(u64))(P->private_M);
        if (!(P->private_M_release_rc & 1)) {
            /* Failed owned-M release is not a reusable DONE slot. Preserve its work
             * and retained E for diagnosis rather than losing the only ownership. */
            P->node = node;
            P->fault = 13;
            add(&TABLE->faults);
            
            return 13;
        }
        P->private_M_released = 1;
        add(&TABLE->private_M_freed);
    }
    if (node) FN(0x40d30498, void (*)(void *))((void *)(uintptr_t)node);
    if (e) {
        if (!P->cancel_requested && r && rd64((void *)(uintptr_t)(r + 0x748)) == e)
            wr64((void *)(uintptr_t)(r + 0x748), 0);
        P->release_count++;
        FN(0x4104d0c0, void (*)(u64))(e);
        add(&TABLE->freed);
    }
    if (P->fault) add(&TABLE->faults);
    P->cancel_requested = cancelled(p);
    P->native_cancel = P->cancel_requested;
    u32 fault = P->fault;
    __atomic_fetch_sub(&TABLE->active, 1, __ATOMIC_RELAXED);
    debug_slots();
    if (fault) debug_fault(fault, p);
    m3_live_retire();
    publish(p, DONE);
    if (fault) {
        
    }
    return fault;
}

/* Native E-free observer: mark cancellation and clean HELD/PREPARED slots.
 * e: freed E; matches probe_state.E and R+0x748; frame_table slots are scanned;
 * COMPOSING/WRITING/DISPOSING owners must join before E is released. */
void m3_probe_native_free(u64 e) {
    /* COMPOSING/WRITING/DISPOSING owner must join before E/private buffers are
     * freed. Full native M/R cancellation ownership remains a separate gate.
     * Epoch-qualified control CAS cannot cancel a subsequently reused slot. */
    u32 n = frame_slot_count();
    for (unsigned i = 0; i < n; i++) {
        volatile struct probe_state *p = slot_at(i);
        if (!p) continue;
        u64 observed = control(p);
        u32 st = (u32)(observed & 255);
        if (!active(st) || st == CLAIMING || P->E != e) continue;
        u64 epoch = observed >> 32;
        add(&TABLE->cancel_requests);
        for (;;) {
            if ((observed >> 32) != epoch || !active((u32)(observed & 255))) return;
            st = (u32)(observed & 255);
            u64 next = observed | CANCEL_FLAG;
            if (st == HELD || st == PREPARED) next = (next & ~255ull) | DISPOSING;
            if (!__atomic_compare_exchange_n(&P->control, &observed, next, 0,
                                             __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                continue;
            if (st == HELD || st == PREPARED) dispose(p, 30);
            return;
        }
    }
    add(&TABLE->unmatched_free);
    FN(0x4104d0c0, void (*)(u64))(e);
}
