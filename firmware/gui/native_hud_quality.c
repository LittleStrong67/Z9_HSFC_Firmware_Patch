#include "native_hud_quality.h"
#include "native_hsfc_policy.h"
/* P467: original406A5AFC and jump table4347A9E8 map native type0 to
 * RAW+JPEG/grade, type1 to RAW/code3, and type3 to JPEG/grade+5.
 * 1C1C is JPEG star, not the RAW compression enum. HE4/HE-star3 are checked separately.
 * Wired to GUI records 112/113 by native_hud_publish.c; those records and the
 * C120 size records are requeued by the native GUI refresh path. */
/* m3_hud_quality_plan - map a committed HSFC choice to a GUI quality code,
 * only in an eligible custom-HSFC context.  NULL out is a local guard; the
 * photo/special/codec/mode/grade gate is expanded directly below. */
int m3_hud_quality_plan(uint32_t photo,uint32_t mode,uint32_t special,
 uint64_t choice,struct m3_hud_quality *out){
 /* Gate expanded here instead of calling Z9_hsfc_context_allowed():
  * photo, special, choice codec, supported mode and HSFC grade RAW. */
 if(!out||photo!=Z9_PHOTO_MODE_PHOTO||special!=0u||
    !Z9_SEL_CODEC_OK(choice)||Z9_hsfc_should_fallback_to_stock(mode))return 0;
 uint32_t type,grade=0,code;
 switch((uint32_t)choice){
 case 0:type=1;code=3;break;
 case 2:type=0;code=0;break;
 case 4:type=0;grade=1;code=1;break;
 case 8:type=3;code=5;break;
 case 10:type=3;grade=1;code=6;break;
 default:return 0;
 }
 out->native_type=type;out->jpeg_grade=grade;out->star=0;out->published_code=code;
 return 1;
}
