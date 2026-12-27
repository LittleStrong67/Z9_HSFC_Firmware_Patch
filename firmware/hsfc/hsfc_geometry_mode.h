/*
 * hsfc_geometry_mode.h - Native processing-profile mapping for HSFC geometry.
 *
 * Inputs are stock release modes/areas.  The return value is a processing/
 * geometry profile selector consumed by the native pipeline, not a release
 * mode: its numbers overlap the mode enum (3/5/6), but the helper never
 * rewrites release mode or timing fields.  For example C15 (mode 6) in DX
 * maps to profile 5 while the release mode stays C15.
 *
 * Stock mapping: C15/FX -> profile3, C15/DX -> profile5.  The hook adds
 * C30/DX -> profile5.  Inputs are stock mode/area numbers, not menu IDs.
 */
#ifndef M3_HSFC_GEOMETRY_MODE_H
#define M3_HSFC_GEOMETRY_MODE_H
#include <stdint.h>

/* Distinct namespace for the returned native processing profiles.  Values
 * intentionally match the stock profile numbers but are not release modes. */
#define Z9_GEOM_C30 3u
#define Z9_GEOM_C60 5u
#define Z9_GEOM_C15 6u

/* Map stock mode/area to the native processing profile.  (C30,DX)->profile5,
 * (C15,DX)->profile5, (C15,FX)->profile3; invalid C15 areas keep profile6;
 * other modes and C30 FX keep their input mode.  The caller still owns
 * policy/area checks. */
uint32_t m3_hsfc_geometry_mode(uint32_t native_mode, uint32_t native_area);
#endif /* M3_HSFC_GEOMETRY_MODE_H */
