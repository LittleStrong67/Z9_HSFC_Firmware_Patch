/*
 * C120 NEF MakerNote CropHiSpeed helper.
 *
 * Z8 reference:
 *   firmware/Z9_precapture_nef.c: fix1b_c120() rewrites MakerNote 0x001b
 *   while Z8 builds its NEF header (Z9_precapture_write.c prepare() -> build()),
 *   before emitting the header.  The stock C120 JPEG header carries the FX
 *   full-frame value [11,8280,5520,8280,5520,0,0], but the C120 readout/NEF
 *   is 4140x2756, so the 7-short CropHiSpeed value becomes
 *   [11,4140,2756,4140,2756,0,0].
 *
 * This project implementation:
 *   This project keeps the stock NEF job/finalize, so the equivalent point is after
 *   stock finalize 0x406c8d98 and before header/total/write (see
 *   native_he_backend.c m3_probe_compose()).  This file re-parses the built
 *   NEF/TIFF header:
 *     IFD0 -> ExifIFD (0x8769) -> MakerNote (0x927c) -> Nikon TIFF
 *           -> MakerNote IFD entry 0x001b (SHORT, count 7)
 *   and patches the 14-byte value in place.  The MakerNote must be at least
 *   64 bytes and start with the 14-byte Nikon prefix used by Z89 nikon2
 *   ("Nikon\0" + 02 11 00 00 + "II*\0"); this was verified against a real
 *   stock Z9 NEF MakerNote (146142 bytes).  Only the exact stock full-frame
 *   value is rewritten; an already-C120 value is accepted idempotently in
 *   this project.  Any other value or malformed header returns 0 so the backend can
 *   abort the private NEF compose instead of writing a wrong NEF.
 *
 * Z8 vs this project:
 *   - Z8 applies fix1b_c120() during its own header build and rejects an
 *     already-C120 value.  This project applies the equivalent fix after stock
 *     finalize and accepts already-C120 as a safe no-op.
 *   - Z8 failure makes the NEF build fail (JPEG kept); this project failure sets
 *     Z9_FAULT_C120_NEF_PATCH_FAIL (19) and aborts the private compose.
 *   - Z8 selects C120 by frame geometry (rw/rh == Z9_C120_DIMS); this project selects
 *     C120 by release mode (Z9_MODE_C120), then validates the tag shape/values.
 */
#include "native_c120_nef.h"

/* Low-level TIFF helpers stay static inline (payload-sensitive codegen). */
static inline uint16_t le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static inline uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static inline int span(size_t len, uint32_t off, size_t need)
{
    return off <= len && need <= len - off;
}


/*
 * Find a 12-byte TIFF entry in the IFD at `ifd_off`, relative to `base`.
 * base/len: buffer and its byte length; ifd_off: IFD offset from base.
 * wanted: tag id (ExifIFD 0x8769, MakerNote 0x927c, CropHiSpeed 0x001b).
 * On success: type/count describe the entry, data points at its value
 * (inline in the entry if <=4 bytes, otherwise at the referenced offset),
 * data_len is count*element size.  Supported types: 3=SHORT, 4=LONG,
 * 7=UNDEFINED.  Returns 1 when found in bounds, 0 otherwise.
 */
static inline int find_entry(const uint8_t *base, size_t len, uint32_t ifd_off,
                      uint16_t wanted, uint16_t *type, uint32_t *count,
                      const uint8_t **data, size_t *data_len)
{
    if (!span(len, ifd_off, 2u))
        return 0;
    uint32_t n = le16(base + ifd_off);
    if (!span(len, ifd_off + 2u, (size_t)n * 12u))
        return 0;

    for (uint32_t i = 0; i < n; ++i) {
        const uint8_t *e = base + ifd_off + 2u + i * 12u;
        uint16_t tag = le16(e);
        if (tag != wanted)
            continue;

        uint16_t t = le16(e + 2);
        uint32_t c = le32(e + 4);
        uint32_t elem = 0;
        if (t == 3u) elem = 2u;
        else if (t == 4u) elem = 4u;
        else if (t == 7u) elem = 1u;
        else return 0;

        if (c != 0 && (uint64_t)c * elem > 0x1000000u)
            return 0;
        size_t bytes = (size_t)c * elem;
        if (bytes <= 4u) {
            *type = t;
            *count = c;
            *data = e + 8u;
            *data_len = bytes;
            return 1;
        }

        uint32_t off = le32(e + 8);
        if (!span(len, off, bytes))
            return 0;
        *type = t;
        *count = c;
        *data = base + off;
        *data_len = bytes;
        return 1;
    }
    return 0;
}

/*
 * Fill the seven expected C120 CropHiSpeed values
 * [11, 4140, 2756, 4140, 2756, 0, 0] (code, full w/h, window w/h, origin).
 * `out` may be NULL.  Also used by the host contract tests.
 */
