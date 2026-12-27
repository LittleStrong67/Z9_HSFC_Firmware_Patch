/*
 * z9_debug.h - Fixed linear debug log types, event codes and helper API.
 */

#ifndef Z9_DEBUG_H
#define Z9_DEBUG_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define Z9_DEBUG_SLOTS    8u  /* storage ABI size; entry 8 is reserved */
#define Z9_DEBUG_CAPACITY 7u  /* 7 events + SLOT summary = 8 debug rows */
#define Z9_DEBUG_MAGIC    0x4239445Au  /* "Z9DB" */
#define Z9_DEBUG_VERSION  1u

/* 16-bit event code: high byte subsystem, low byte event. */
#define Z9_DEBUG_CODE(sub, ev) ((uint16_t)(((sub) << 8) | (ev)))
#define Z9_DEBUG_SUB_BACKEND 0x01u
#define Z9_DEBUG_SUB_CAPTURE 0x02u
#define Z9_DEBUG_SUB_DCF     0x03u
#define Z9_DEBUG_SUB_C120    0x04u
#define Z9_DEBUG_SUB_C60     0x05u
#define Z9_DEBUG_SUB_DUAL    0x06u
#define Z9_DEBUG_SUB_LIVE    0x07u
#define Z9_DEBUG_SUB_MENU    0x08u
#define Z9_DEBUG_SUB_BUILD   0x09u

#define Z9_DEBUG_SEV_INFO  0u
#define Z9_DEBUG_SEV_WARN  1u
#define Z9_DEBUG_SEV_ERROR 2u
#define Z9_DEBUG_SEV_FATAL 3u

#define Z9_DEBUG_EV_BACKEND_FAULT 0x01u
#define Z9_DEBUG_EV_BACKEND_OVERFLOW 0x02u
#define Z9_DEBUG_EV_BACKEND_BAD_META 0x03u
#define Z9_DEBUG_EV_BDUP 0x04u
#define Z9_DEBUG_EV_BACKEND_CONFLICT 0x05u
#define Z9_DEBUG_EV_BACKEND_BAD_RAW 0x06u
#define Z9_DEBUG_EV_BCROP 0x07u
#define Z9_DEBUG_EV_BPEAK 0x08u
#define Z9_DEBUG_EV_BACKEND_FLOW 0x09u
#define Z9_DEBUG_EV_BACKEND_TARGET_REJECT 0x0Au
#define Z9_DEBUG_EV_BACKEND_WRITE_MISS 0x0Bu
#define Z9_DEBUG_EV_BACKEND_COMPOSE_MISS 0x0Cu
#define Z9_DEBUG_EV_BACKEND_TARGET_STATE 0x0Du
#define Z9_DEBUG_EV_BACKEND_FALLBACK_STAGE 0x0Eu
#define Z9_DEBUG_EV_BACKEND_PREVIEW_WAIT 0x0Fu
#define Z9_DEBUG_EV_LIVE_ADMIT_FAIL 0x01u
#define Z9_DEBUG_EV_LIVE_SIZE_FAIL 0x02u
#define Z9_DEBUG_EV_LIVE_AUTO_SWITCH 0x03u
#define Z9_DEBUG_EV_LIVE_AUTO_MISS 0x04u
#define Z9_DEBUG_EV_LIVE_FLOW 0x05u
#define Z9_DEBUG_EV_LIVE_TENC_REJECT 0x06u
#define Z9_DEBUG_EV_LIVE_TENC_STATE 0x07u
#define Z9_DEBUG_EV_LIVE_TENC_DONE 0x08u
#define Z9_DEBUG_EV_LIVE_EALLOC_RESULT 0x09u
#define Z9_DEBUG_EV_LIVE_ESIZE_RESULT 0x0Au
#define Z9_DEBUG_EV_LIVE_EALLOC_STATE 0x0Bu
#define Z9_DEBUG_EV_DCF_STATE 0x01u
#define Z9_DEBUG_EV_DCF_ITEM 0x02u
#define Z9_DEBUG_EV_DCF_WRITE 0x03u
#define Z9_DEBUG_EV_C120_NEF_PATCH_FAIL 0x01u
#define Z9_DEBUG_EV_C120_DISPOSE 0x02u
#define Z9_DEBUG_EV_C120_COMPOSE 0x03u
#define Z9_DEBUG_EV_C120_RETAIN 0x04u

/* Flow trace domains/ops for Z9_FLOW_GUARD (debug build only).
 * a0 = (op << 16) | key; a1 = current depth | (peak depth << 16);
 * a2 = context (slot flow: active slots; live flow: E_alloc pool/size). */
