/*
 * native_he_backend_common.h - shared ABI, constants, state helpers and pure
 * predicates for the split HE backend modules.
 *
 * End-to-end flow: see native_he_backend.c.
 */
#ifndef NATIVE_HEBACKEND_COMMON_H
#define NATIVE_HEBACKEND_COMMON_H
#include <stddef.h>
#include <stdint.h>
#include "stock_nef_job.h"
#include "native_burst_reference.h"
#include "z9_target_vas.h"
#include "native_live_settings.h"
#include "native_runtime_layout.h"
#include "debug_menu/z9_debug.h"
#include "native_codec_geometry.h"
#include "native_auxiliary_gate.h"

/* HSFC policy: FINE falls back to stock FINE; RAW (original HSFC NORMAL) takes the custom RAW path.
 * target_metadata() is the per-frame admission gate; policy details live in
 * live_setting/native_hsfc_policy.c. */
/* Dual-card constants: only role 1 (RAW+RAW) is a two-card frame;
 * roles 2/3 stay on the single-card path. */
#define G_WRITER_JOB                 0xa03d63b58ull /* primary writer job pointer */
#define G_ROLE                       0xa04af1104ull /* secondary-slot role (DS 0x06000689) */
#define G_PRIMARY                    0xa04af1108ull /* primary slot (DS 0x02000688) */
#define M3_DUAL_ROLE_SINGLE          0u
#define M3_DUAL_ROLE_RAW_RAW         1u
#define M3_DUAL_ROLE_RAW_JPEG        2u
#define M3_DUAL_ROLE_JPEG_JPEG       3u
#define M3_DUAL_PRIMARY_CF           0u
#define M3_DUAL_PRIMARY_SD           1u
#define M3_DUAL_WRITER_BUSY_OFF      0x04u
#define M3_DUAL_WRITER_RW_OFF        0x18u
#define M3_DUAL_WRITER_ENTRIES_OFF   0xbcu
#define M3_DUAL_ENTRY_COUNT_BOTH     2u   /* primary job sees both card entries */
#define M3_DUAL_ENTRY_COUNT_SECOND   1u   /* secondary job sees its remaining entry */
#define M3_DUAL_RW_LIST_COUNT_OFF    0x14u
#define M3_DUAL_RW_PRIMARY_COUNT_OFF 0x18u
#define M3_DUAL_RW_PRIMARY_ID_OFF    0x1cu
#define M3_DUAL_RW_SECONDARY_COUNT_OFF 0x24u
#define M3_DUAL_RW_SECONDARY_ID_OFF  0x28u
#define M3_DUAL_RW_SECONDARY_FLAGS_OFF 0x38u
#define M3_DUAL_RW_LIST_COUNT        2u   /* two one-entry card lists */
#define M3_DUAL_RW_PRIMARY_COUNT     1u
#define M3_DUAL_RW_SECONDARY_COUNT   1u
#define M3_DUAL_RW_SECONDARY_FLAGS   0u
#define M3_DUAL_SLOT_SHIFT          29u   /* primary-slot bit in each entry id */
#define M3_DUAL_ID_FLAG_MASK        15u   /* low entry flags must be clear */
#define M3_SCOPE_RAW_JPEG           1u    /* ordinary RAW+JPEG frame */
#define M3_SCOPE_RAW_ONLY           2u    /* RAW-only frame; dual is forced to this */
/* RAW+RAW frames of all enabled HSFC modes (C15/C30/C60/C120) enter the
 * original dual path.  RAW+JPG remains a single-card path (role 2); it is not
 * part of this helper. */
static inline int dual_mode_allowed(uint32_t rel) {
    if (m3_codec_mode(rel) || m3_codec_c60(rel) || m3_codec_c120(rel)) return 1;
    return 0;
}
/* Fault code documented in docs/fault-codes.md as C120_NEF_PATCH_FAIL. */
#define Z9_FAULT_C120_NEF_PATCH_FAIL 19u

/* Dual path: primary writes its NEF and keeps PREPARED for the secondary;
 * both publish their own completion.  Role/primary are read at write time. */
static inline int two_card_frame(uint64_t rw, uint32_t pri, uint32_t *id0, uint32_t *id1);
#ifndef M3_VIRTUAL_NRMAP
#define M3_VIRTUAL_NRMAP 0
#endif
#ifndef M3_VIRTUAL_NRMAP_VALUE
#define M3_VIRTUAL_NRMAP_VALUE 0
#endif
_Static_assert(M3_VIRTUAL_NRMAP == 0 || M3_VIRTUAL_NRMAP == 1, "Virtual Nrmap switch must be boolean");
_Static_assert(M3_VIRTUAL_NRMAP_VALUE == 0 || M3_VIRTUAL_NRMAP_VALUE == 128,
               "Unqualified virtual Nrmap value");
