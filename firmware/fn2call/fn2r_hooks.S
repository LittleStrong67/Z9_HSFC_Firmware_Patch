#include "fn2r_quick_values.h"
.text
.align 2
.global fn2r_getter_hook
.type fn2r_getter_hook,%function
fn2r_getter_hook:
 and w8,w0,#0xffff
 mov w9,#0x1792
 cmp w8,w9
 b.eq .Lgetter_slow
 mov w9,#0x793d
 cmp w8,w9
 b.eq .Lgetter_slow
 b fn2r_original_get
.Lgetter_slow:
 stp x0,x1,[sp,#-176]!
 stp x2,x3,[sp,#16]
 stp x4,x5,[sp,#32]
 stp x6,x7,[sp,#48]
 stp x8,x9,[sp,#64]
 stp x10,x11,[sp,#80]
 stp x12,x13,[sp,#96]
 stp x14,x15,[sp,#112]
 stp x16,x17,[sp,#128]
 stp x18,x30,[sp,#144]
 bl fn2r_original_get
 str x0,[sp,#160]
 mov w2,w0
 ldp x0,x1,[sp]
 bl fn2r_getter_post
 ldp x0,x1,[sp]
 ldp x2,x3,[sp,#16]
 ldp x4,x5,[sp,#32]
 ldp x6,x7,[sp,#48]
 ldp x8,x9,[sp,#64]
 ldp x10,x11,[sp,#80]
 ldp x12,x13,[sp,#96]
 ldp x14,x15,[sp,#112]
 ldp x16,x17,[sp,#128]
 ldp x18,x30,[sp,#144]
 ldr x0,[sp,#160]
 add sp,sp,#176
 ret
.size fn2r_getter_hook,.-fn2r_getter_hook

.global fn2r_original_get
.type fn2r_original_get,%function
fn2r_original_get:
 .incbin "fn2r-original-get-prefix.bin"
 b fn2r_native_get_continue
.size fn2r_original_get,.-fn2r_original_get

/* Stock normal Quick compare site 0x40ED81BC.  At entry: w6 = target
 * (0 S, 1 CL, 2 CH); recall mask is at SP+16.  Only CH2 is extended;
 * other targets return to the original compare continuation with flags set. */
.global fn2r_quick_normal_extend
.type fn2r_quick_normal_extend,%function
fn2r_quick_normal_extend:
 cmp w6,#2
 b.eq .Ln_admitted
 b fn2r_quick_normal_cmp_continue
.Ln_admitted:
 stp x9,x10,[sp,#-16]!
 ldr w10,[sp,#32] /* original mask: SP+16 before push */
 b .Lprivate
.size fn2r_quick_normal_extend,.-fn2r_quick_normal_extend

/* Stock hold Quick compare site 0x40ED81F4.  At entry: w9 = target (hold
 * column), recall mask is at SP+56; after saving x9/x10 it is SP+72. */
.global fn2r_quick_hold_extend
.type fn2r_quick_hold_extend,%function
fn2r_quick_hold_extend:
 cmp w9,#2
 b.eq .Lh_admitted
 b fn2r_quick_hold_cmp_continue
.Lh_admitted:
 stp x9,x10,[sp,#-16]!
 ldr w10,[sp,#72]
.Lprivate:
 lsr w9,w10,#18
 mov w1,#0x2c15 /* tag 0xB0540000 >> 18, all 14 tag bits */
 cmp w9,w1
 b.ne .Lnative_ch
 /* bits12..14 are legacy v39 VR bits: ignore them (no VR support).
  * Release override is at v39 release bits15..17 (native/C15/C30/C60/C120). */
 ubfx w9,w10,#15,#3
 cmp w9,#1
 b.eq .Lc15
 cmp w9,#2
 b.eq .Lc30
 cmp w9,#3
 b.eq .Lc60
 cmp w9,#4
 b.eq .Lc120
 b .Lnative_ch
.Lc15:
 mov w1,#FN2R_QUICK_C15
 b .Lselected
.Lc30:
 mov w1,#FN2R_QUICK_C30
 b .Lselected
.Lc60:
 mov w1,#FN2R_QUICK_C60
 b .Lselected
.Lc120:
 mov w1,#FN2R_QUICK_C120
.Lselected:
 ldp x9,x10,[sp],#16
 b fn2r_quick_common_continue
.Lnative_ch:
 ldp x9,x10,[sp],#16
 b fn2r_quick_native_ch_continue
.size fn2r_quick_hold_extend,.-fn2r_quick_hold_extend

.section .note.GNU-stack,"",%progbits
