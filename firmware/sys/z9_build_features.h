#ifndef Z9_BUILD_FEATURES_H
#define Z9_BUILD_FEATURES_H

/* Central compile-time feature defaults for manual/host builds.
 * tools/build.py passes the current baseline values explicitly with -D;
 * those command-line definitions override every #ifndef default below.
 * This header only selects feature code and tunables at compile time; it
 * does not configure the running camera or its menus.  Per-unit probe macros
 * (M3_PROBE_*) remain local to their C files, and recipe/version-only values
 * (M3_DISPLACED_ORR_WORD, Z9_FW_531)
 * stay in tools/build.py. */

/* ---- HSFC modes: C60 and C120 are enabled together ---- */
/* Z9_SUPPORT_C60120 feature macro removed: C60/C120 are always enabled.
 * Original definition kept as trace:
 * #ifndef Z9_SUPPORT_C60120
 * #define Z9_SUPPORT_C60120 0
 * #endif */

/* ---- backend / geometry ---- */
/* RAW+RAW dual-card support is unconditional; no feature switch. */

#ifndef M3_NEF_S_KIND
#define M3_NEF_S_KIND 0
#endif

#ifndef M3_VIRTUAL_NRMAP
#define M3_VIRTUAL_NRMAP 0
#endif
#ifndef M3_VIRTUAL_NRMAP_VALUE
#define M3_VIRTUAL_NRMAP_VALUE 0
#endif

#ifndef M3_PROBE_ALLOW_FULL_HE_DX
#define M3_PROBE_ALLOW_FULL_HE_DX 0
#endif

/* ---- pre-capture READY_MARGIN recalibration ---- */
/* READY_MARGIN recalibration is always enabled; the former 0.5s cap /
 * Z9_PRECAPTURE_LIMIT path was removed. */
#ifndef Z9_PRECAPTURE_LIMIT_RECAL
#define Z9_PRECAPTURE_LIMIT_RECAL 1
#endif

/* ---- DCF remaining-count feature (NEF-aware plan) ---- */
#ifndef Z9_DCF_NEF_COUNT
#define Z9_DCF_NEF_COUNT 0
#endif

#endif /* Z9_BUILD_FEATURES_H */