#if M3_VIRTUAL_NRMAP
#include "native_virtual_nrmap.h"
#endif
#include "native_c120_nef.h"
/* Only the owned NEF metadata view changes. Capture/JPEG, native release,
 * packet layout and burst identity remain attached to their original frame. */
#ifndef M3_NEF_S_KIND
#define M3_NEF_S_KIND 0
#endif
_Static_assert(M3_NEF_S_KIND == 0 || M3_NEF_S_KIND == 1, "NEF kind switch must be boolean");
#ifndef M3_PROBE_RAW_ONLY
#define M3_PROBE_RAW_ONLY 0
#endif
#ifndef M3_PROBE_RAW_BYTES
#define M3_PROBE_RAW_BYTES 17139200u
#endif
#ifndef M3_PROBE_NATIVE_CLASS
#define M3_PROBE_NATIVE_CLASS 2u
#endif
_Static_assert((M3_PROBE_RAW_BYTES == 17139200u && M3_PROBE_NATIVE_CLASS == 2u) ||
                   (M3_PROBE_RAW_BYTES == 28565504u && M3_PROBE_NATIVE_CLASS == 4u),
               "Unsupported native HE class/length pair");
#ifndef FN
#define FN(a, t) ((t)(uintptr_t)(a))
#endif
typedef uint64_t u64;
typedef uint32_t u32;
typedef uint8_t u8;

/* Little-endian unaligned 32-bit read. */
static inline u32 rd32(const void *p) {
    const u8 *s = p;
    return (u32)s[0] | (u32)s[1] << 8 | (u32)s[2] << 16 | (u32)s[3] << 24;
}
/* Little-endian unaligned 64-bit read. */
static inline u64 rd64(const void *p) { return rd32(p) | (u64)rd32((const u8 *)p + 4) << 32; }
/* Little-endian 32-bit write. */
static inline void wr32(void *p, u32 v) {
    u8 *s = p;
    for (unsigned i = 0; i < 4; i++)
        s[i] = (u8)(v >> (8 * i));
}
/* Little-endian 64-bit write. */
static inline void wr64(void *p, u64 v) {
    wr32(p, (u32)v);
    wr32((u8 *)p + 4, (u32)(v >> 32));
}
/* Byte copy for backend buffers. */
static inline void copy(void *d, const void *s, size_t n) {
    u8 *a = d;
    const u8 *b = s;
    for (size_t i = 0; i < n; i++)
        a[i] = b[i];
}
/* Zero a backend buffer. */
static inline void zero(void *p, size_t n) {
    u8 *s = p;
    for (size_t i = 0; i < n; i++)
        s[i] = 0;
}

/* 32-byte completion payload; kept until the writer/commit/cancel checks join. */
struct completion_event {
    u32 phase;
    u8 payload[32];
    u64 native_result;
};
struct work {
    u8 R[0x7a0], Y[0x300];
    struct m3_stock_nef_job job;
    struct completion_event completion;
    struct completion_event completion2;
    u8 auxiliary8[0x22200 + 63];
};
struct probe_state {
    u32 magic, version, state, terminal, retained, rejected, prepared, composed;
    u32 register_rc, jpeg_status, nef_status, adapter_rc, jid, nid, counter, sequence;
    u64 R, E, M, data, allocation, node, header, total;
    u32 before_state, after_jpeg_state, after_nef_state, fault, header_capacity, raw_bytes;
    u32 native_cancel, release_count, initialization_class, scope;
    u32 attempts, invalid_reason, last_capacity, last_format, last_bits, last_dimensions;
    u64 last_base, last_data;
    u32 DCF_cancel_calls, DCF_cancel_state, NEF_after_cancel;
    u32 file_commit_attempts, file_commit_rc, file_commit_state_before, file_commit_state_after;
    u64 file_commit_bytes, file_commit_object, file_commit_path;
    u32 file_commit_verified, file_commit_name_length;
    u32 cancel_requested, slot;
    u64 generation, control;
    u64 private_M;
    u32 private_M_release_rc, private_M_released;
};
enum {
    FREE = 0,
    CLAIMING = 1,
    HELD = 2,
    PREPARED = 3,
    WRITING = 4,
    DONE = 5,
    COMPOSING = 6,
    DISPOSING = 7,
    SAMPLING = 8
};
#define FRAME_INLINE_SLOTS 25u   /* inline slots in the two startup-owned pages */
#define FRAME_SLOTS 48u           /* 25 inline + 23 native-allocator extension slots */
struct frame_table {
    u32 magic, version, slots, next_slot, retain_calls, retained, overflow, duplicates;
    u32 compose_calls, composed, write_calls, raw_writes, file_commits, freed, cancel_requests, faults;
    u32 missing_HE_writes, unmatched_free, active, peak, identity_conflicts,
        private_M_allocated, private_M_freed;
    /* Former reserved[7]: seven u32 fields, same offsets/size. */
    u32 slot_ext_lo, slot_ext_hi, slot_ext_init_state;
    u32 cached_mode;                /* applied HSFC release mode frozen while Fn Recall switches modes mid-burst */
    u32 cached_mode_valid;          /* 1 = cached_mode populated */
    u32 jpg_fallbacks;              /* stock JPG fallback writer calls for HSFC custom targets */
    u32 layout_spare2;              /* padding only: never read or written */
    u64 next_generation;
    struct probe_state frames[FRAME_INLINE_SLOTS];
};
#define TABLE ((volatile struct frame_table *)(uintptr_t)M3_FRAME_STATE_ADDRESS)
#define M3_CACHE_VALID_MODE   1u
#define P p
/* 48-slot build: slots 0..24 are inline in the two 4KiB pages; slots 25..47
 * come from one native-allocator block (23 * 312 = 7,176 B).  slot_ext_lo/hi
 * hold the extension pointer; slot_ext_init_state is the atomic init state
 * (0=uninitialized, 1=allocating, 2=done).  If allocation fails the table
 * stays at 25 inline slots. */
