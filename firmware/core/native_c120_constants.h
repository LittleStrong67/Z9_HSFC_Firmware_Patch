/*
 * native_c120_constants.h - C120-specific constants and hook addresses.
 *
 * Canonical Z9 geometry/encoding values live in z9_definitions.h; this header
 * centralizes C120 model values and the C120 live-view/playback hook constants
 * used by native_c120_live_view.c and native_c120_nef.c.  Ordinary 114/115/117 handling is
 * not built or hooked in this build.
 */

#ifndef Z9_NATIVE_C120_CONSTANTS_H
#define Z9_NATIVE_C120_CONSTANTS_H
#include <stdint.h>
#include "z9_definitions.h"

/*
 * C120-specific model/control constants live here. Canonical mode, geometry,
 * E-size and shared Z9 runtime/property definitions live in z9_definitions.h
 * and gui/native_gui.h; C120 aliases to those canonical names were removed.
 */

/* C120 record / patched-reference model constants.
 * These four values document the Z8-vs-Z9 per-E record difference; none is
 * referenced by the active Z9 capture path.
 *   Z9_C120_REC_BYTES = 0:
 *       Z9 C120 E requests carry no extra +0x200 per-E record.
 *   Z9_C120_Z8_REC_RSV = 0x200:
 *       Z8-style C120 E reserve is 512 bytes (0x200) after the request.
 *   Z9_C120_Z8_REC_SZ = 0x100:
 *       the record structure is 256 bytes (0x100); the 0x200 reservation
 *       includes the structure plus reserved tail/padding.
 *   Z9_C120_Z8_HS_REQ = 0x006D7A80:
 *       Z8-style HE* request = Z9 base Z9_C120_HE_STAR_REQUEST (0x6D7880)
 *       + 0x200 record reserve.  The active Z9 path uses 0x6D7880 directly.
 */
#define Z9_C120_REC_BYTES             0u
#define Z9_C120_Z8_HS_REQ 0x006D7A80u
#define Z9_C120_Z8_REC_RSV 0x200u
#define Z9_C120_Z8_REC_SZ  0x100u

#define Z9_C120_EQ_Z8 1

/* C120-specific Tenc-info area offset (Z9 offsets are in z9_definitions.h). */
#define Z9_C120_Z8_AREA        0x388u

/* C120-specific NEF/JPEG model constants (geometry lives in z9_definitions.h). */

/* C120-specific model constants. */

/* C120-specific model constants. */

/* C120-specific playback hook constants.
 * Shared Z9 runtime addresses, properties, callbacks and record offsets live
 * in z9_definitions.h / gui/native_gui.h.  Trigger and FINE-fallback rules are
 * in native_c120_live_view.h/.c. */
#if defined(Z9_FW_531)
#define Z9_C120_PB_MAIN   ((uint32_t (*)(uint64_t))(uintptr_t)0x407bcb40u)
#define Z9_C120_PB_NEF    ((uint32_t (*)(uint64_t))(uintptr_t)0x407bcbc0u)
#define Z9_C120_PB_AREA   ((uint32_t (*)(uint64_t))(uintptr_t)0x407bcc54u)
#define Z9_C120_PB_WIDTH  ((uint32_t (*)(uint64_t))(uintptr_t)0x407bc850u)
#define Z9_C120_PB_HEIGHT ((uint32_t (*)(uint64_t))(uintptr_t)0x407bc8c4u)
#else
#define Z9_C120_PB_MAIN   ((uint32_t (*)(uint64_t))(uintptr_t)0x407bcbe8u)
#define Z9_C120_PB_NEF    ((uint32_t (*)(uint64_t))(uintptr_t)0x407bcc68u)
#define Z9_C120_PB_AREA   ((uint32_t (*)(uint64_t))(uintptr_t)0x407bccfcu)
#define Z9_C120_PB_WIDTH  ((uint32_t (*)(uint64_t))(uintptr_t)0x407bc8f8u)
#define Z9_C120_PB_HEIGHT ((uint32_t (*)(uint64_t))(uintptr_t)0x407bc96cu)
#endif

#endif /* Z9_NATIVE_C120_CONSTANTS_H */
