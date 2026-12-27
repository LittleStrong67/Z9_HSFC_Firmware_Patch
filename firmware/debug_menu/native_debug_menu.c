/* Minimal standalone Debug page for --debug-menu builds.
 *
 * The old E7 model-weight picker/hotload code is reference-only under
 * ref/model_weights.  This unit keeps only the test-output page: it reuses
 * the stock audio menu rows/hooks, publishes the fixed linear z9_debug
 * snapshot (stored order, oldest first), and disables native load actions.  It never scans
 * E7Weights, reads a card, loads a model or writes settings.
 */
#include <stdint.h>
#include <stddef.h>
#include "z9_debug.h"
#include "native_runtime_layout.h"

#define FN(a, t) ((t)(uintptr_t)(a))
#define K        ((struct debug_menu *)m23_audio_runtime_base())
#define HOLDER   ((uint8_t *)(uintptr_t)0xa028d29b0ULL)
#define ROW_LIMIT 14u           /* 5 native + status row + 8 debug rows */
#define DEBUG_ROWS 8u           /* SLOT + 7 debug entries */
#define NAME_LIMIT 40u
#define SCAN_STATE_READY 2u
struct debug_menu {
    uint32_t magic, count, scanned;
    char names[ROW_LIMIT][NAME_LIMIT];
    uint8_t rows[ROW_LIMIT][44];
    uint16_t labels[ROW_LIMIT][NAME_LIMIT];
};

_Static_assert(sizeof(struct debug_menu) <= 8192u, "debug state exceeds audio envelope");
/* Lazy runtime anchor, identical 32-byte layout at the end of the frame page. */
#ifndef M23_ALLOC
#define M23_ALLOC(n) (((void *(*)(uint32_t,uint32_t))(uintptr_t)0x40d30458u)((n),0))
#endif
#define ANCHOR_MAGIC 0x4d323344u /* "M23D" */
struct anchor { uint32_t magic, state, attempts, fault; uintptr_t allocation; uint32_t bytes, reserved; };
_Static_assert(sizeof(struct anchor) == Z9_FRAME_ANCHOR_BYTES, "audio anchor ABI");
_Static_assert(Z9_FRAME_ANCHOR_ADDRESS + sizeof(struct anchor) == Z9_DEBUG_LOG_ADDR,
               "audio anchor must sit immediately before the debug ring");
_Static_assert(Z9_TAIL_END_ADDRESS <= Z9_FRAME_ANCHOR_ADDRESS,
               "audio anchor overlaps the tail region");
_Static_assert((Z9_FRAME_ANCHOR_ADDRESS & 7u) == 0u,
               "audio anchor is not 8-byte aligned");
#define M23_ANCHOR ((struct anchor *)(uintptr_t)Z9_FRAME_ANCHOR_ADDRESS)

uint32_t m23_audio_state_bytes(void)
{
    return (uint32_t)((sizeof(struct debug_menu) + 15u) & ~15u);
}