static inline u64 slot_ext_va(void) {
    u32 lo = __atomic_load_n(&TABLE->slot_ext_lo, __ATOMIC_RELAXED);
    u32 hi = __atomic_load_n(&TABLE->slot_ext_hi, __ATOMIC_RELAXED);
    return ((u64)hi << 32) | (u64)lo;
}
static inline u32 frame_slot_count(void) {
    u32 s = __atomic_load_n(&TABLE->slots, __ATOMIC_ACQUIRE);
    return (s >= FRAME_INLINE_SLOTS && s <= FRAME_SLOTS) ? s : FRAME_INLINE_SLOTS;
}
static inline volatile struct probe_state *slot_at(u32 i) {
    if (i < FRAME_INLINE_SLOTS) return &TABLE->frames[i];
    if (i >= FRAME_SLOTS) return (volatile struct probe_state *)0;
    u64 ext = slot_ext_va();
    if (!ext) return (volatile struct probe_state *)0;
    return (volatile struct probe_state *)(uintptr_t)(ext + (u64)(i - FRAME_INLINE_SLOTS) * sizeof(struct probe_state));
}

/* Publish active/peak/overflow slot counters to the debug ring.
 * Compile-time switch: non-debug builds get an empty macro so no argument
 * loads, function body or call-site code is emitted. */
#if defined(WITH_Z9_DEBUG_MENU) && WITH_Z9_DEBUG_MENU
static inline void debug_slots(void) {
    Z9_DEBUG_SLOT_UPDATE(__atomic_load_n(&TABLE->active, __ATOMIC_RELAXED),
                         __atomic_load_n(&TABLE->peak, __ATOMIC_RELAXED),
                         __atomic_load_n(&TABLE->overflow, __ATOMIC_RELAXED),
                         frame_slot_count());
}
#else
#define debug_slots() ((void)0)
#endif
/* Emit one backend fault event with slot identity. */
static inline void debug_fault(u32 fault, volatile struct probe_state *p) {
    (void)fault; (void)p;
    Z9_DEBUG_EMIT(Z9_DEBUG_CODE(Z9_DEBUG_SUB_BACKEND, Z9_DEBUG_EV_BACKEND_FAULT),
                  Z9_DEBUG_SEV_ERROR, fault,
                  ((u32)p->scope << 8) | (p->slot & 0xffu),
                  (u32)(p->generation & 0xffffffffu));
}

_Static_assert(sizeof(struct frame_table) == M3_FRAME_STATE_LIMIT &&
               offsetof(struct frame_table, frames) + FRAME_INLINE_SLOTS * sizeof(struct probe_state) == M3_FRAME_STATE_LIMIT,
               "25 inline slots must fill 0x1ef8 bytes");
_Static_assert(offsetof(struct frame_table, frames) == 128 && sizeof(struct probe_state) == 312,
               "Existing native observer ABI changed");
