#include "native_gui.h"
#include "native_hud_quality.h"
#include "native_hud_remaining.h"
#include "native_live_settings.h"
/* #if Z9_SUPPORT_C60120 */
#include "native_c120_live_view.h"
/* #endif */
#ifndef FN
#define FN(a,t) ((t)(uintptr_t)(a))
#endif

static void wake(void);
static int plan(struct m3_hud_quality*p){
 /* Same getter sources as V39 native_hud_publish.c: never trust transient
  * direct photo/mode caches while the GUI/release state is in flight. */
 uint32_t photo=FN(Z9_NATIVE_PROP_GET,uint32_t(*)(uint32_t))(0x1d00u);
 uint32_t mode=FN(Z9_NATIVE_PROP_GET,uint32_t(*)(uint32_t))(0x1c26u);
 uint32_t special=FN(Z9_NATIVE_PROP_GET,uint32_t(*)(uint32_t))(0x1c8cu);
 uint64_t choice=Z9_live_condition_selection();
 return m3_hud_quality_plan(photo,mode,special,choice,p);
}
static uint32_t publish(uint8_t*record,uint32_t value){
 uint32_t*out=*(uint32_t**)(record+0x48);
 if(!out)out=(uint32_t*)(record+0x44);
 if(*out==value)return 0;
 *out=value;record[0x58]=1;return 1;
}
static int remaining_plan(uint32_t original,uint32_t*out){
 uint32_t mode=FN(Z9_NATIVE_PROP_GET,uint32_t(*)(uint32_t))(0x1c26u);
 uint64_t choice=Z9_live_condition_selection();
 return m3_hud_remaining_plan(
  FN(Z9_NATIVE_PROP_GET,uint32_t(*)(uint32_t))(0x1d00u),
  mode,
  FN(Z9_NATIVE_PROP_GET,uint32_t(*)(uint32_t))(0x1c8cu),
  Z9_HSFC_APPLIED_MODE_VALUE(),choice,original,
  r32((const void*)(uintptr_t)0xa0293498cull),out);
}
uint32_t m3_hud_remaining_callback(uint32_t v,void*record){
 uint32_t value;
 if(record==RECORD(24)&&remaining_plan(v,&value))return publish(record,value);
 return FN(0x406aefa0,uint32_t(*)(uint32_t,void*))(v,record);
}
uint32_t m3_hud_quality_callback(uint32_t v,void*record){
 struct m3_hud_quality p;
 if(record==RECORD(112)||record==RECORD(113)){
  uint32_t result;
  if(plan(&p)) result=publish(record,p.published_code);
  else result=FN(0x406a5afc,uint32_t(*)(uint32_t,void*))(v,record);
  /* HSFC RAW/FINE changes only 112/113; C120 118/120 must be requeued too. */
  Z9_c120_live_view_requeue();
  wake();
  return result;
 }
 return FN(0x406a5afc,uint32_t(*)(uint32_t,void*))(v,record);
}
uint32_t m3_hud_star_callback(uint32_t v,void*record){
 struct m3_hud_quality p;
 if(record==RECORD(116)&&plan(&p))return publish(record,p.star);
 return FN(0x406a5cb4,uint32_t(*)(uint32_t,void*))(v,record);
}
/* Native GUI queue mutex must already be held.  Write the current source to
 * one record, mark it dirty, and queue it with the native bounded protocol:
 * dedup, 127 entries max, QFULL on overflow.  Shared by queue_quality_locked(),
 * record 114's requeue and Z9_c120_live_view_requeue(); caller posts the
 * wake/event after the queue is prepared (Z89 requeue() has the same
 * marking/queue logic). */
