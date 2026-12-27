#ifndef Z9_NATIVE_FRAME_GRADE_H
#define Z9_NATIVE_FRAME_GRADE_H
#include <stdint.h>

/* Z9 ImageInfo-grade hook (split out of native_live_settings_stock.c, following
 * V39's native_frame_grade.c/.h layout).  Called from the 0x4105ED60 wrapper. */
uint32_t m3_native_imageinfo_grade_snapshot(uint32_t original, uint32_t kind);

#endif