/* Relaxed counter increment for backend diagnostics. */
static inline void add(volatile u32 *p) { __atomic_fetch_add(p, 1, __ATOMIC_RELAXED); }
#define CANCEL_FLAG 0x100ull
/* Atomic acquire load of a slot control word. */
static inline u64 control(volatile struct probe_state *p) {
    return __atomic_load_n(&P->control, __ATOMIC_ACQUIRE);
}
/* Current slot state (low 8 bits). */
static inline u32 get_state(volatile struct probe_state *p) { return (u32)(control(p) & 255); }
/* True when the slot control word has CANCEL_FLAG. */
static inline int cancelled(volatile struct probe_state *p) { return !!(control(p) & CANCEL_FLAG); }
/* Publish a slot state into both state and control word. */
static inline void publish(volatile struct probe_state *p, u32 s) {
    __atomic_store_n(&P->state, s, __ATOMIC_RELAXED);
    u64 old = control(p), next;
    do {
        next = (old & ~255ull) | s;
    } while (!__atomic_compare_exchange_n(&P->control, &old, next, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
}
/* Compare-and-set a slot state transition. */
static inline int claim(volatile struct probe_state *p, u32 from, u32 to) {
    u64 old = control(p);
    if ((old & 255) != from) return 0;
    if (!__atomic_compare_exchange_n(&P->control, &old, (old & ~255ull) | to, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return 0;
    __atomic_store_n(&P->state, to, __ATOMIC_RELEASE);
    return 1;
}
/* True for a slot state that still owns resources. */
static inline int active(u32 s) { return s != FREE && s != DONE; }

/* Pure frame/dual helpers shared by main and write modules. */
/* Match R/E/M plus counter/sequence against a probe slot. */
static inline int same_frame(volatile struct probe_state *p, u64 r) {
    if (!r || !P->M) return 0; /* corrupt/missing frame identity: never dereference */
    return r == P->R && rd64((void *)(uintptr_t)(r + 0x748)) == P->E &&
           rd64((void *)(uintptr_t)(r + 0x790)) == P->M &&
           rd32((void *)(uintptr_t)(P->M + 0x250c)) == P->counter &&
           rd32((void *)(uintptr_t)(P->M + 0x120)) == P->sequence;
}

/* Validate the RAW+RAW two-card writer shape and return both entry ids. */
static inline int two_card_frame(u64 rw, u32 pri, u32 *id0, u32 *id1) {
    u32 a, b;
    if (!rw || pri > M3_DUAL_PRIMARY_SD) return 0;
    if (rd32((const void *)(uintptr_t)(rw + M3_DUAL_RW_LIST_COUNT_OFF)) != M3_DUAL_RW_LIST_COUNT) return 0;
    if (rd32((const void *)(uintptr_t)(rw + M3_DUAL_RW_PRIMARY_COUNT_OFF)) !=
        M3_DUAL_RW_PRIMARY_COUNT) return 0;
    if (rd32((const void *)(uintptr_t)(rw + M3_DUAL_RW_SECONDARY_COUNT_OFF)) !=
        M3_DUAL_RW_SECONDARY_COUNT) return 0;
    if (rd32((const void *)(uintptr_t)(rw + M3_DUAL_RW_SECONDARY_FLAGS_OFF)) !=
        M3_DUAL_RW_SECONDARY_FLAGS) return 0;
    a = rd32((const void *)(uintptr_t)(rw + M3_DUAL_RW_PRIMARY_ID_OFF));
    b = rd32((const void *)(uintptr_t)(rw + M3_DUAL_RW_SECONDARY_ID_OFF));
    if ((a & M3_DUAL_ID_FLAG_MASK) || (b & M3_DUAL_ID_FLAG_MASK)) return 0;
    if ((a >> M3_DUAL_SLOT_SHIFT) != pri || (b >> M3_DUAL_SLOT_SHIFT) != (pri ^ 1u)) return 0;
    *id0 = a;
    *id1 = b;
    return 1;
}

/* Result of acquiring one probe_state slot, in original overflow-event order. */
enum native_hebackend_slot_result {
    NATIVE_HEBACKEND_SLOT_OK = 0,
    NATIVE_HEBACKEND_SLOT_INIT_FAILED = 1,
    NATIVE_HEBACKEND_SLOT_NONE = 2
};

/* ---- cross-module prototypes ---- */
u32 m3_probe_retain(u64 r);
void m3_probe_compose(u64 task, u64 r, u64 j, u32 original_mode);
u32 m3_probe_write(u32 slot, u32 mode, u64 j, u64 r);
u64 m3_probe_photo_completion(u32 event, const void *payload);
void m3_probe_native_free(u64 e);
/* resource module */
u64 native_hebackend_work_alloc(void);
u64 native_hebackend_private_m_alloc(void);
void native_hebackend_private_m_copy(u64 dst, u64 src);
void initialize_table(void);
int initialize_frame(volatile struct probe_state *p, u32 slot);
u32 dispose(volatile struct probe_state *p, u32 terminal);
enum native_hebackend_slot_result native_hebackend_slot_acquire(volatile struct probe_state **out);
/* write module */
u32 dcf_state(u32 id);
u32 m3_cancel_jpeg_reservation(u32 jid);
u32 verify_nef_file_commit(volatile struct probe_state *p);
u32 nef_card(volatile struct probe_state *p, u32 jid, int second, int notify);
u32 native_hebackend_write_raw_jpeg(volatile struct probe_state *p, u32 slot, u32 mode, u64 j);

#endif /* NATIVE_HEBACKEND_COMMON_H */