void c120_crop_hi_speed_values(uint16_t out[7])
{
    static const uint16_t v[7] = {
        11u, Z9_C120_RAW_W, Z9_C120_RAW_H, Z9_C120_RAW_W, Z9_C120_RAW_H, 0u, 0u
    };
    if (out)
        for (unsigned i = 0; i < 7u; ++i)
            out[i] = v[i];
}

/*
 * Validate/patch a 14-byte MakerNote 0x001b CropHiSpeed value in place.
 * Accepts the exact stock FX full-frame value
 * [11,8280,5520,8280,5520,0,0] (rewritten to C120) or an already-C120 value
 * (idempotent no-op; Z8's fix1b_c120 only accepts the stock value because it
 * runs during its own header build).  Returns 1 when the value is now C120;
 * 0 for NULL/too-short data or any unexpected value.  No bytes are changed
 * unless the full 7-short value matches.
 */
int c120_fix_crop_hi_speed(uint8_t *data, size_t len)
{
    static const uint16_t jpeg_full[7] = {11u, Z9_FX_W, Z9_FX_H, Z9_FX_W, Z9_FX_H, 0u, 0u};
    static const uint16_t c120[7] = {11u, Z9_C120_RAW_W, Z9_C120_RAW_H,
                                     Z9_C120_RAW_W, Z9_C120_RAW_H, 0u, 0u};
    if (!data || len < 14u)
        return 0;

    int is_full = 1, is_c120 = 1;
    for (unsigned i = 0; i < 7u; ++i) {
        uint16_t v = le16(data + 2u * i);
        if (v != jpeg_full[i]) is_full = 0;
        if (v != c120[i]) is_c120 = 0;
    }
    if (is_c120)
        return 1;
    /* Z89 fix1b_c120 strict check: accept only the exact stock full-FX value
     * for rewriting; any other value is rejected and no bytes are changed. */
    if (!is_full)
        return 0;
    for (unsigned i = 0; i < 7u; ++i)
        put16(data + 2u * i, c120[i]);
    return 1;
}

/*
 * Parse a built NEF/TIFF header and patch MakerNote 0x001b to C120.
 *
 * Path: TIFF header (II/42) -> IFD0 -> ExifIFD (0x8769) -> MakerNote
 * (0x927c) -> Nikon prefix -> MakerNote TIFF -> IFD entry 0x001b
 * (SHORT, count 7).  This is the post-finalize equivalent in this project of Z8's
 * fix1b_c120() during its own NEF header build; see native_he_backend.c
 * m3_probe_compose() for the call site/timing.
 *
 * Returns 1 when the tag is structurally valid and now holds the C120 value
 * (including already-C120), 0 on any parse/type/count/value mismatch.
 * Only the 14-byte value is modified after all checks pass.
 */
int c120_nef_patch_crop_hi_speed(uint8_t *header, size_t header_len)
{
    if (!header || header_len < 8u || header[0] != 'I' || header[1] != 'I' ||
        le16(header + 2) != 42u)
        return 0;

    uint32_t ifd0 = le32(header + 4);
    uint16_t type = 0; uint32_t count = 0; size_t dlen = 0;
    const uint8_t *data = 0;

    /* IFD0 -> ExifIFD (0x8769). */
    if (!find_entry(header, header_len, ifd0, 0x8769u, &type, &count, &data, &dlen) ||
        type != 4u || count != 1u || dlen != 4u)
        return 0;
    uint32_t exif_off = le32(data);
    if (!span(header_len, exif_off, 2u))
        return 0;

    /* ExifIFD -> MakerNote (0x927c).  Z89 and a real stock Z9 NEF use the
     * same 14-byte Nikon prefix and a MakerNote well over 64 bytes. */
    if (!find_entry(header, header_len, exif_off, 0x927cu, &type, &count, &data, &dlen))
        return 0;
    if (dlen < 64u)
        return 0;
    {
        static const uint8_t prefix[14] = {
            'N', 'i', 'k', 'o', 'n', 0, 2, 0x11, 0, 0, 'I', 'I', 0x2a, 0
        };
        for (unsigned i = 0; i < 14u; ++i)
            if (data[i] != prefix[i])
                return 0;
    }

    /* Nikon MakerNote: 10-byte header + 8-byte TIFF header (covered above),
     * then its own little-endian TIFF entries. */
    const uint8_t *mn = data + 10u;
    size_t mn_len = dlen - 10u;
    if (!span(mn_len, 0u, 8u) || mn[0] != 'I' || mn[1] != 'I' || le16(mn + 2) != 42u)
        return 0;
    uint32_t mn_ifd = le32(mn + 4);

    if (!find_entry(mn, mn_len, mn_ifd, 0x001bu, &type, &count, &data, &dlen))
        return 0;
    if (type != 3u || count != 7u || dlen < 14u)
        return 0;

    return c120_fix_crop_hi_speed((uint8_t *)(uintptr_t)data, 14u);
}



