/* Fixed linear debug log for the Z9 debug-menu build.
 * 7 event entries are written in order; once full new events are dropped and
 * only the total T and lost L counters advance.  The SLOT summary is row 0, so
 * 7 events + summary = the 8 Debug-page rows.  Storage is the tail of the 4KiB
 * HSFC menu state page; no IPC, malloc, filesystem or DCF access is involved.
 */
#include <stdint.h>
#include <stddef.h>
#include "z9_debug.h"
#include "native_runtime_layout.h"
#include "z9_definitions.h"
#include "native_he_backend_common.h"

_Static_assert(Z9_DEBUG_LOG_OFFSET + sizeof(struct z9_debug_log) <= Z9_PAGE_BYTES,
               "debug log exceeds menu page tail");
_Static_assert(sizeof(struct z9_debug_entry) == 20u, "debug entry ABI");
_Static_assert(sizeof(struct z9_debug_log) == Z9_DEBUG_LOG_BYTES, "debug log ABI");

/* Per-domain in-flight trace depth (0=slot flow, 1=codec_live hooks) and
 * peak depth since boot.  Stored in fixed tail RAM (not .bss) because the
 * menu ELF must not carry writable data sections. */
struct z9_flow_state {
    uint32_t depth[2];
    uint32_t peak[2];
};
_Static_assert(sizeof(struct z9_flow_state) <= Z9_DEBUG_FLOW_BYTES,
               "debug flow state does not fit AREA_1");

static volatile struct z9_flow_state *flow_state(void)
{
    return (volatile struct z9_flow_state *)(uintptr_t)Z9_DEBUG_FLOW_ADDR;
}

/* Return pointer to the fixed linear debug log at the menu-state page tail. */
static struct z9_debug_log *D(void)
{
    return (struct z9_debug_log *)(uintptr_t)Z9_DEBUG_LOG_ADDR;
}

/* Enter a traced flow scope: bump depth, update peak, emit one BK.09/LV.05.
 * g is released by GCC cleanup on every return path. */
void z9_flow_enter(struct z9_flow_guard *g, uint32_t domain, uint32_t op,
                   uint32_t key, uint32_t ctx)
{
    if (!g) return;
    g->domain = domain; g->op = op; g->key = key; g->ctx = ctx;
    z9_debug_init(); /* also initializes flow state on a fresh log */
    if (domain > 1u) return;
    volatile struct z9_flow_state *f = flow_state();
    uint32_t d = __atomic_add_fetch(&f->depth[domain], 1u, __ATOMIC_RELAXED);
    uint32_t old_peak = __atomic_load_n(&f->peak[domain], __ATOMIC_RELAXED);
    uint32_t p = old_peak;
    while (d > p &&
           !__atomic_compare_exchange_n(&f->peak[domain], &p, d, 0,
                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
    }
    /* Edge-trigger only: first entry and each new depth peak.  This keeps
     * BK.09/LV.05 from filling the 7-entry log and hiding fault events. */
    if (old_peak != 0u && d <= old_peak)
        return;
    uint16_t code = domain == Z9_FLOW_DOMAIN_SLOT
                        ? Z9_DEBUG_CODE(Z9_DEBUG_SUB_BACKEND, Z9_DEBUG_EV_BACKEND_FLOW)
                        : Z9_DEBUG_CODE(Z9_DEBUG_SUB_LIVE, Z9_DEBUG_EV_LIVE_FLOW);
    z9_debug_emit(code, Z9_DEBUG_SEV_INFO,
                  ((op & 0xffu) << 16) | (key & 0xffffu),
                  (d & 0xffffu) | ((p & 0xffffu) << 16), ctx);
}

/* Leave a traced flow scope; cleanup calls this even on early returns. */
void z9_flow_leave(struct z9_flow_guard *g)
{
    if (!g || g->domain > 1u) return;
    volatile struct z9_flow_state *f = flow_state();
    __atomic_fetch_sub(&f->depth[g->domain], 1u, __ATOMIC_RELAXED);
}

/* Zero n bytes with volatile writes. */
static void zero_bytes(void *p, uint32_t n)
{
    volatile uint8_t *d = (volatile uint8_t *)p;
    for (uint32_t i = 0; i < n; i++)
        d[i] = 0;
}

/* Initialize/reset the debug log when magic or version is invalid. */
void z9_debug_init(void)
{
    struct z9_debug_log *d = D();
    if (__atomic_load_n(&d->magic, __ATOMIC_ACQUIRE) == Z9_DEBUG_MAGIC &&
        d->version == Z9_DEBUG_VERSION)
        return;
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE))
        return;
    zero_bytes(d, (uint32_t)sizeof *d);
    zero_bytes((void *)(uintptr_t)Z9_DEBUG_FLOW_ADDR,
               (uint32_t)sizeof(struct z9_flow_state));
    d->version = Z9_DEBUG_VERSION;
    d->slot_max = 48u; /* keep in sync with FRAME_SLOTS */
    __atomic_store_n(&d->magic, Z9_DEBUG_MAGIC, __ATOMIC_RELEASE);
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}

