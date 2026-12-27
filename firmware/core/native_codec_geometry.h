/* Original Z9 5.32 packet geometries. Codec classes are native values,
 * never menu-policy numbers. Actual camera qualification is per run. */
#ifndef M3_NATIVE_CODEC_GEOMETRY_H
#define M3_NATIVE_CODEC_GEOMETRY_H
#include "z9_definitions.h"
#include "z9_build_features.h"
#include <stdint.h>
/* Raw packet sizes / requests / pool units are canonical in z9_definitions.h.
 * This header keeps the codec-geometry predicates that consume them. */
/* Release-mode predicates used by the codec/E/decoder policy.  C15/C30 are
 * the original shared geometry; C60/C120 support is always enabled.  Original
 * Z9_SUPPORT_C60120 guards are kept commented for trace. */
/* m3_codec_mode - 1 for the original C15/C30 shared geometry, 0 otherwise. */
static inline int m3_codec_mode(uint32_t mode) { return mode==3 || mode==6; }
/* m3_codec_c60 - 1 for C60 mode. */
static inline int m3_codec_c60(uint32_t mode) {
/* #if Z9_SUPPORT_C60120 */
 return mode==Z9_MODE_C60;
/* #else
 (void)mode; return 0;
#endif */
}
/* m3_codec_c120 - 1 for C120 mode. */
static inline int m3_codec_c120(uint32_t mode) {
/* #if Z9_SUPPORT_C60120 */
 return mode==Z9_MODE_C120;
/* #else
 (void)mode; return 0;
#endif */
}
/* m3_codec_star_bytes - 1 when logical RAW bytes belong to the HE* class. */
static inline int m3_codec_star_bytes(uint32_t bytes) {
 return bytes==M3_HE_STAR_BYTES || bytes==M3_HE_STAR_DX_BYTES
/* #if Z9_SUPPORT_C60120 */
        || bytes==Z9_C120_HE_STAR_BYTES
/* #endif */
        ;
}
/* m3_codec_normal_e_request - map a stock E request for HSFC.
 * C15/C30 HE* mapping follows V39 E_alloc: selected codec + request only,
 * independent of the Tenc budget selector.  C60 follows Z89: fixed DX HE*
 * enlargement only when the Tenc budget selector is 4, like C120.  HE DX
 * geometry mapping (C15/C30/C60) still runs when the HE target legitimately
 * keeps budget 2. */
static inline uint32_t m3_codec_normal_e_request(uint32_t mode, uint32_t area,
                                                 uint32_t size, uint32_t codec,
                                                 int he_star_ready) {
    if (codec != 3u && codec != 4u) return size;
    if (m3_codec_mode(mode)) {
        /* V39 E_alloc maps C15/C30 HE* by selected codec + request only;
         * it does not re-check he_star_ready/budget4 here. */
        if (!area) {
            if (codec == 3u && size == M3_HE_REQUEST)
                return M3_HE_STAR_REQUEST;
            return size;
        }
        if (area == 1u && size == M3_HE_REQUEST) {
            if (codec == 3u)
                return M3_HE_STAR_DX_REQUEST;
            return M3_HE_DX_REQUEST;
        }
        return size;
    }
    if (m3_codec_c60(mode)) {
        /* Z89 precapture_e_alloc: C60's NEW_ALLOCATION_DX -> NEW_ALLOCATION_DX_HS
         * mapping is inside pool==0x39 && budget==4, same as C120.  E_size
         * still maps without budget (Z89 E_size has the same asymmetry). */
        if (codec == 3u && he_star_ready && size == M3_HE_DX_REQUEST)
            return Z9_C60_HE_STAR_REQUEST;
        return size;
    }
    if (m3_codec_c120(mode)) {
        /* Z89 E_alloc maps C120 by budget + request, not by a separate area
         * re-check; the Tenc gate already selected the C120 FX arm.  Accept
         * both the Z9 no-record request and the Z8/Z89 +0x200 record request;
         * each maps to its matching HE* request when budget==4. */
        if (codec == 3u && he_star_ready) {
            if (size == Z9_C120_HE_REQUEST)
                return Z9_C120_HE_STAR_REQUEST;
            if (size == Z9_C120_HE_REQUEST_NEW)
                return Z9_C120_HE_STAR_REQUEST_NEW;
        }
        return size;
    }
    return size;
}

/* m3_codec_decoder - choose decoder selector 4 (HE*) or 2 (HE) from packet geometry/capacity. */
static inline uint32_t m3_codec_decoder(uint32_t type,uint32_t format,uint32_t dimensions,
 uint64_t base,uint64_t data,uint32_t capacity,int star) {
 uint32_t needed = 0;

 if (dimensions == Z9_FX_DIMS) {
  needed = M3_HE_STAR_BYTES;
 }
/* #if Z9_SUPPORT_C60120 */
 else if (dimensions == Z9_C120_DIMS) {
  needed = Z9_C120_HE_STAR_BYTES;
 }
/* #endif */
 else if (dimensions == Z9_DX_DIMS &&
          capacity <= M3_HE_STAR_DX_CAPACITY) {
  needed = M3_HE_STAR_DX_BYTES;
 }

 if(star && type==3 && format==5 && needed && base && data>=base &&
    data-base<=capacity && needed<=capacity-(data-base) && capacity<=0x2000000u) return 4;
 return 2;
}
#endif