/* 0.7.1 confirmed camera fix: ImageSizeRAW (MakerNote 0x003e) = 3 = Small.
 * The stock NEF leaf wrote 1 (Large) from M+0x29c=0.  Patch the finalized
 * MakerNote entry in place; only IFD0->Exif->MakerNote is walked. */
int c120_nef_patch_image_size_small(uint8_t *header, size_t header_len)
{
    if (!header || header_len < 8u ||
        header[0] != 'I' || header[1] != 'I' || le16(header + 2) != 42u)
        return 0;
    uint32_t ifd0 = le32(header + 4);
    uint16_t type = 0; uint32_t count = 0; size_t dlen = 0;
    const uint8_t *data = 0;
    if (!find_entry(header, header_len, ifd0, 0x8769u, &type, &count, &data, &dlen) ||
        type != 4u || count != 1u || dlen != 4u)
        return 0;
    uint32_t exif_off = le32(data);
    if (!find_entry(header, header_len, exif_off, 0x927cu, &type, &count, &data, &dlen))
        return 0;
    if (!data || dlen < 64u)
        return 0;
    static const uint8_t prefix[14] = {
        'N', 'i', 'k', 'o', 'n', 0, 2, 0x11, 0, 0, 'I', 'I', 0x2a, 0
    };
    for (unsigned i = 0; i < 14u; ++i)
        if (data[i] != prefix[i])
            return 0;
    const uint8_t *mn = data + 10u;
    size_t mn_len = dlen - 10u;
    if (!span(mn_len, 0u, 8u) || mn[0] != 'I' || mn[1] != 'I' || le16(mn + 2) != 42u)
        return 0;
    uint32_t mn_ifd = le32(mn + 4);
    const uint8_t *v = 0; size_t vlen = 0;
    if (!find_entry(mn, mn_len, mn_ifd, 0x003eu, &type, &count, &v, &vlen))
        return 0;
    if (type != 3u || count != 1u || vlen != 2u || !v)
        return 0;
    put16((uint8_t *)(uintptr_t)v, 3u);
    return 1;
}

#if M3_C120_NEF_SHIFT
/* ---- 0.7.1 experiment: C120 NEF shift (Z89 HN15 nef_shift equivalent) ---- */

static inline uint64_t le64(const uint8_t *p)
{
    return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32);
}

static void put64(uint8_t *p, uint64_t v)
{
    for (unsigned i = 0; i < 8u; ++i) {
        p[i] = (uint8_t)v;
        v >>= 8;
    }
}

/* CCITT-FALSE, as in NEFInfo block CRC16 (Z89 crc16). */
static uint16_t crc16_ccitt(const uint8_t *p, size_t n)
{
    uint32_t c = 0xffffu;
    while (n--) {
        c ^= (uint32_t)*p++ << 8;
        for (unsigned i = 0; i < 8u; ++i)
            c = (c & 0x8000u) ? (((c << 1) ^ 0x1021u) & 0xffffu)
                              : ((c << 1) & 0xffffu);
    }
    return (uint16_t)c;
}

int c120_nef_compute_shift(uint64_t m, uint8_t out[20])
{
    if (!m || !out)
        return 0;
    /* Same context layout as Z89 nef_shift(): the stock leaf
     * 0x406e7114 receives x0=ctx, x1=ctx+0x10, x2=ctx+0x30. */
    uint8_t ctx[0x60] __attribute__((aligned(16)));
    uint8_t res[20] __attribute__((aligned(8)));
    for (unsigned i = 0; i < sizeof ctx; ++i) ctx[i] = 0;
    for (unsigned i = 0; i < sizeof res; ++i) res[i] = 0;
    put64(ctx + 0x18, m);
    for (unsigned i = 0; i < 4u; ++i) ctx[0x30 + i] = (i == 0) ? 1u : 0u;
    put64(ctx + 0x40, (uint64_t)(uintptr_t)res);
    put64(ctx + 0x50, (uint64_t)(uintptr_t)res);
    ((void (*)(uint64_t, uint64_t, uint64_t))(uintptr_t)0x406e7114u)(
        (uint64_t)(uintptr_t)ctx,
        (uint64_t)(uintptr_t)(ctx + 0x10),
        (uint64_t)(uintptr_t)(ctx + 0x30));
    if (le32(ctx + 4) != 20u ||
        le64(ctx + 0x50) != (uint64_t)(uintptr_t)(res + 20))
        return 0;
    for (unsigned i = 0; i < 4u; ++i) {
        if (res[i] < '0' || res[i] > '9')
            return 0;
    }
    for (unsigned i = 0; i < 20u; ++i) out[i] = res[i];
    return 1;
}

