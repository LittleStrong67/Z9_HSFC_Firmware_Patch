#ifndef MARK3_NATIVE_RUNTIME_LAYOUT_H
#define MARK3_NATIVE_RUNTIME_LAYOUT_H
/* Two startup-owned 4KiB pages (0xA04E3D000..0xA04E3EFFF).  In 0.5 the old
 * v39 custom menu runtime is not built; both pages now hold the 25-slot inline
 * frame table plus the debug flow/anchor/z9_debug ring.  Native401611CC adds
 * one guard page before 16KiB alignment, so a third page moves the original
 * table arena. */
#define Z9_PAGE_BYTES 4096u
#define M3_FRAME_STATE_ADDRESS 0xa04e3d000ull
#define M3_FRAME_STATE_LIMIT 0x1ef8u   /* header 128 + 25 * 312 = 7928 B */
#define M3_MENU_STATE_ADDRESS (M3_FRAME_STATE_ADDRESS + Z9_PAGE_BYTES)

/* 32-byte debug-menu anchor sits immediately before the debug ring at the end
 * of the second page. */
#define Z9_FRAME_ANCHOR_BYTES 32u
#define Z9_FRAME_ANCHOR_ADDRESS (M3_MENU_STATE_ADDRESS + 0xF20u)

/* Tail region: debug flow sits directly after the 25-slot table, then an
 * 8-byte alignment gap, then the anchor. */
#define Z9_TAIL_BASE_ADDRESS (M3_FRAME_STATE_ADDRESS + M3_FRAME_STATE_LIMIT)
#define Z9_TAIL_BYTES (Z9_FRAME_ANCHOR_ADDRESS - Z9_TAIL_BASE_ADDRESS)
#define Z9_TAIL_END_ADDRESS (Z9_TAIL_BASE_ADDRESS + Z9_TAIL_BYTES)

/* Debug ring occupies the end of the second page; anchor is directly before
 * it.  Keep address and size in one layout definition (tools decode these). */
#define Z9_DEBUG_LOG_OFFSET 0xF40u
#define Z9_DEBUG_LOG_ADDR 0xa04e3ef40ull
#define Z9_DEBUG_LOG_BYTES 184u
/* Debug-only in-flight flow counters (BK.09/LV.05).  No .bss/.data is emitted. */
#define Z9_DEBUG_FLOW_OFFSET 0u
#define Z9_DEBUG_FLOW_BYTES  0x20u
#define Z9_DEBUG_FLOW_ADDR   Z9_TAIL_BASE_ADDRESS

/* Layout invariants only; values derived directly from the definitions above
 * are not re-asserted. */
_Static_assert((M3_FRAME_STATE_ADDRESS & (Z9_PAGE_BYTES - 1u)) == 0u,
               "frame state base is not page aligned");
_Static_assert((M3_MENU_STATE_ADDRESS & (Z9_PAGE_BYTES - 1u)) == 0u,
               "menu state base is not page aligned");
_Static_assert(Z9_FRAME_ANCHOR_BYTES == 32u,
               "audio/debug anchor ABI changed");
_Static_assert(M3_FRAME_STATE_LIMIT == 0x1ef8u,
               "25-slot frame table must occupy 0x1ef8 bytes");
_Static_assert(M3_FRAME_STATE_LIMIT + Z9_TAIL_BYTES + Z9_FRAME_ANCHOR_BYTES + Z9_DEBUG_LOG_BYTES <=
               Z9_PAGE_BYTES * 2u, "runtime layout exceeds the two 4KiB pages");
_Static_assert(Z9_TAIL_END_ADDRESS == Z9_FRAME_ANCHOR_ADDRESS,
               "tail region does not end at the frame anchor");
_Static_assert(Z9_TAIL_BASE_ADDRESS >= M3_MENU_STATE_ADDRESS,
               "tail starts before the second page");
_Static_assert(Z9_DEBUG_LOG_ADDR == M3_MENU_STATE_ADDRESS + Z9_DEBUG_LOG_OFFSET,
               "debug log address does not match second-page tail");
_Static_assert(Z9_FRAME_ANCHOR_ADDRESS + Z9_FRAME_ANCHOR_BYTES == Z9_DEBUG_LOG_ADDR,
               "anchor does not end at the debug log");
_Static_assert(Z9_DEBUG_LOG_ADDR + Z9_DEBUG_LOG_BYTES <= M3_MENU_STATE_ADDRESS + Z9_PAGE_BYTES,
               "debug log exceeds second page");
_Static_assert((Z9_DEBUG_LOG_ADDR & 7u) == 0u,
               "debug log address is not 8-byte aligned");
_Static_assert((Z9_DEBUG_FLOW_ADDR & 7u) == 0u,
               "debug flow state address is not 8-byte aligned");
_Static_assert(Z9_DEBUG_FLOW_OFFSET + Z9_DEBUG_FLOW_BYTES <= Z9_TAIL_BYTES,
               "debug flow state exceeds the tail");
_Static_assert(Z9_DEBUG_FLOW_ADDR + Z9_DEBUG_FLOW_BYTES <= Z9_TAIL_END_ADDRESS,
               "debug flow overlaps the tail end");
_Static_assert(Z9_TAIL_BYTES >= 0x20u,
               "tail cannot hold debug flow");

#endif
