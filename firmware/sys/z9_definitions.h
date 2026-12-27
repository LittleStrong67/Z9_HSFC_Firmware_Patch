#ifndef Z9_DEFINITIONS_H
#define Z9_DEFINITIONS_H
#include <stdint.h>
#include "z9_build_features.h"

/*
 * Z9 5.31/5.32 camera definitions shared by firmware, C120 helpers, HUD and
 * host tests. Keep semantic constants and fixed stock runtime/property
 * targets here (modes, areas, encodings, sizes, E requests/capacities, crops,
 * preview geometry, stock RAM words). Version-dependent hook addresses remain
 * in z9_target_vas.h; private runtime layout remains in native_runtime_layout.h.
 */

/* ---------------- property IDs ---------------- */
#define Z9_NATIVE_PROP_GET       0x406a3f54u
#define Z9_NATIVE_PROP_GET_STUB  0x403e74a8u

#define Z9_PROP_PHOTO_MODE       0x1D00u  /* 1 = photo */
#define Z9_PROP_APPLIED_MODE     0x1C26u  /* HSFC release mode */
#define Z9_PROP_IMAGE_AREA       0x0603u  /* 0 = FX, 1 = DX */
#define Z9_PROP_HSFC_SPECIAL     0x1C8Cu  /* 0 = normal */
#define Z9_PROP_HSFC_GRADE       0x04006F10u /* HSFC grade: 0=FINE, 1=RAW (original HSFC NORMAL) */
#define Z9_PROP_REMAINING_SOURCE 0x2401u  /* HUD remaining-count property; record 24 source */

/* GUI record source property IDs (record+0 source; see gui/native_gui.h).
 * These are used as record+0 sources; general property getter IDs remain
 * Z9_PROP_* above.  DS IDs 0x06000604/5/6 are ordinary type/grade/star.
 * Record 24 keeps its property name Z9_PROP_REMAINING_SOURCE; the SRC name
 * below is the record-source alias for the same 0x2401 value. */
#define Z9_GUI_SRC_REMAINING_SOURCE Z9_PROP_REMAINING_SOURCE /* record 24 source */

#define Z9_GUI_SRC_FILETYPE         0x211Au     /* effective image quality file type (record 113 source) */
#define Z9_GUI_SRC_EFFECTIVE_STAR   0x211Cu     /* effective JPEG star (record 116 source) */
#define Z9_GUI_SRC_M218C            0x218Cu     /* record 93 source: photo/live-view state */
#define Z9_GUI_SRC_QGRADE           0x2119u     /* record 112 source: effective JPEG grade */
#define Z9_GUI_SRC_OGRADE           0x06000605u /* record 114 source: ordinary JPEG grade */
#define Z9_GUI_SRC_OTYPE            0x06000604u /* record 115 source: ordinary file type */
#define Z9_GUI_SRC_OSTAR            0x06000606u /* record 117 source: ordinary star */
#define Z9_GUI_SRC_MPHOTO           0x2200u     /* record 129 source: photo mode */
#define Z9_GUI_SRC_MREL             0x2126u     /* record 130 source: release mode */

/* Fixed stock RAM words (identical in 5.31 and 5.32). */
#define Z9_APPLIED_MODE_ADDR     0xa03d9d218ull /* current applied release mode */
#define Z9_STOCK_RAWREC_ADDR     0xa03f1ea50ull /* G_RAWREC: 1=lossless, 3=HE*, 4=HE */
#define Z9_STOCK_HSFC_GRADE_ADDR 0xa03f50b88ull /* property 0x04006F10 HSFC grade: 0=FINE, 1=RAW (original HSFC NORMAL) */
#define Z9_RAW_TYPE_LOSSLESS     1u             /* G_RAWREC lossless value */
#define Z9_G_PHOTO_ADDR          0xa03f4a838ull /* current photo state */
#define Z9_G_RELMODE_ADDR        0xa03f52474ull /* current release mode */
#define Z9_G_RAREA_ADDR          0xa03d9d118ull /* G_RAREA image area; same as Z89 G_RAREA / Z9_DCF_G_RAREA */
#define Z9_METADATA_RELEASE_MODE_OFF 0x24a0u    /* M+0x24a0: release mode (Z8 M+0x24a0) */
#define Z9_METADATA_IMAGE_AREA_OFF   0x26cu     /* M+0x26c: image area (0=FX,1=DX) */

/* ---------------- modes / areas / encodings / options ---------------- */
#define Z9_PHOTO_MODE_PHOTO      1u
#define Z9_MODE_C30              3u
#define Z9_MODE_C120             4u
#define Z9_MODE_C60              5u
#define Z9_MODE_C15              6u

#define Z9_IMAGE_AREA_FX         0u
#define Z9_IMAGE_AREA_DX         1u

#define Z9_CODEC_HE_STAR         3u
#define Z9_CODEC_HE              4u
/* Tenc request budget selector at G_REQ+0xb8 (M3_REQ_BUDGET_ADDR). */
#define Z9_REQ_BUDGET_HE         2u
#define Z9_REQ_BUDGET_HE_STAR    4u

#define Z9_OPT_RAW_ONLY          0u
#define Z9_OPT_RAW_JPEG_FINE     2u
#define Z9_OPT_RAW_JPEG_NORMAL   4u
#define Z9_OPT_JPEG_FINE         8u
#define Z9_OPT_JPEG_NORMAL       10u

