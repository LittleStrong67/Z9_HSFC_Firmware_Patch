/* Stock-HSFC-menu view: only the public entry points used by stock callers
 * and Z9_live_condition_selection() (implemented in
 * native_live_settings_stock.c).  Stock builds exclude live-settings/menu
 * units; there is no live-settings owner or committed-selection cache. */
#include "native_hsfc_policy.h"
#include "hsfc_settings_record.h"
#include <stdint.h>

int m3_live_read(void*,struct m3_hsfc_settings*);
/* Stock menu has no separate commit owner: admission is just a settings read. */
#define m3_live_admit(out) m3_live_read(0, (out))
void m3_live_retire(void);

/* Stock selection: HSFC grade + G_RAWREC; implemented in
 * native_live_settings_stock.c. */
uint64_t Z9_live_condition_selection(void);
/* Backend selection: uses the active-frame grade cache while C frames drain. */
uint64_t Z9_live_condition_selection_backend(void);

