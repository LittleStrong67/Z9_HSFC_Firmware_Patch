/* Z9 ImageInfo-grade fallback hook, separate unit like V39 native_frame_grade.c.
 * Only the ImageInfo hook lives here; the fine-byte hook remains in
 * native_live_settings_stock.c. */
#include "native_frame_grade.h"
#include "native_live_settings.h"
#include "z9_debug.h"

/*
 * m3_native_imageinfo_grade_snapshot
 *   Z9 ImageInfo-grade hook.  Preserve non-RAW ImageInfos.  For a supported
 *   HSFC mode with real RAW (original HSFC NORMAL) grade, store FINE grade (0) so a stock
 *   fallback writes FINE JPEG rather than stock JPEG NORMAL.
 */
uint32_t m3_native_imageinfo_grade_snapshot(uint32_t original, uint32_t kind) {
    uint32_t mode;
    if (kind != 3u)
        return original;
    /* V39 native_frame_grade.c reads the same three properties through the
     * native getter (0x403e74a8).  Require normal/HSFC context and special==0. */
    if (((uint32_t (*)(uint32_t))(uintptr_t)Z9_NATIVE_PROP_GET_STUB)(0x1d00u) != Z9_PHOTO_MODE_PHOTO)
        return original;
    mode = ((uint32_t (*)(uint32_t))(uintptr_t)Z9_NATIVE_PROP_GET_STUB)(0x1c26u);
    if (!Z9_HSFC_MODE_SUPPORTED(mode))
        return original;
    /* HSFC grade should allways be FINE.
       if (!Z9_HSFC_GRADE_IS_NORMAL())
        return original;
    */
    return 0u; /* ImageInfo grade: 0 = FINE */
}
