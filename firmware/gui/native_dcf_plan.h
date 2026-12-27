#ifndef MARK3_NATIVE_DCF_PLAN_H
#define MARK3_NATIVE_DCF_PLAN_H

#include <stdint.h>

/*
 * native_dcf_plan.h - DCF remaining-count plan definitions (HN10).
 *
 * DCF-specific addresses and plan/constant definitions live here; generic GUI
 * record/queue conventions stay in native_gui.h.  Addresses below are the
 * targets used by this firmware (5.31/5.32 as selected by Z9_FW_531).
 *
 * HN10: NEF-aware remaining count.  Patch hooks and runtime order:
 *   m3_dcf_item_callback (stock DCF item callback): original DCF_ITEM first, then OR
 *   the recount flag for QTYPE/RAWREC when policy allows the frame; no HUD
 *   refresh.  DB_REMAIN then calls m3_dcf_plan_expand, which rewrites a stack
 *   copy of the stock one-JPEG plan as one NEF and finally calls original
 *   EXPAND.  The global plan is never modified.
 * DCF has no RAW+JPEG item model: when policy allows, RAW-only and RAW+JPEG
 * (Fine/Normal) selections both count as one NEF; JPEG-only/FINE/unsupported
 * selections stay stock.  There is no JPEG estimate or RAW+JPEG DCF branch.
 * The second plan item is left as copied from the stock plan, matching Z8 HN10
 * RAW-only behavior.
 */

/* Native plan expander and DCF settings handler. */
#if defined(Z9_FW_531)
#define Z9_DCF_EXPAND      0x408726e4u /* (plan, per-card size lists) */
#define Z9_DCF_ITEM        0x40872eb8u /* (&id, &value, 1) -> change flags */
#else
#define Z9_DCF_EXPAND      0x4087278cu
#define Z9_DCF_ITEM        0x40872f60u
#endif

/* DCF file plan: count, then 0x28-byte items {files @+0, {type, word, bytes u64} @+8, @+0x18}.
 * This is the stock-owned global DCF plan in RAM (Z9 5.31/5.32; stock getter
 * 0x40871a50).  The macro/name is patch-defined; the address is not a stock
 * exported symbol.  Patch code only reads it and writes a stack copy. */
#define Z9_DCF_PLAN_GLOBAL 0xa04af0f30ull
#define Z9_DCF_ITEM_BYTES  0x28u
#define Z9_DCF_F_TYPE_JPEG 0u
#define Z9_DCF_F_TYPE_NEF  2u

/* Header, both previews and footer: 3.64..4.46 MB on 1,154 body NEFs; 5 MiB
 * leaves room for the SubIFD 3 image and alignment gap. */
#ifndef Z9_DCF_NEF_EXTRA
#define Z9_DCF_NEF_EXTRA   0x500000u
#endif

/* Z89 HN10 hook N: synthetic return bit 0x100, NOT a stock-defined protocol
 * bit.  The stock DCF subscription handler ORs DCF_ITEM results and calls its
 * registered callback when the mask is nonzero; the callback's specific
 * steps test 0x11 and 0x2, not 0x100.  ORing 0x100 forces that callback to
 * run its generic recount path without taking those stock-specific branches. */
#define Z9_DCF_RECOUNT_FLAG 0x100u

/* DCF settings property ids (DS ids). */
#define Z9_DCF_ID_QTYPE    0x06000604u /* Image quality file type */
#define Z9_DCF_ID_RAWREC   0x06000608u /* RAW recording */

/* Live release-module settings cache (image area only; no JPEG estimate). */
#define Z9_DCF_G_RAREA     0xa03d9d118u /* image area, 0=FX */

/* The DCF settings subscription has stock five ids plus QTYPE/RAWREC (7-ID);
 * features/gui_display.py installs it.  JPEG-only QGRADE/QSTAR are omitted;
 * the plan is RAW-only and has no JPEG item or JPEG estimate. */

#endif /* MARK3_NATIVE_DCF_PLAN_H */
