#include "native_live_settings.h"
#include "native_preview_policy.h"
#define Z9_PREVIEW_PROP_GET(id) \
 ((uint32_t(*)(uint32_t))(uintptr_t)0x403e74a8u)(id)

static inline uint32_t Z9_preview_read32(uint64_t a){return *(const uint32_t*)(uintptr_t)a;}

/* m3_native_preview_parameters - stock preview-parameter hook (0x40eb2c48).
 * RAW-only HSFC frames switch kind 0->1 so they use the native NEF preview RC.
 * The photo-scoped context gate is not used here: this hook has no photo
 * argument and historically did not check photo. */
void m3_native_preview_parameters(uint64_t r,uint32_t mode,uint32_t kind,
 uint64_t statistics,uint64_t parameters){
 uint64_t m=r?*(const uint64_t*)(uintptr_t)(r+0x790):0;
 if(m){
  /* Cheap preview-only scope checks before reading stock selection/property. */
  if(kind==0u&&Z9_preview_read32(m)==3u){
   /* Use the current frame's M release mode, never the physical dial or a
    * residual Quick selection. Native mode (W1) remains unmodified. */
   uint64_t selection=Z9_live_condition_selection();
   uint32_t frame_mode=Z9_preview_read32(m+0x24a0);
   if(m3_sel_option(selection)==0u&&m3_sel_codec_ok(selection)){
    uint32_t special=Z9_PREVIEW_PROP_GET(Z9_PROP_HSFC_SPECIAL);
    if(Z9_hsfc_mode_choice_allowed(frame_mode,special,selection))
     kind=1u;
   }
  }
 }
 ((void(*)(uint64_t,uint32_t,uint32_t,uint64_t,uint64_t))(uintptr_t)
  0x40eb2d9c)(r,mode,kind,statistics,parameters);
}