static int c120_patch_nefinfo_block8(uint8_t *header, size_t header_len,
                                     uint32_t ifd_off, const uint8_t shift[20])
{
    uint16_t type = 0; uint32_t count = 0; size_t dlen = 0;
    const uint8_t *data = 0;
    if (!find_entry(header, header_len, ifd_off, 0xc7d5u, &type, &count, &data, &dlen))
        return 0;
    if (!data || dlen < 10u + 8u || dlen < 10u + le32(data + 10u + 4u) + 2u)
        return 0;
    const uint8_t *tiff = data + 10u;
    size_t tlen = dlen - 10u;
    if (tiff[0] != 'I' || tiff[1] != 'I' || le16(tiff + 2) != 42u)
        return 0;
    uint32_t nifd = le32(tiff + 4);
    const uint8_t *blk = 0; size_t blen = 0;
    if (!find_entry(tiff, tlen, nifd, 0x0008u, &type, &count, &blk, &blen))
        return 0;
    if (type != 7u || count != 24u || blen != 24u || !blk)
        return 0;
    if (blk[0] != '0' || blk[1] != '1' || blk[2] != '0' || blk[3] != '0')
        return 0;
    uint8_t *p = (uint8_t *)(uintptr_t)blk;
    /* "0100" + shift[4..19] + two zero bytes + CRC16. */
    for (unsigned i = 0; i < 4u; ++i) p[i] = '0' + (i == 0 ? 0 : (i == 1 ? 1 : 0));
    for (unsigned i = 0; i < 16u; ++i) p[4u + i] = shift[4u + i];
    p[20] = 0; p[21] = 0;
    uint16_t crc = crc16_ccitt(p, 22u);
    p[22] = (uint8_t)crc; p[23] = (uint8_t)(crc >> 8);
    return 1;
}

int c120_nef_patch_shift(uint8_t *header, size_t header_len, const uint8_t shift[20])
{
    if (!header || header_len < 8u || !shift ||
        header[0] != 'I' || header[1] != 'I' || le16(header + 2) != 42u)
        return 0;
    uint32_t ifd0 = le32(header + 4);
    uint16_t type = 0; uint32_t count = 0; size_t dlen = 0;
    const uint8_t *data = 0;
    /* IFD0 -> ExifIFD -> MakerNote -> MakerNote IFD 0x0054 (20 bytes). */
    if (!find_entry(header, header_len, ifd0, 0x8769u, &type, &count, &data, &dlen) ||
        type != 4u || count != 1u || dlen != 4u)
        return 0;
    uint32_t exif_off = le32(data);
    if (!find_entry(header, header_len, exif_off, 0x927cu, &type, &count, &data, &dlen))
        return 0;
    if (!data || dlen < 64u)
        return 0;
    static const uint8_t prefix[14] = {
        'N', 'i', 'k', 'o', 'n', 0, 2, 0x11, 0, 0, 'I', 'I', 0x2a, 0
    };
    for (unsigned i = 0; i < 14u; ++i)
        if (data[i] != prefix[i])
            return 0;
    const uint8_t *mn = data + 10u;
    size_t mn_len = dlen - 10u;
    if (!span(mn_len, 0u, 8u) || mn[0] != 'I' || mn[1] != 'I' || le16(mn + 2) != 42u)
        return 0;
    uint32_t mn_ifd = le32(mn + 4);
    const uint8_t *s54 = 0; size_t s54_len = 0;
    if (!find_entry(mn, mn_len, mn_ifd, 0x0054u, &type, &count, &s54, &s54_len))
        return 0;
    if (type != 7u || count != 20u || s54_len != 20u || !s54)
        return 0;
    uint8_t *dst = (uint8_t *)(uintptr_t)s54;
    for (unsigned i = 0; i < 20u; ++i) dst[i] = shift[i];

    /* SubIFDs: find the raw IFD's NEFInfo (0xc7d5) and patch block 8. */
    const uint8_t *subs = 0; size_t subs_len = 0;
    if (!find_entry(header, header_len, ifd0, 0x014au, &type, &count, &subs, &subs_len) ||
        type != 4u || subs_len != 24u || count != 6u)
        return 0;
    int patched = 0;
    for (unsigned i = 0; i < 6u; ++i) {
        uint32_t sub = le32(subs + 4u * i);
        uint16_t t2 = 0; uint32_t c2 = 0; size_t l2 = 0; const uint8_t *d2 = 0;
        if (!find_entry(header, header_len, sub, 0xc7d5u, &t2, &c2, &d2, &l2))
            continue;
        if (c120_patch_nefinfo_block8(header, header_len, sub, shift)) {
            patched = 1;
            break;
        }
    }
    return patched;
}
#endif /* M3_C120_NEF_SHIFT */