/* Lazily allocate and zero the debug page state once per boot. */
void m23_audio_runtime_prepare(void)
{
    struct anchor *a = M23_ANCHOR;
    if (a->magic != ANCHOR_MAGIC) {
        a->magic = ANCHOR_MAGIC;
        a->state = 0;
        a->attempts = 0;
        a->fault = 0;
        a->allocation = 0;
        a->bytes = 0;
        a->reserved = 0;
    }
    uint32_t expected = 0;
    if (!__atomic_compare_exchange_n(&a->state, &expected, 1u, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return;
    a->attempts++;
    uint32_t bytes = m23_audio_state_bytes();
    uint8_t *p = M23_ALLOC(bytes);
    if (!p) {
        a->fault = 1;
        __atomic_store_n(&a->state, 3u, __ATOMIC_RELEASE);
        return;
    }
    for (uint32_t i = 0; i < bytes; i++)
        p[i] = 0;
    a->bytes = bytes;
    __atomic_store_n(&a->allocation, (uintptr_t)p, __ATOMIC_RELEASE);
    __atomic_store_n(&a->state, 2u, __ATOMIC_RELEASE);
}

int m23_audio_runtime_ready(void)
{
    return __atomic_load_n(&M23_ANCHOR->state, __ATOMIC_ACQUIRE) == 2u;
}

void *m23_audio_runtime_base(void)
{
    return m23_audio_runtime_ready()
        ? (void *)__atomic_load_n(&M23_ANCHOR->allocation, __ATOMIC_ACQUIRE) : 0;
}

/* Volatile byte helpers avoid libc recursion in this freestanding unit. */
void *memcpy(void *dst,const void *src,size_t bytes){volatile uint8_t *d=dst;const volatile uint8_t *s=src;for(size_t i=0;i<bytes;i++)d[i]=s[i];return dst;}
void *memset(void *dst,int value,size_t bytes){volatile uint8_t *d=dst;for(size_t i=0;i<bytes;i++)d[i]=(uint8_t)value;return dst;}

/* Snapshot the linear debug log into row names (slot summary + stored order). */
static void scan_rows(void)
{
    struct debug_menu *p = K;
    struct z9_debug_entry entries[Z9_DEBUG_SLOTS];
    p->count = 0u;
    p->scanned = 0u;
    uint32_t n = z9_debug_snapshot(entries, Z9_DEBUG_SLOTS - 1u);
    z9_debug_format_slots(p->names[0], NAME_LIMIT);
    p->count = 1u;
    for (uint32_t i = 0; i < n && p->count < DEBUG_ROWS; i++) {
        z9_debug_format_entry(p->names[p->count], NAME_LIMIT, &entries[i]);
        p->count++;
    }
    p->scanned = SCAN_STATE_READY;
}

/* Publish informational C86 rows; row IDs are 0x7e20 so no action/save path. */
static void publish_rows(void)
{
    struct debug_menu *p = K;
    const uint8_t *builtin = (const uint8_t *)(uintptr_t)0x431897a4ULL;

    /* Match the working E7 filename page exactly:
     *   rows 0..4  five native Type rows
     *   row 5      C86 status row, ID 0x7e20
     *   rows 6..   dynamic rows: label 0xc87+i, unique ID 0x7e21+i
     *   count      6 + dynamic rows
     */
    for (uint32_t i = 0; i < 5u * 44u; i++)
        ((uint8_t *)p->rows)[i] = builtin[i];
    for (uint32_t i = 0; i < 44u; i++)
        p->rows[5][i] = builtin[4u * 44u + i];
    *(uint16_t *)p->rows[5] = 0xc86u;
    *(uint32_t *)(p->rows[5] + 24u) = 0x7e20u;
    for (uint32_t r = 0; r < p->count && r < DEBUG_ROWS; r++) {
        uint32_t row = 6u + r;
        for (uint32_t i = 0; i < 44u; i++)
            p->rows[row][i] = builtin[4u * 44u + i];
        *(uint16_t *)p->rows[row] = (uint16_t)(0xc87u + r);
        *(uint32_t *)(p->rows[row] + 24u) = 0x7e21u + r;
    }
    *(uint8_t **)(HOLDER + 0x10) = (uint8_t *)p->rows;
    *(uint16_t *)(HOLDER + 0x20) = (uint16_t)(6u + p->count);
}

/* Page entry: prepare state, refresh the ring, call original page handler, publish. */
void mark2_sound_page_refresh(void *ctx)
{
    m23_audio_runtime_prepare();
    if (m23_audio_runtime_ready()) {
        scan_rows();
        /* Publish 8 rows BEFORE the original handler builds/refreshes the
         * stock list model; publishing only after it left the list at count=1. */
        publish_rows();
    }
    FN(0x405a54b4, void (*)(void *))(ctx);
    if (m23_audio_runtime_ready())
        publish_rows();
}

/* List refresh: publish, call the original list refresh (0x405a575c), then
 * publish again.  The original call is required to rebuild the stock list;
 * the old Debug branch skipped it and only row0 was rendered. */
void mark2_sound_refresh(void *ctx)
{
    if (m23_audio_runtime_ready()) {
        scan_rows();
        publish_rows();
    }
    FN(0x405a575c, void (*)(void *))(ctx);
    if (m23_audio_runtime_ready())
        publish_rows();
}

/* Recover the selected row's UI ID from the stock menu event object, using
 * the same field path as the original 0x405a57e0 callback. */
static uint16_t dbg_ld16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint64_t dbg_ld64(const uint8_t *p)
{
    return (uint64_t)dbg_ld16(p) | ((uint64_t)dbg_ld16(p + 2) << 16) |
           ((uint64_t)dbg_ld16(p + 4) << 32) | ((uint64_t)dbg_ld16(p + 6) << 48);
}
static uint32_t debug_selected_ui_id(void **outer)
{
    if (!outer || !*outer)
        return 0u;
    const uint8_t *s = (const uint8_t *)(uintptr_t)*outer;
    uint64_t tab = dbg_ld64(s + 0x50);
    if (!tab)
        return 0u;
    uint32_t idx = (uint32_t)dbg_ld16(s + 0x32) + (uint32_t)dbg_ld16(s + 0x58);
    uint64_t base = dbg_ld64((const uint8_t *)(uintptr_t)tab + 0x10);
    if (!base)
        return 0u;
    const uint8_t *row = (const uint8_t *)(uintptr_t)(base + (uint64_t)idx * 44u);
    return (uint32_t)dbg_ld16(row + 0x18) |
           ((uint32_t)dbg_ld16(row + 0x1a) << 16);
}

/* Debug page rows stay informational.  Row 0x7e20 is the CLEAR DEBUG row:
 * clear the debug ring/counters only (actual HSFC retained slots untouched). */
void mark2_discovery_submit(void **outer)
{
    if (!outer || !*outer)
        return;
    if (debug_selected_ui_id(outer) != 0x7e20u)
        return;
    z9_debug_clear();
    if (m23_audio_runtime_ready()) {
        scan_rows();
        publish_rows();
    }
}

void mark2_debug_noop(void **outer)
{
    (void)outer;
}

/* Parent menu title: show Debug for the five native sound Type labels. */
void mark2_outer_type_text(const char *text, uint32_t slot, uint32_t label)
{
    if (m23_audio_runtime_ready()) {
        scan_rows();
        publish_rows();
    }
    if (m23_audio_runtime_ready() &&
        (text == (const char *)(uintptr_t)0x4200b5e2ULL ||
         text == (const char *)(uintptr_t)0x4200b5e9ULL ||
         text == (const char *)(uintptr_t)0x4200b60aULL ||
         text == (const char *)(uintptr_t)0x4200c1c0ULL ||
         text == (const char *)(uintptr_t)0x4200c1c7ULL))
        text = "Debug";
    FN(0x403edb20, void (*)(const char *, uint32_t, uint32_t))(text, slot, label);
}

/* Label callback for C86..C9A: debug row names are already formatted ASCII. */
void mark2_picker_label(uint32_t language, uint32_t label, const uint16_t **out,
                        uint32_t *bytes)
{
    static const uint16_t unavailable[] = {
        'D','e','b','u','g',' ','u','n','a','v','a','i','l','a','b','l','e'
    };
    if (!out || !bytes)
        return;
    if (!m23_audio_runtime_ready()) {
        *out = language < 29u ? unavailable : 0;
        *bytes = language < 29u ? sizeof unavailable : 0u;
        return;
    }
    if (label == 0xc86u) {
        static const uint16_t clear[] = {'C','L','E','A','R',' ','D','E','B','U','G'};
        if (language >= 29u) {
            *out = 0;
            *bytes = 0;
            return;
        }
        *out = clear;
        *bytes = sizeof clear;
        return;
    }
    if (label < 0xc87u || label >= 0xc87u + DEBUG_ROWS) {
        *out = 0;
        *bytes = 0;
        return;
    }
    if (K->scanned != SCAN_STATE_READY) {
        scan_rows();
        publish_rows();
    }
    uint32_t i = label - 0xc87u;
    if (language < 29u && i < K->count) {
        const char *s = K->names[i];
        uint16_t *d = K->labels[i];
        uint32_t n = 0;
        while (n < NAME_LIMIT - 1u && s[n]) {
            d[n] = (uint16_t)(uint8_t)s[n];
            n++;
        }
        d[n] = 0;
        *out = d;
        *bytes = n * 2u;
    } else {
        *out = 0;
        *bytes = 0;
    }
}
