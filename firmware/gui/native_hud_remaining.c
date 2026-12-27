#include "native_hsfc_policy.h"
/* m3_hud_remaining_plan - conservative HUD remaining bound for an eligible
 * HSFC RAW context.  Context filtering is owned by Z9_hsfc_context_allowed();
 * latched mode, RAW option and budget ranges stay local. */
int m3_hud_remaining_plan(uint32_t photo,uint32_t mode,uint32_t special,
 uint32_t latched_mode,uint64_t choice,uint32_t original,uint32_t available,
 uint32_t *out){
 if(!out||!Z9_hsfc_context_allowed(photo,mode,special,choice)||
    latched_mode!=mode||original>0x7fffffffu||available>0x7fffffffu)return 0;
 uint32_t option=(uint32_t)choice;
 if(option!=0&&option!=2&&option!=4)return 0;
 *out=original<available?original:available;return 1;
}