/* Clear the debug ring and summary counters from the debug page action.
 * Actual retained HSFC slots are untouched.  Preserve the current active
 * count (and use it as the new peak) so the SLOT summary stays truthful. */
void z9_debug_clear(void)
{
    struct z9_debug_log *d = D();
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE))
        return;
    uint32_t active = __atomic_load_n(&TABLE->active, __ATOMIC_ACQUIRE);
    uint32_t max = d->slot_max;
    if (active > 0xffffu) active = 0xffffu;
    if (max == 0u || max > 0xffffu) max = 48u;
    zero_bytes(d, (uint32_t)sizeof *d);
    zero_bytes((void *)(uintptr_t)Z9_DEBUG_FLOW_ADDR,
               (uint32_t)sizeof(struct z9_flow_state));
    d->version = Z9_DEBUG_VERSION;
    d->slot_max = (uint16_t)max;
    d->active_cur = (uint16_t)active;
    d->active_peak = (uint16_t)active;
    /* CLEAR DEBUG resets the real frame-table high-water mark too; otherwise
     * the next debug_slots() would restore the old TABLE->peak. */
    __atomic_store_n(&TABLE->peak, active, __ATOMIC_RELEASE);
    __atomic_store_n(&TABLE->jpg_fallbacks, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->magic, Z9_DEBUG_MAGIC, __ATOMIC_RELEASE);
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}

/* Append one event in order.  T (next_seq) counts every submitted event;
 * once the 7 event slots are full, newer events only increment L (lost). */
void z9_debug_emit(uint16_t code, uint8_t sev, uint32_t a0, uint32_t a1, uint32_t a2)
{
    /* WARN/ERROR events are visible for every mode (C15/C30/C60/C120).
     * INFO flow/boot/peak events remain dropped; per-frame C60/C120 events
     * are not emitted at all.  BK.0F is the one INFO event allowed: it reports
     * a successful preview_source_wait_retry recovery (waits/count/out). */
    if (sev < Z9_DEBUG_SEV_WARN &&
        code != Z9_DEBUG_CODE(Z9_DEBUG_SUB_BACKEND,
                              Z9_DEBUG_EV_BACKEND_PREVIEW_WAIT))
        return;
    struct z9_debug_log *d = D();
    if (__atomic_load_n(&d->magic, __ATOMIC_ACQUIRE) != Z9_DEBUG_MAGIC ||
        d->version != Z9_DEBUG_VERSION)
        z9_debug_init();
    uint32_t seq = __atomic_add_fetch(&d->next_seq, 1u, __ATOMIC_ACQ_REL);
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE)) {
        __atomic_fetch_add(&d->lost, 1u, __ATOMIC_RELAXED);
        return;
    }
    uint32_t idx = __atomic_load_n(&d->count, __ATOMIC_RELAXED);
    if (idx >= Z9_DEBUG_CAPACITY) {
        __atomic_fetch_add(&d->lost, 1u, __ATOMIC_RELAXED);
        __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
        return;
    }
    struct z9_debug_entry *e = &d->entries[idx];
    e->seq = seq;
    e->code = code;
    e->sev = sev;
    e->flags = 1u;
    e->a0 = a0;
    e->a1 = a1;
    e->a2 = a2;
    d->head = 0u;
    __atomic_store_n(&d->count, (uint8_t)(idx + 1u), __ATOMIC_RELEASE);
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}

