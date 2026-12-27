#include "native_live_settings.h"
/* Host-test fallback; firmware strong definition lives in native_live_settings_stock.c. */
__attribute__((weak)) uint64_t Z9_live_condition_selection_backend(void)
{
    return Z9_live_condition_selection();
}
static uint16_t r16(const uint8_t*p){return(uint16_t)(p[0]|(uint16_t)p[1]<<8);}
static uint32_t r32(const uint8_t*p){return r16(p)|(uint32_t)r16(p+2)<<16;}
static uint64_t r64(const uint8_t*p){return r32(p)|(uint64_t)r32(p+4)<<32;}
/*
 * m3_auxiliary_scope
 *   Decide whether the auxiliary8/Nrmap copy path applies to one frame.
 *   kind: metadata kind (3 for the HSFC RAW path); mode: release mode;
 *   area: 0=FX, 1=DX; s: packed (codec<<32)|option selection.
 *   Returns 1 only for kind==3, RAW_ONLY option 0 and a frame that
 *   passes Z9_hsfc_target_allowed(mode, area): supported HSFC RAW (original HSFC NORMAL) mode
 *   (not FINE/stock fallback), C60 requires raw DX, C120 requires raw FX, and
 *   C15/C30 allow FX or DX.  The target policy is the single
 *   source for mode/fallback/area; this function only adds auxiliary-specific
 *   kind/codec/raw-option checks.  No side effects.
 */
#define M3_AUX_KIND_HSFC 3u
int m3_auxiliary_scope(uint32_t kind,uint32_t mode,uint32_t area,uint64_t s){
 if(kind!=M3_AUX_KIND_HSFC||!m3_sel_codec_ok(s))return 0;
 if(!Z9_hsfc_target_allowed(mode,area))return 0;
 return m3_sel_has_raw(s);
}
/*
 * m3_auxiliary_native_scope
 *   Decode the auxiliary scope directly from an M metadata object.
 *   ptr: M pointer (may be NULL); reads kind at +0, release mode at +0x24a0
 *   and area at +0x26c, then uses the current stock selection helper (or the
 *   custom atomic condition_selection in non-stock builds).
 *   Returns 1 only when m3_auxiliary_scope() accepts the decoded frame.
 */
uint32_t m3_auxiliary_native_scope(const void*ptr){
 if(!ptr)return 0;
 const uint8_t*M=ptr;
 uint64_t choice=Z9_live_condition_selection_backend();
 uint32_t kind=r32(M), mode=r32(M+0x24a0), area=r32(M+0x26c);
 if(!m3_auxiliary_scope(kind,mode,area,choice))return 0;
 /* C120 raw-area/JPEG-size metadata can be stale; effective area is FX and
  * RAW admission no longer gates on M+0x298.  Keep the shared target gate. */
 return 1;
}
static int span(uintptr_t p,size_t n){return p&&n&&p<=UINTPTR_MAX-n;}
static int overlap(uintptr_t p,size_t n,uintptr_t q,size_t m){return !span(p,n)||!span(q,m)||(p<q+m&&q<p+n);}
/*
 * m3_auxiliary8_copy
 *   Validate and copy a completed native auxiliary8/Nrmap view into owned
 *   private storage.  source/Y: native view (n bytes); area: 0=FX, 1=DX;
 *   descriptor: private 32-byte output; payload: 64-byte-aligned owned
 *   output with room bytes; n must cover the Y+0x158 descriptor.
 *   Requires Y[0x21] completion, kind11/format0, exact FX 384x256 or DX
 *   480x290 full canvas and crop descriptor, valid payload pointer and
 *   non-overlapping spans.  Returns copied canvas bytes (98,304 FX / 139,200
 *   DX), or 0 without modifying outputs when invalid.  The native descriptor
 *   is copied and its payload pointer is relocated to `payload`.
 */
size_t m3_auxiliary8_copy(const void*source,size_t n,uint32_t area,void*descriptor,void*payload,size_t room){
 const uint8_t*Y=source;
 if(!span((uintptr_t)Y,n)||n<0x178||area>1||!Y[0x21])return 0;
 const uint8_t*d=Y+0x158;const uint16_t w=area?480:384,h=area?290:256,x=area?96:0,y=area?34:0;
 /* Original4106640C initializer, original area0/1 tables, and native
  * descriptor byte-count/crop consumers. Kind11 is mono; format0 is8bit. */
 if(r32(d)!=11||r32(d+4)!=0||r16(d+8)!=w||r16(d+10)!=h||r16(d+12)!=w||r16(d+14)!=384||r16(d+16)!=256||r16(d+18)!=x||r16(d+20)!=y||r16(d+22))return 0;
 size_t bytes=(size_t)w*h;uintptr_t p=(uintptr_t)r64(d+24),out=(uintptr_t)payload,desc=(uintptr_t)descriptor;
 if(!span(p,bytes)||!span(out,room)||room<bytes||(out&63u)||!span(desc,32)||overlap(out,room,(uintptr_t)Y,n)||overlap(out,room,p,bytes)||overlap(desc,32,(uintptr_t)Y,n)||overlap(desc,32,p,bytes)||overlap(out,room,desc,32))return 0;
 volatile uint8_t*b=payload,*view=descriptor;
 for(size_t i=0;i<bytes;i++)b[i]=((const volatile uint8_t*)p)[i];
 /* Copy the native descriptor, then relocate its +24 payload pointer slot to
  * the private destination out. The intermediate source pointer is never
  * observed by callers; downstream must use this output descriptor. Keeping
  * the full 32-byte copy preserves the original code shape. */
 for(unsigned i=0;i<32;i++)view[i]=d[i];
 for(unsigned i=0;i<8;i++)view[24+i]=(uint8_t)(out>>(i*8));
 return bytes;
}
