/* Stock-HSFC-menu live-setting stubs (derived from
 * WITH_CUS_HSFC_MENU=1).  Stock builds exclude the custom live-settings/menu
 * units; this file owns the public read APIs used by stock callers.
 *
 * m3_live_read unpacks Z9_live_condition_selection(): FINE -> JPEG_FINE,
 * RAW (original HSFC NORMAL) -> RAW_ONLY.  m3_live_admit is the header macro alias
 * m3_live_read(0, out); stock has no separate owner/gate/commit state.
 * Callers that need mode/area policy filtering use target_metadata() or the
 * policy API; no mode/area admissibility is decided here.
 */
#include "native_live_settings.h"

/*
 * Z9_live_condition_selection
 *   Build the stock selection from HSFC grade and G_RAWREC only (no mode check;
 *   consumers apply mode/photo/special/area policy themselves).
 *   FINE   -> codec=Z9_CODEC_HE_STAR (schema placeholder), option=JPEG_FINE.
 *   RAW (original HSFC NORMAL) -> codec=G_RAWREC normalized (HE if 4, else HE*), option=RAW_ONLY.
 *   Returns packed (codec << 32) | option.
 */
static uint64_t z9_live_selection_for(int fine, uint32_t raw)
{
    uint32_t option, codec;
    if (fine) {
        option = Z9_OPT_JPEG_FINE;
        codec = Z9_CODEC_HE_STAR;
    } else {
        option = Z9_OPT_RAW_ONLY;
        codec = (raw == Z9_CODEC_HE) ? Z9_CODEC_HE : Z9_CODEC_HE_STAR;
    }
    return ((uint64_t)codec << 32) | option;
}

uint64_t Z9_live_condition_selection(void)
{
    return z9_live_selection_for(Z9_HSFC_GRADE_IS_FINE(), Z9_HSFC_RAWREC_VALUE());
}

/* Backend selection uses the live HSFC grade; grade is intentionally not
 * cached (a mid-burst grade change may fall back to stock JPG). */
uint64_t Z9_live_condition_selection_backend(void)
{
    return z9_live_selection_for(Z9_HSFC_GRADE_IS_FINE(),
                                 Z9_HSFC_RAWREC_VALUE());
}

/*
 * m3_live_read
 *   Read current stock selection into out.
 *   FINE   -> option=Z9_OPT_JPEG_FINE, codec=Z9_CODEC_HE_STAR (placeholder).
 *   RAW (original HSFC NORMAL) -> option=Z9_OPT_RAW_ONLY, codec=G_RAWREC normalized (HE if 4,
 *             otherwise HE*), all from Z9_live_condition_selection().
 *   generation is fixed to 1 (stock menu has no commit generation).
 *   Returns 1 on success, 0 when out is NULL.
 */
int m3_live_read(void *user, struct m3_hsfc_settings *out)
{
    (void)user;
    if (!out) return 0;

    uint64_t condition_selection = Z9_live_condition_selection_backend();
    out->codec = (uint32_t)(condition_selection >> 32);
    out->option = (uint32_t)condition_selection;
    out->generation = 1u;
    return 1;
}

/*
 * m3_live_retire
 *   Stock-menu path has no custom per-frame owner/admission state to release.
 */
void m3_live_retire(void) {
}

/*
 * m3_live_busy
 *   Stock-menu path has no custom settings owner, so it is never busy.
 *   Returns 0.
 */
int m3_live_busy(void *user) {
    (void)user;
    return 0;
}

/*
 * m3_live_commit
 *   Stock menu owns commits; this stub never accepts a custom commit.
 *   Returns 0.
 */
int m3_live_commit(void *user, uint64_t expected,
                   const struct m3_hsfc_settings *next) {
    (void)user; (void)expected; (void)next;
    return 0;
}

/*
 * m3_live_hsfc_fine
 *   Z9 fine-byte hook.  For HSFC RAW (original HSFC NORMAL) let the stock fallback format path
 *   see FINE (fine byte 1); stock FINE keeps its original fine byte.  The
 *   custom RAW hooks still decide takeover from the real grade; only the
 *   stock writer/fallback sees this override.
 */
uint32_t m3_live_hsfc_fine(uint32_t mode, uint32_t original) {
    /* HSFC FINE fallback: supported HSFC modes use FINE.  mode is the getter
     * value passed by the wrapper. */
    if (!Z9_HSFC_MODE_SUPPORTED(mode))
        return original;
    return 1u; /* fine byte: 1 = FINE */
}
