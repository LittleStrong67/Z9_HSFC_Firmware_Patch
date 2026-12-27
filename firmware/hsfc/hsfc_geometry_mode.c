/*
 * hsfc_geometry_mode.c - Native processing-profile mapping for HSFC geometry.
 *
 * The stock helper maps native C15 (mode 6) in FX (area 0) to profile 3 and
 * in DX (area 1) to profile 5.  This hook keeps those results and adds one
 * case: native C30 (mode 3) in DX also maps to profile 5 (the HE/DX profile).
 *
 * Inputs use the stock mode/area number spaces, not menu-option IDs:
 *   mode: C30=3, C120=4, C60=5, C15=6
 *   area: FX=0, DX=1
 *
 * Only the returned processing profile is changed.  The release mode, area,
 * timing fields and every other mode/area pair keep the original result
 * (including invalid C15 areas returning C15 and C30 FX returning C30).
 */
#include "hsfc_geometry_mode.h"
#include "z9_definitions.h"

/*
 * Return the native processing profile for a mode/area pair:
 *   (C30, DX)   -> 5 (C60/profile5)
 *   (C15, FX)   -> 3 (C30/profile3)
 *   (C15, DX)   -> 5 (C60/profile5)
 *   (C15, other)-> 6 (C15, original fallback)
 *   any other mode -> unchanged
 */
uint32_t m3_hsfc_geometry_mode(uint32_t mode, uint32_t area)
{
    if (mode == Z9_MODE_C30 && area == Z9_IMAGE_AREA_DX)
        return Z9_GEOM_C60;
    if (mode != Z9_MODE_C15)
        return mode;
    return area == Z9_IMAGE_AREA_FX ? Z9_GEOM_C30
         : area == Z9_IMAGE_AREA_DX ? Z9_GEOM_C60
                                    : Z9_GEOM_C15;
}
