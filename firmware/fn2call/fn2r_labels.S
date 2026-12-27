/* New-label-only resolver for authored labels in the v39 new-label ranges:
 * 0xC84/0xC85, 0xC9C..0xC9F and 0xCA0.  UI IDs remain 0x7EA0..0x7EA4 and are
 * never intercepted as labels.  C15/C30 use stock labels 0x95E/0x753.
 * Stock label site 0x4032E57C: w0=language, w1=label, x2=out, x3=bytes.
 * Existing labels replay the displaced stock instruction and continue at
 * native_text_continue unchanged. */
.text
.align 2
.global fn2r_label_hook
.type fn2r_label_hook,%function
fn2r_label_hook:
 str x8,[sp,#-16]!
 mrs x8,nzcv
 str x8,[sp,#8]
 cmp w1,#0xc84
 b.lo .Lstock_label
 cmp w1,#0xc85
 b.ls .Lnew_label
 cmp w1,#0xc9c
 b.lo .Lstock_label
 cmp w1,#0xc9f
 b.ls .Lnew_label
 cmp w1,#0xca0
 b.ne .Lstock_label
.Lnew_label:
 ldr x8,[sp,#8]
 msr nzcv,x8
 ldr x8,[sp],#16
 b fn2r_label_lookup
.Lstock_label:
 ldr x8,[sp,#8]
 msr nzcv,x8
 ldr x8,[sp],#16
 .inst 0xd2956709 /* stock 0x4032E57C: mov x9,#0xab38 */
 b native_text_continue
.size fn2r_label_hook,.-fn2r_label_hook
.section .note.GNU-stack,"",%progbits