/* Update slot active/peak/overflow/max counters and emit boot/peak events. */
void z9_debug_slot_update(uint32_t active, uint32_t peak, uint32_t overflow, uint32_t max)
{
    struct z9_debug_log *d = D();
    if (__atomic_load_n(&d->magic, __ATOMIC_ACQUIRE) != Z9_DEBUG_MAGIC ||
        d->version != Z9_DEBUG_VERSION)
        z9_debug_init();
    if (active > 0xffffu) active = 0xffffu;
    if (peak > 0xffffu) peak = 0xffffu;
    if (overflow > 0xffffu) overflow = 0xffffu;
    if (max > 0xffffu) max = 0xffffu;
    uint32_t old_peak = __atomic_load_n(&d->active_peak, __ATOMIC_RELAXED);
    int first = (d->next_seq == 0u && d->count == 0u);
    __atomic_store_n(&d->active_cur, (uint16_t)active, __ATOMIC_RELAXED);
    /* Peak mirror is monotonic: a stale debug_slots() call must never lower it. */
    if (peak < old_peak) peak = old_peak;
    __atomic_store_n(&d->active_peak, (uint16_t)peak, __ATOMIC_RELAXED);
    __atomic_store_n(&d->overflow, (uint16_t)overflow, __ATOMIC_RELAXED);
    __atomic_store_n(&d->slot_max, (uint16_t)max, __ATOMIC_RELAXED);
    if (first)
        z9_debug_emit(Z9_DEBUG_CODE(Z9_DEBUG_SUB_BUILD, Z9_DEBUG_EV_BUILD_BOOT),
                      Z9_DEBUG_SEV_INFO, Z9_DEBUG_VERSION, 0u, 0u);
    if (peak > old_peak)
        z9_debug_emit(Z9_DEBUG_CODE(Z9_DEBUG_SUB_BACKEND, Z9_DEBUG_EV_BPEAK),
                      Z9_DEBUG_SEV_INFO, active, peak, max);
}

/* Copy stored entries in write order (oldest first); linear, never overwritten. */
uint32_t z9_debug_snapshot(struct z9_debug_entry *out, uint32_t max)
{
    struct z9_debug_log *d = D();
    if (!out || !max)
        return 0;
    if (__atomic_load_n(&d->magic, __ATOMIC_ACQUIRE) != Z9_DEBUG_MAGIC ||
        d->version != Z9_DEBUG_VERSION)
        z9_debug_init();
    uint32_t count = __atomic_load_n(&d->count, __ATOMIC_ACQUIRE);
    if (count > Z9_DEBUG_CAPACITY) count = Z9_DEBUG_CAPACITY;
    if (count > max) count = max;
    uint32_t n = 0;
    for (uint32_t i = 0; i < count; i++) {
        struct z9_debug_entry e = d->entries[i];
        if (!e.seq) continue;
        out[n++] = e;
    }
    return n;
}

/* Append one character to a bounded buffer if space remains. */
static void put_s(char *dst, uint32_t cap, uint32_t *pos, char c)
{
    if (*pos + 1u < cap) dst[(*pos)++] = c;
}
/* Append a C string to a bounded buffer. */
static void put_str(char *dst, uint32_t cap, uint32_t *pos, const char *s)
{
    while (*s) put_s(dst, cap, pos, *s++);
}
/* Append an unsigned decimal integer to a bounded buffer. */
static void put_u32(char *dst, uint32_t cap, uint32_t *pos, uint32_t v)
{
    char t[10]; uint32_t n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v && n < sizeof t);
    while (n) put_s(dst, cap, pos, t[--n]);
}
/* Append fixed-width uppercase hex digits to a bounded buffer. */
static void put_hex(char *dst, uint32_t cap, uint32_t *pos, uint32_t v, uint32_t digits)
{
    static const char hx[] = "0123456789ABCDEF";
    for (uint32_t i = digits; i; i--) {
        uint32_t sh = (i - 1u) * 4u;
        put_s(dst, cap, pos, hx[(v >> sh) & 15u]);
    }
}
/* Append minimal uppercase hex (no leading zeroes; zero is "0"). */
static void put_hex_min(char *dst, uint32_t cap, uint32_t *pos, uint32_t v)
{
    static const char hx[] = "0123456789ABCDEF";
    char t[8]; uint32_t n = 0;
    if (!v) {
        put_s(dst, cap, pos, '0');
        return;
    }
    while (v) {
        t[n++] = hx[v & 15u];
        v >>= 4;
    }
    while (n)
        put_s(dst, cap, pos, t[--n]);
}
/* Append the low 24 bits of a debug argument as minimal hex. */
static void put_arg(char *dst, uint32_t cap, uint32_t *pos, uint32_t v)
{
    /* Full 32-bit a0/a1/a2 remain in the RAM ring and external dump. */
    put_hex_min(dst, cap, pos, v & 0xffffffu);
}
/* Map a debug subsystem code to its two-letter label. */
static const char *sub_name(uint8_t s)
{
    switch (s) {
    case Z9_DEBUG_SUB_BACKEND: return "BK";
    case Z9_DEBUG_SUB_CAPTURE: return "CP";
    case Z9_DEBUG_SUB_DCF: return "DC";
    case Z9_DEBUG_SUB_C120: return "C1";
    case Z9_DEBUG_SUB_C60: return "C6";
    case Z9_DEBUG_SUB_DUAL: return "DU";
    case Z9_DEBUG_SUB_LIVE: return "LV";
    case Z9_DEBUG_SUB_MENU: return "MN";
    case Z9_DEBUG_SUB_BUILD: return "BD";
    default: return "??";
    }
}

