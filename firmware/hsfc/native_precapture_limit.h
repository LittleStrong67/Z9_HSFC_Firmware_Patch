#ifndef MARK3_NATIVE_PRECAPTURE_LIMIT_H
#define MARK3_NATIVE_PRECAPTURE_LIMIT_H
#include <stdint.h>
/* READY_MARGIN recalibration hook (0x40f9a254): HE* returns stock - G_LIMIT,
 * other settings return stock.  Compiled with Z9_PRECAPTURE_LIMIT_RECAL.
 * The former 0.5s duration cap / Z9_PRECAPTURE_LIMIT API was removed. */
uint32_t Z9_precapture_ready_margin(void);
#endif
