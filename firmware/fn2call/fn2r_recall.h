#ifndef Z9_FN2R_RECALL_H
#define Z9_FN2R_RECALL_H

#include <stdint.h>

/* Minimal Fn2 recall release-override namespace.
 *
 * 0 = native stock release (CH/CL/S)
 * 1 = C15, 2 = C30, 3 = C60, 4 = C120
 * These values are private menu-encoding values, never native Quick values.
 */
enum fn2r_release_override {
    FN2R_RELEASE_NATIVE = 0,
    FN2R_RELEASE_C15 = 1,
    FN2R_RELEASE_C30 = 2,
    FN2R_RELEASE_C60 = 3,
    FN2R_RELEASE_C120 = 4
};

struct fn2r_fields {
    uint32_t native_mask;
    uint32_t release_override; /* active release: 0 native, 1 C15, 2 C30, 3 C60, 4 C120 */
    uint32_t last_hsfc;        /* remembered HSFC Cxx for the HSFC row when release_override=0 */
};

int fn2r_fields_decode(uint32_t word, struct fn2r_fields *out);
int fn2r_fields_encode(uint32_t source, const struct fn2r_fields *target, uint32_t *out);

#endif /* Z9_FN2R_RECALL_H */
