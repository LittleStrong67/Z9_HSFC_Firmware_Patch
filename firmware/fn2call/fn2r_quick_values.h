#ifndef Z9_FN2R_QUICK_VALUES_H
#define Z9_FN2R_QUICK_VALUES_H

/*
 * Native recall "Quick/latch" values selected after target CH2.
 *
 * These are neither the private menu encoding (fn2r_recall.h) nor the
 * release-mode property alone:
 *   C15  = 6   validated by the v39 f2-recall variant
 *   C30  = 3   validated by the v39 f2-recall variant
 *   C60  = 5   inferred from the native 3..6 Quick/mode range (5.32
 *             0x40ED8130); not yet hardware-qualified
 *   C120 = 4   same inference; not yet hardware-qualified
 *
 * C and .S (preprocessed) share this single definition.
 */
#define FN2R_QUICK_C30  3
#define FN2R_QUICK_C120 4
#define FN2R_QUICK_C60  5
#define FN2R_QUICK_C15  6

#endif /* Z9_FN2R_QUICK_VALUES_H */