void gui_record_requeue(uint32_t id,uint32_t source){
 volatile uint32_t*n=(void*)(uintptr_t)Z9_GUI_QUEUE_COUNT_ADDR;
 volatile uint32_t*indices=(void*)(uintptr_t)Z9_GUI_QUEUE_LIST_ADDR;
 uint8_t*rec=RECORD(id);
 w32(rec+0x10,FN(Z9_NATIVE_PROP_GET,uint32_t(*)(uint32_t))(source));
 rec[0x29]=1;
 unsigned count=*n,found=0;
 if(count>127){*(volatile uint8_t*)(uintptr_t)Z9_GUI_QUEUE_FULL_ADDR=1;return;}
 for(unsigned i=0;i<count;i++)if(indices[i]==id){found=1;break;}
 if(found)return;
 if(count==127)*(volatile uint8_t*)(uintptr_t)Z9_GUI_QUEUE_FULL_ADDR=1;
 else {indices[count]=id;*n=count+1;}
}
/* The secondary GUI lock may also be held, as in406B6F08. */
static void queue_quality_locked(void){
 /* Stock builds do not hook record 116 (star); queue quality 112/113 and
  * remaining record 24 for mode/quality changes. */
 for(unsigned j=0;j<3;j++){
  uint32_t id=j==0?112:j==1?113:24;
  gui_record_requeue(id,r32(RECORD(id)));
 }
/* #if Z9_SUPPORT_C60120 */
 /* Photo/live-view state (93) and photo/release-mode records (129/130) all
  * refresh C120 size records 118/120 here, before the caller's single wake. */
 Z9_c120_live_view_requeue();
/* #endif */
}
static void wake(void){FN(Z9_NATIVE_EVENT_SET,void(*)(void*,uint32_t))((void*)(uintptr_t)Z9_GUI_SERVICE_EVENT_ADDR,4);}
/* #if Z9_SUPPORT_C60120 */
/* Record 114 = OGRADE (ordinary JPEG grade, DS 0x06000605); C120 hook (always enabled).
 * FINE -> JPEG NORMAL changes that setting without changing 93/129/130.  Z8's
 * ordinary-code hook calls the original 0x406a5bd8, then requeues effective
 * file type 113 (source 0x211a) and C120 size 118/120. */
uint32_t Z9_hud_ordinary_grade_callback(uint32_t v,void*record){
 uint32_t result=Z9_GUI_CB_OCODE(v,(uint64_t)(uintptr_t)record);
 if(record==RECORD(114)){
  gui_record_requeue(113,r32(RECORD(113)));
  Z9_c120_live_view_requeue();
  /* Wake only after every record (113 and C120 118/120) is marked/queued. */
  wake();
 }
 return result;
}
/* #endif */
uint32_t m3_hud_mode_callback(uint32_t v,void*record){
 uint32_t result=FN(0x406a62c8,uint32_t(*)(uint32_t,void*))(v,record);
 /* Exact record pointer hooks only; never globally replace this callback,
  * which also serves unrelated properties. The original mode stays intact. */
 if(record==RECORD(93)||record==RECORD(129)||record==RECORD(130)){
  queue_quality_locked();wake();
 }
 return result;
}

void m3_hud_remaining_source_changed(void){
 uint32_t source=FN(Z9_NATIVE_PROP_GET,uint32_t(*)(uint32_t))(Z9_PROP_REMAINING_SOURCE),desired;
 if(!remaining_plan(source,&desired))return;
 FN(0x406a3eec,void(*)(void*))((void*)(uintptr_t)0xa03ff6a88ull);
 uint8_t*record=RECORD(24);uint32_t*out=*(uint32_t**)(record+0x48);
 if(!out)out=(uint32_t*)(record+0x44);
 int changed=*out!=desired;
 if(changed){
  /* Selection and mode use the same bounded native queue. This source hook
   * is needed when only the available budget changes and DSID2401 is equal. */
  volatile uint32_t*n=(void*)(uintptr_t)Z9_GUI_QUEUE_COUNT_ADDR;
  volatile uint32_t*indices=(void*)(uintptr_t)Z9_GUI_QUEUE_LIST_ADDR;
  w32(record+0x10,source);record[0x29]=1;
  uint32_t count=*n,found=0;
  if(count<=127)for(unsigned i=0;i<count;i++)if(indices[i]==24){found=1;break;}
  if(count>127||(!found&&count==127))*(volatile uint8_t*)(uintptr_t)Z9_GUI_QUEUE_FULL_ADDR=1;
  else if(!found){indices[count]=24;*n=count+1;}
 }
 FN(0x406a3ef0,void(*)(void*))((void*)(uintptr_t)0xa03ff6a88ull);
 if(changed)wake();
}