#define Z9_FLOW_DOMAIN_SLOT 0u
#define Z9_FLOW_DOMAIN_LIVE 1u
#define Z9_FLOW_OP_RETAIN   1u
#define Z9_FLOW_OP_COMPOSE  2u
#define Z9_FLOW_OP_WRITE    3u
#define Z9_FLOW_OP_TENC     1u
#define Z9_FLOW_OP_EALLOC   2u
#define Z9_FLOW_OP_ESIZE    3u
#define Z9_FLOW_OP_DECODER  4u
struct z9_flow_guard { uint32_t domain, op, key, ctx; };
#if defined(WITH_Z9_DEBUG_MENU) && WITH_Z9_DEBUG_MENU
void z9_flow_enter(struct z9_flow_guard *g, uint32_t domain, uint32_t op,
                   uint32_t key, uint32_t ctx);
void z9_flow_leave(struct z9_flow_guard *g);
#define Z9_FLOW_GUARD(name, domain, op, key, ctx) \
    struct z9_flow_guard name __attribute__((cleanup(z9_flow_leave))); \
    z9_flow_enter(&name, (domain), (op), (key), (ctx))
#else
#define Z9_FLOW_GUARD(name, domain, op, key, ctx) ((void)0)
#endif
#define Z9_DEBUG_EV_BUILD_BOOT 0x01u
#define Z9_DEBUG_EV_C60_RETAIN 0x01u
#define Z9_DEBUG_EV_C60_WRITE 0x02u
#define Z9_DEBUG_EV_C60_DISPOSE 0x03u
#define Z9_DEBUG_EV_C60_COMPOSE 0x04u
#define Z9_DEBUG_EV_DUAL_DETECT 0x01u
#define Z9_DEBUG_EV_DPREP 0x02u
#define Z9_DEBUG_EV_DPRIM 0x04u
#define Z9_DEBUG_EV_DSEC 0x05u
#define Z9_DEBUG_EV_DUAL_FALLBACK 0x06u
#define Z9_DEBUG_EV_DSTALE 0x07u

struct z9_debug_entry {
    uint32_t seq;
    uint16_t code;
    uint8_t sev;
    uint8_t flags;   /* bit0: args valid; other bits reserved */
    uint32_t a0;
    uint32_t a1;
    uint32_t a2;
};

struct z9_debug_log {
    uint32_t magic;
    uint32_t next_seq;  /* total submitted events (T= in SLOT row) */
    uint32_t lost;      /* submitted but not stored (L= in SLOT row) */
    uint8_t head;       /* legacy/reserved (0) */
    uint8_t count;      /* stored entries, 0..Z9_DEBUG_CAPACITY */
    uint8_t version;
    uint8_t busy;       /* writer protection flag */
    uint16_t active_cur;
    uint16_t active_peak;
    uint16_t slot_max;
    uint16_t overflow;
    struct z9_debug_entry entries[Z9_DEBUG_SLOTS];
};

/* Initialize or reset the debug log when magic/version is invalid. */
void z9_debug_init(void);
/* Clear the debug ring/summary counters (debug-page action); HSFC slots unchanged. */
void z9_debug_clear(void);
/* Append one event in order; once full it is dropped and L increments. */
void z9_debug_emit(uint16_t code, uint8_t sev, uint32_t a0, uint32_t a1, uint32_t a2);
/* Update slot occupancy counters and emit boot/peak events. */
void z9_debug_slot_update(uint32_t active, uint32_t peak, uint32_t overflow, uint32_t max);
/* Copy stored entries into out in write order (oldest first), up to max. */
uint32_t z9_debug_snapshot(struct z9_debug_entry *out, uint32_t max);
/* Format one debug entry (sequence, code, severity, args) into dst/cap. */
void z9_debug_format_entry(char *dst, uint32_t cap, const struct z9_debug_entry *e);
/* Format SLOT active/peak/max, overflow, total T and dropped L into dst/cap. */
void z9_debug_format_slots(char *dst, uint32_t cap);

#if defined(WITH_Z9_DEBUG_MENU) && WITH_Z9_DEBUG_MENU
#define Z9_DEBUG_EMIT(code, sev, a0, a1, a2) z9_debug_emit((code), (sev), (a0), (a1), (a2))
#define Z9_DEBUG_SLOT_UPDATE(active, peak, overflow, max) z9_debug_slot_update((active), (peak), (overflow), (max))
#else
#define Z9_DEBUG_EMIT(code, sev, a0, a1, a2) ((void)0)
#define Z9_DEBUG_SLOT_UPDATE(active, peak, overflow, max) ((void)0)
#endif

#ifdef __cplusplus
}
#endif
#endif
