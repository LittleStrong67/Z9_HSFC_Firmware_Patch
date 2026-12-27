/*
 * native_he_backend_write.c - card write, DCF/commit and completion helpers.
 *
 * Owns nef_card(), commit verification, DCF lookup, completion payloads and
 * m3_probe_photo_completion().  Top-level branching stays in
 * native_he_backend.c m3_probe_write().
 */
#include "native_he_backend_common.h"

/* Read DCF state for a file id and release the DCF object.
 * DCF object: +0x70 state; id: native file id. */
u32 dcf_state(u32 id) {
    u64 o = FN(Z9VA_4085D7A0, u64 (*)(u32))(id);
    if (!o) return 0xffffffffu;
    u32 s = rd32((void *)(uintptr_t)(o + 0x70));
    FN(Z9VA_4085D93C, void (*)(u64))(o);
    return s;
}

/*
 * Cancel the pending stock JPEG DCF reservation before any JPEG writer runs.
 *
 * DB_CANCEL (Z9VA_4085DB14) only accepts reservation states {2,3,8}.  Once
 * the stock JPEG writer commits the file (state 1), DB_CANCEL is a no-op and
 * leaves the JPEG behind.  Therefore this must be called at writer entry,
 * before 0x406c8d9c, when the goal is to drop the JPEG member.
 *
 * Returns:
 *   0 - no JPEG reservation existed, or the reservation was cancelled.
 *   1 - the JPEG was already committed/uncancellable, or cancel did not
 *       clear a reservation.
 */
u32 m3_cancel_jpeg_reservation(u32 jid) {
    u32 before = dcf_state(jid);
    if (before == 2u || before == 3u || before == 8u)
        FN(Z9VA_4085DB14, void (*)(u32))(jid);
    u32 after = dcf_state(jid);
    if (after == 2u || after == 3u || after == 8u)
        return 1u;
    /* state 1 (committed), or any other non-empty non-reservation state,
     * cannot be safely removed by DB_CANCEL. */
    if (before != 0u && before != 0xffffffffu &&
        before != 2u && before != 3u && before != 8u)
        return 1u;
    return 0u;
}

/* Verify the native NEF commit after write (bounded diagnostic; original DCF
 * workspace and lock order preserved).
 * probe_state: nid/file_commit_*; DCF object: +0x28 id, +0x70 state,
 * +0x74 inline name buffer, name+0x20 length. */
u32 verify_nef_file_commit(volatile struct probe_state *p) {
    P->file_commit_attempts++;
    P->file_commit_rc = 0xfffffffcu;
    P->file_commit_verified = 0;
    u64 o = FN(Z9VA_4085D7A0, u64 (*)(u32))(P->nid);
    P->file_commit_object = o;
    if (!o) return 0;
    u64 name = FN(Z9VA_4085EEA0, u64 (*)(u64))(o);
    u32 ok = 0;
    if (name == o + 0x74) {
        FN(Z9VA_40860208, void (*)(void))();
        P->file_commit_state_before = rd32((void *)(uintptr_t)(o + 0x70));
        u32 n = rd32((void *)(uintptr_t)(name + 0x20));
        P->file_commit_name_length = n;
        P->file_commit_path = name;
        const u8 *path = (const u8 *)(uintptr_t)name;
        /* Original 408714E0 is an identity C-string getter for this native path.
         * Its 32-byte inline array and length+20 are original consumers, not Z8 ABI. */
        if (get_state(p) == WRITING && rd32((void *)(uintptr_t)(o + 0x28)) == P->nid &&
            P->file_commit_state_before == 1 && n >= 7 && n < 32 && path[n] == 0 &&
            (path[0] == 'A' || path[0] == 'B') && path[1] == ':' && path[2] == '\\' && path[n - 4] == '.' &&
            (path[n - 3] | 32) == 'n' && (path[n - 2] | 32) == 'e' && (path[n - 1] | 32) == 'f') {
            P->file_commit_rc = FN(0x402da25c, u32 (*)(const void *, void *))(
                (const void *)(uintptr_t)name, (void *)(uintptr_t)0xa04acf2dcull);
            if (!P->file_commit_rc) P->file_commit_bytes = rd64((void *)(uintptr_t)(0xa04acf2dcull + 0x218));
            P->file_commit_state_after = rd32((void *)(uintptr_t)(o + 0x70));
            ok = !P->file_commit_rc && P->file_commit_bytes == P->total && P->file_commit_state_after == 1 &&
                 rd32((void *)(uintptr_t)(o + 0x28)) == P->nid && get_state(p) == WRITING;
        }
        FN(Z9VA_40860224, void (*)(void))();
    }
    FN(Z9VA_4085D93C, void (*)(u64))(o);
    P->file_commit_verified = ok;
    return ok;
}

/* Select this card's completion record.  Two-card frames use two independent
 * payload/phase records.  pp: probe_state whose node points to work; work holds
 * completion/completion2 (completion_event: phase, payload[32], native_result). */
