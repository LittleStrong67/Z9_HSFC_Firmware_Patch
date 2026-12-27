/* Stock menu lookup hook for the minimal HSFC leaf (ID 0x6C6).
 * 0x403D6618 is the native lookup(slot,index); for slot2/0x6C6 return the
 * writable leaf state at 0xA04E3EF40, otherwise replay the copied stock body.
 * Return scratch registers/flags emulate the stock slot2 lookup. */
.text
.align 2
.global fn2r_menu_lookup_hook
.type fn2r_menu_lookup_hook,%function
fn2r_menu_lookup_hook:
 cmp w0,#2
 b.ne fn2r_menu_original_lookup
 and w8,w1,#0xffff
 mov w9,#0x6c6
 cmp w8,w9
 b.ne fn2r_menu_original_lookup
 /* HSFC leaf keeps the original v39 free ID 0x6C6.
  * Allow parent/release/leaf callers for 0x6C6 only. */
 movz x8,#0x9790
 movk x8,#0x290,lsl #16
 movk x8,#0xa,lsl #32
 movk x8,#0x0,lsl #48
 cmp x19,x8
 b.eq .Llookup_allow
 movz x8,#0x9d90
 movk x8,#0x290,lsl #16
 movk x8,#0xa,lsl #32
 movk x8,#0x0,lsl #48
 cmp x19,x8
 b.eq .Llookup_allow
 movz x8,#0xef40
 movk x8,#0x4e3,lsl #16
 movk x8,#0xa,lsl #32
 movk x8,#0x0,lsl #48
 cmp x19,x8
 b.ne fn2r_menu_original_lookup
.Llookup_allow:
 movz x0,#0xef40
 movk x0,#0x4e3,lsl #16
 movk x0,#0xa,lsl #32
 movk x0,#0x0,lsl #48
 b .Llookup_return
.size fn2r_menu_lookup_hook,.-fn2r_menu_lookup_hook
.global fn2r_menu_original_lookup
.type fn2r_menu_original_lookup,%function
fn2r_menu_original_lookup:
 .incbin "original-getter.bin"
.size fn2r_menu_original_lookup,.-fn2r_menu_original_lookup
.Llookup_return:
 /* Same slot2 returned scratch/NZCV as the stock lookup. */
 movz x8,#0x5de8
 movk x8,#0x32d,lsl #16
 movk x8,#0xa,lsl #32
 movk x8,#0x0,lsl #48
 ldr x8,[x8,#16]
 and w9,w1,#0xffff
 mov w10,#0x60
 cmp w10,#100
 ret
.section .note.GNU-stack,"",@progbits