/* ---------------- RAW frame dimensions (uint32 packed h<<16 | w) ---------------- */
#define Z9_FX_W                  8280u
#define Z9_FX_H                  5520u
#define Z9_FX_DIMS               ((Z9_FX_H << 16) | Z9_FX_W)
#define Z9_DX_W                  5408u
#define Z9_DX_H                  3608u
#define Z9_DX_DIMS               ((Z9_DX_H << 16) | Z9_DX_W)

#define Z9_C120_RAW_W            4140u
#define Z9_C120_RAW_H            2756u
#define Z9_C120_DIMS             ((Z9_C120_RAW_H << 16) | Z9_C120_RAW_W)
#define Z9_C120_CROP_X           6u
#define Z9_C120_CROP_Y           2u
#define Z9_C120_CROP_W           4128u
#define Z9_C120_CROP_H           2752u
#define Z9_C120_CROP_LO          ((Z9_C120_CROP_Y << 16) | Z9_C120_CROP_X)
#define Z9_C120_CROP_HI          (((Z9_C120_CROP_Y + Z9_C120_CROP_H) << 16) | (Z9_C120_CROP_X + Z9_C120_CROP_W))

/* JPEG S dimensions alias the C120 crop width/height (canonical: Z9_C120_CROP_W/H). */
#define Z9_JPEG_S_W              Z9_C120_CROP_W
#define Z9_JPEG_S_H              Z9_C120_CROP_H

/* C120 NEF / JPEG preview geometry */
#define Z9_NEF_FHD_W             1620u
#define Z9_NEF_FHD_H             1080u
#define Z9_NEF_VGA_W             640u
#define Z9_NEF_VGA_H             424u
#define Z9_NEF_THUMB_W           160u
#define Z9_NEF_THUMB_H           120u
#define Z9_NEF_SUBIFD3_W         384u
#define Z9_NEF_SUBIFD3_H         256u
#define Z9_NEF_SUBIFD3_BYTES     (Z9_NEF_SUBIFD3_W * Z9_NEF_SUBIFD3_H)
#define Z9_NEF_SUBIFD3_DPI       300u

/* Auxiliary/SubIFD3 canvas: FX 384x256, DX 480x290 at (96,34). */
#define Z9_AUX_FX_W              384u
#define Z9_AUX_FX_H              256u
#define Z9_AUX_DX_W              480u
#define Z9_AUX_DX_H              290u
#define Z9_AUX_DX_X              96u
#define Z9_AUX_DX_Y              34u

/* ---------------- E payload / request / pool geometry ---------------- */
#define Z9_POOL_UNIT             0x00420a00u

#define M3_HE_BYTES              17139200u
#define M3_HE_REQUEST            17310720u
#define M3_HE_STAR_BYTES         28565504u
#define M3_HE_STAR_REQUEST       28737024u

#define M3_HE_DX_BYTES           7316992u
#define M3_HE_DX_REQUEST         7389184u
#define M3_HE_STAR_DX_BYTES      12194816u
#define M3_HE_STAR_DX_REQUEST    12238336u
#define M3_HE_STAR_DX_CAPACITY   0x00c61e00u

/* C120: HE one unit, HE* two units; no +0x200 per-E record on Z9.
 * Pool unit canonical: Z9_POOL_UNIT. */
#define Z9_C120_HE_BYTES         0x414800u
#define Z9_C120_HE_REQUEST       0x41f080u
#define Z9_C120_HE_STAR_BYTES    0x6cd000u
#define Z9_C120_HE_STAR_REQUEST  0x6d7880u
#define Z9_C120_HE_REQUEST_NEW       0x41f280u  /* Z8/Z89-style +0x200 per-E record request */
#define Z9_C120_HE_STAR_REQUEST_NEW  0x6d7a80u
#define Z9_C120_HE_UNITS         1u
#define Z9_C120_HE_STAR_UNITS    2u
#define Z9_C120_HE_STAR_CAPACITY 0x00841400u

/* C60 HE* uses the shared C30/C15 DX HE* E request, without an extra:
 *   C60 HE* : 0xBA1400 payload + 0xAA00 shared DX slack = 0xBABE00
 *             (M3_HE_STAR_DX_REQUEST, same as C30/C15 DX HE*)
 * C60 HE stays 0x6FA600 + 0x11A00 = 0x70C000 (M3_HE_DX_REQUEST). */
#define Z9_C60_HE_STAR_REQUEST   M3_HE_STAR_DX_REQUEST

/* ---------------- controls ---------------- */
#define Z9_TENC_SELECTOR         7u
#define Z9_HISTORY_MAX_FRAMES    120u
#define Z9_JPEG_SIZE_S           2u   /* M+0x298 */
#define Z9_TENC_INFO_MODE_OFF    0x48u
#define Z9_TENC_INFO_SELECTOR_OFF 0x08u
#define Z9_TENC_INFO_AREA_OFF    0x398u


/* ---------------- shared option predicate ---------------- */
static inline int z9_option_has_raw(uint32_t option)
{
    return option == Z9_OPT_RAW_ONLY ||
           option == Z9_OPT_RAW_JPEG_FINE ||
           option == Z9_OPT_RAW_JPEG_NORMAL;
}

#endif /* Z9_DEFINITIONS_H */