static struct completion_event *completion_for(volatile struct probe_state *pp, u32 fid) {
    struct work *w = (void *)(uintptr_t)pp->node;
    u64 job = rd64((const void *)(uintptr_t)G_WRITER_JOB),
        rw = job ? rd64((const void *)(uintptr_t)(job + M3_DUAL_WRITER_RW_OFF)) : 0;
    u32 id0 = rw ? rd32((const void *)(uintptr_t)(rw + M3_DUAL_RW_PRIMARY_ID_OFF)) : 0;
    int second = rw &&
                 rd32((const void *)(uintptr_t)(rw + M3_DUAL_RW_LIST_COUNT_OFF)) ==
                     M3_DUAL_RW_LIST_COUNT &&
                 pp->jid != id0;
    (void)fid;
    return second ? &w->completion2 : &w->completion;
}

/* Publish a captured RAW completion payload through the original dispatcher.
 * c: completion_event (phase 2 -> 3 -> 4, payload[32], native_result);
 * probe_state supplies fault, cancel and WRITING state. */
static int publish_raw_completion_c(volatile struct probe_state *p, struct completion_event *c) {
    u32 ready = 2;
    if (P->fault || cancelled(p) || get_state(p) != WRITING ||
        !__atomic_compare_exchange_n(&c->phase, &ready, 3, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return 0;
    /* Original synchronous callback consumes this card's owned payload before returning. */
    c->native_result = FN(0x406ba6d4, u64 (*)(u32, const void *))(0x041b0002u, c->payload);
    __atomic_store_n(&c->phase, 4, __ATOMIC_RELEASE);
    return !P->fault && !cancelled(p);
}

/* Photo-completion hook: capture RAW-only 0x041b0002 payloads until that
 * card's NEF commit and JPEG cancel join.
 * payload: stock 32-byte payload, first u32 = fid; completion_event: deferred
 * record; probe_state/work link it to the WRITING slot.  Unowned events and
 * RAW+JPEG use the original dispatcher. */
u64 m3_probe_photo_completion(u32 event, const void *payload) {
    if (event == 0x041b0002u && payload && TABLE->magic == 0x334d395au && TABLE->version == 6) {
        u32 fid = rd32(payload);
        u32 nslots = frame_slot_count();
        for (unsigned i = 0; i < nslots; i++) {
            volatile struct probe_state *p = slot_at(i);
            if (!p || get_state(p) != WRITING || P->scope != M3_SCOPE_RAW_ONLY ||
                P->nid != fid || !P->node) continue;
            struct completion_event *c = completion_for(p, fid);
            u32 empty = 0;
            if (!__atomic_compare_exchange_n(&c->phase, &empty, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                u32 phase = __atomic_load_n(&c->phase, __ATOMIC_ACQUIRE);
                if (phase == 4u && rd32(c->payload) != fid)
                    return FN(0x406ba6d4, u64 (*)(u32, const void *))(event, payload);
                if (!P->fault) P->fault = 16;
                return 0;
            }
            copy(c->payload, payload, 32);
            __atomic_store_n(&c->phase, 2, __ATOMIC_RELEASE);
            return 0;
        }
    }
    return FN(0x406ba6d4, u64 (*)(u32, const void *))(event, payload);
}


/* Write, verify and complete one card NEF for the RAW-only/dual path.
 * Dual-card callers are the enabled HSFC modes (C15/C30/C60/C120); secondary
 * selects completion2 from the shared private NEF view.
 * probe_state: jid/nid, register/nef/DCF status, fault; work: job.native_entry;
 * private_M: private NEF metadata view; c: completion_event for deferred payload.
 * RAW-only always cancels this card's JPEG member after the NEF commit is
 * verified (Z9VA_4085DB14(P->jid)).  second selects completion/completion2;
 * notify publishes the deferred RAW completion. */
u32 nef_card(volatile struct probe_state *p, u32 jid, int second, int notify) {
    if (!P->node) {
        P->fault = 21;
        P->nef_status = 0xffffffffu;
        return 0;
    }
    struct work *w = (void *)(uintptr_t)P->node;
    if (!w) {
        P->fault = 21;
        P->nef_status = 0xffffffffu;
        return 0;
    }
    struct completion_event *c = second ? &w->completion2 : &w->completion;
    u32 ent[4], ok = 0x04350080u, card, committed;
    u64 db;
    P->jid = jid;
    P->nid = (jid & ~15u) | 2u;
    /* Rebind the NEF-typed burst series id for whichever card this entry writes;
     * the compose-stage call only covered the primary id. */
    if (!P->private_M ||
        m3_native_raw_burst_reference((void *)(uintptr_t)P->private_M,
                                      M3_NATIVE_METADATA_BYTES, P->jid, P->nid) != M3_BURST_REFERENCE_OK) {
        P->fault = 15;
        P->nef_status = 0xffffffffu;
        return 0;
    }
    wr32((void *)(uintptr_t)(w->job.native_entry + 0x48), P->nid);
    ent[0] = 2;
    ent[1] = 0;
    ent[2] = (u32)P->total;
    ent[3] = (u32)(P->total >> 32);
    card = (P->nid >> 29) & 3u;
    db = card < 2 ? rd64((void *)(uintptr_t)(0xa04ad2038ull + 8ull * card)) : 0;
    if (FN(Z9VA_408786C4, u32 (*)(u64, u32, u32))(0xa04ad1f30ull, 0xc8, 10) == ok) {
        P->register_rc = db ? FN(Z9VA_4086318C, u32 (*)(u64, u32, const void *))(db, P->jid, ent)
                            : 0xffffffffu;
        if (P->register_rc == ok) FN(Z9VA_40867768, void (*)(u32))(1);
        FN(Z9VA_40878744, u32 (*)(u64))(0xa04ad1f30ull);
    } else
        P->register_rc = 0xfffffffeu;
    if (P->register_rc != ok) {
        P->nef_status = 0xffffffffu;
        /* RAW-only cannot write/cancel its JPEG member without NEF registration. */
        if (!P->fault) P->fault = 10;
        return 0;
    }
    P->jpeg_status = 0xfffffffdu;
    P->nef_status = FN(0x406c8d9c, u32 (*)(u32, u32, void *))(0, 1, w->job.native_entry + 0x48);
    P->after_nef_state = dcf_state(P->nid);
    P->file_commit_verified = 0;
    committed = !P->nef_status && P->after_nef_state == 1 && verify_nef_file_commit(p);
    /* RAW-only: cancel this card's JPEG member only after the NEF commit is
     * verified.  Z9VA_4085DB14(P->jid) performs the native DCF cancel; then read
     * back the JPEG/NEF DCF states and count the cancel call. */
    if (committed) {
        FN(Z9VA_4085DB14, void (*)(u32))(P->jid);
        P->DCF_cancel_calls++;
        P->DCF_cancel_state = dcf_state(P->jid);
        P->NEF_after_cancel = dcf_state(P->nid);
        P->after_jpeg_state = P->DCF_cancel_state;
    }
    if (P->nef_status || P->after_nef_state != 1 || !committed || !P->DCF_cancel_calls ||
        P->DCF_cancel_state == 2 || P->DCF_cancel_state == 3 || P->DCF_cancel_state == 8 ||
        P->NEF_after_cancel != 1) {
        /* DB_ADD(P->nid) succeeded but this NEF is not committed.  Cancel the
         * NEF reservation before the stock JPEG fallback, otherwise the card
         * keeps a DCF entry nobody writes (X).  A committed NEF is never
         * cancelled here; a JPEG-cancel failure is fault9 and must keep its
         * valid NEF. */
        if (!committed) {
            FN(Z9VA_4085DB14, void (*)(u32))(P->nid);
            (void)dcf_state(P->nid);
        }
        P->fault = committed ? 9 : 11;
        return 0;
    }
    if (notify && !publish_raw_completion_c(p, c) && !P->fault) P->fault = 16;
    if (!P->nef_status) add(&TABLE->raw_writes);
    if (P->file_commit_verified) add(&TABLE->file_commits);
    return 1;
}

/* Reserved RAW+JPEG compatibility writer (option 2/4; current stock HSFC menu
 * does not produce these options).  probe_state: jid/nid, total, statuses,
 * fault, file_commit_*; work: job.native_entry; DCF object: state/commit.
 * Returns the original writer status st. */
u32 native_hebackend_write_raw_jpeg(volatile struct probe_state *p, u32 slot, u32 mode, u64 j) {
    struct work *w = (void *)(uintptr_t)P->node;
    u32 ent[4] = {2, 0, (u32)P->total, (u32)(P->total >> 32)}, ok = 0x04350080u;
    u64 db;
    u32 card;
    u32 st = FN(0x406c8d9c, u32 (*)(u32, u32, u64))(slot, mode, j);
    P->jpeg_status = st;
    P->after_jpeg_state = 0xffffffffu;
    card = (P->jid >> 29) & 3u;
    db = card < 2 ? rd64((void *)(uintptr_t)(0xa04ad2038ull + 8ull * card)) : 0;
    if (FN(Z9VA_408786C4, u32 (*)(u64, u32, u32))(0xa04ad1f30ull, 0xc8, 10) == ok) {
        P->register_rc = db ? FN(Z9VA_4086318C, u32 (*)(u64, u32, const void *))(db, P->jid, ent)
                            : 0xffffffffu;
        if (P->register_rc == ok) FN(Z9VA_40867768, void (*)(u32))(1);
        FN(Z9VA_40878744, u32 (*)(u64))(0xa04ad1f30ull);
    } else
        P->register_rc = 0xfffffffeu;
    if (P->register_rc == ok) {
        P->nef_status = FN(0x406c8d9c, u32 (*)(u32, u32, void *))(0, 1, w->job.native_entry + 0x48);
        P->after_nef_state = dcf_state(P->nid);
        if (P->nef_status || P->after_nef_state != 1 || !verify_nef_file_commit(p)) P->fault = 11;
    } else
        P->nef_status = 0xffffffffu;
    if (!P->nef_status) add(&TABLE->raw_writes);
    if (P->file_commit_verified) add(&TABLE->file_commits);
    return st;
}