/* Format one debug entry (sequence, code, severity, args) into dst/cap. */
void z9_debug_format_entry(char *dst, uint32_t cap, const struct z9_debug_entry *e)
{
    if (!dst || !cap) return;
    uint32_t pos = 0;
    put_s(dst, cap, &pos, '#');
    put_hex_min(dst, cap, &pos, e->seq & 0xffffu);
    put_s(dst, cap, &pos, ' ');
    put_str(dst, cap, &pos, sub_name((uint8_t)(e->code >> 8)));
    put_s(dst, cap, &pos, '.');
    put_hex(dst, cap, &pos, e->code & 0xffu, 2u);
    put_s(dst, cap, &pos, ' ');
    put_s(dst, cap, &pos, 'E');
    put_u32(dst, cap, &pos, e->sev);
    put_s(dst, cap, &pos, ' ');
    put_arg(dst, cap, &pos, e->a0);
    put_s(dst, cap, &pos, ' ');
    put_arg(dst, cap, &pos, e->a1);
    put_s(dst, cap, &pos, ' ');
    put_arg(dst, cap, &pos, e->a2);
    dst[pos] = 0;
}

/* Format SLOT active/peak/max and overflow summary into dst/cap. */
void z9_debug_format_slots(char *dst, uint32_t cap)
{
    struct z9_debug_log *d = D();
    if (!dst || !cap) return;
    if (__atomic_load_n(&d->magic, __ATOMIC_ACQUIRE) != Z9_DEBUG_MAGIC ||
        d->version != Z9_DEBUG_VERSION)
        z9_debug_init();
    uint32_t cur, peak, max, ov;
    uint32_t slots = __atomic_load_n(&TABLE->slots, __ATOMIC_ACQUIRE);
    if (slots == FRAME_INLINE_SLOTS || slots == FRAME_SLOTS) {
        /* Read the real frame table so SLOT current/peak cannot be a stale
         * debug-mirror snapshot or lose a peak to a concurrent update. */
        cur = __atomic_load_n(&TABLE->active, __ATOMIC_ACQUIRE);
        peak = __atomic_load_n(&TABLE->peak, __ATOMIC_ACQUIRE);
        ov = __atomic_load_n(&TABLE->overflow, __ATOMIC_ACQUIRE);
        max = frame_slot_count();
    } else {
        cur = __atomic_load_n(&d->active_cur, __ATOMIC_RELAXED);
        peak = __atomic_load_n(&d->active_peak, __ATOMIC_RELAXED);
        max = __atomic_load_n(&d->slot_max, __ATOMIC_RELAXED);
        ov = __atomic_load_n(&d->overflow, __ATOMIC_RELAXED);
    }
    uint32_t total = __atomic_load_n(&d->next_seq, __ATOMIC_RELAXED);
    uint32_t lost = __atomic_load_n(&d->lost, __ATOMIC_RELAXED);
    uint32_t jpg = (slots == FRAME_INLINE_SLOTS || slots == FRAME_SLOTS)
                       ? __atomic_load_n(&TABLE->jpg_fallbacks, __ATOMIC_ACQUIRE)
                       : 0u;
    uint32_t pos = 0;
    put_str(dst, cap, &pos, "SLOT ");
    put_u32(dst, cap, &pos, cur);
    put_s(dst, cap, &pos, '/');
    put_u32(dst, cap, &pos, peak);
    put_s(dst, cap, &pos, '/');
    put_u32(dst, cap, &pos, max);
    if (cur >= max) put_str(dst, cap, &pos, " FULL");
    put_str(dst, cap, &pos, " OVF/");
    put_u32(dst, cap, &pos, ov);
    put_str(dst, cap, &pos, " T/");
    put_u32(dst, cap, &pos, total);
    put_str(dst, cap, &pos, " L/");
    put_u32(dst, cap, &pos, lost);
    put_str(dst, cap, &pos, " J/");
    put_u32(dst, cap, &pos, jpg);
    dst[pos] = 0;
}
