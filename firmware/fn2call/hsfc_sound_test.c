/* QEMU validation: mount the HSFC submenu scheme in the stock shutter-sound menu. */
#include <stdint.h>
#include <stddef.h>
#define FN(a, t) ((t)(uintptr_t)(a))
#define HSFC_TEST_HOLDER 0xa028d29b0ull
struct fn2r_menu_event { void *context; uint32_t event, target; uint16_t control; uint8_t reserved[6]; };
struct hsfc_sound_event { uintptr_t event; uintptr_t action; uintptr_t condition; uintptr_t target; };
extern void fn2r_hsfc_init(void);
extern void fn2r_hsfc_update_row(void *ctx);
void hsfc_sound_open(struct fn2r_menu_event *e);
static const uint8_t hsfc_sound_row[44] = {
    0xa7, 0x7e, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x45, 0x10, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0xa0, 0x7e, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x02, 0x00, 0x00, 0x00,
};
const struct hsfc_sound_event hsfc_sound_events[16] = {
    {0x290ull, 0x403b20c4ull, 0x0ull, 0x1ull},
    {0x291ull, 0x403b20c8ull, 0x403b2194ull, 0x6b8ull},
    {0x295ull, 0x403b208cull, 0x0ull, 0x6b8ull},
    {0x296ull, 0x403b20a4ull, 0x0ull, 0x6b8ull},
    {0x297ull, 0x403b20bcull, 0x0ull, 0x6b9ull},
    {0x298ull, (uintptr_t)hsfc_sound_open, 0x0ull, 0x6c6ull},
    {0x29dull, (uintptr_t)hsfc_sound_open, 0x0ull, 0x6c6ull},
    {0x2afull, 0x403b208cull, 0x403b217cull, 0x6b8ull},
    {0x2b0ull, 0x403b20a4ull, 0x403b217cull, 0x6b8ull},
    {0x2b1ull, (uintptr_t)hsfc_sound_open, 0x0ull, 0x6c6ull},
    {0x2b2ull, (uintptr_t)hsfc_sound_open, 0x0ull, 0x6c6ull},
    {0x2c0ull, (uintptr_t)hsfc_sound_open, 0x0ull, 0x6c6ull},
    {0x293ull, 0x403b2154ull, 0x403b21d0ull, 0x6b8ull},
    {0x315ull, 0x405065a8ull, 0x0ull, 0x6b8ull},
    {0x318ull, 0x0ull, 0x0ull, 0x6b9ull},
    {0x3caull, 0x0ull, 0x0ull, 0x6b8ull},
};
const uintptr_t hsfc_sound_event_ptrs[1] = { (uintptr_t)&hsfc_sound_events };
static void hsfc_sound_publish(void)
{
    *(volatile uint64_t *)(HSFC_TEST_HOLDER + 0x10u) = (uint64_t)(uintptr_t)hsfc_sound_row;
    *(volatile uint64_t *)(HSFC_TEST_HOLDER + 0x18u) = (uint64_t)(uintptr_t)hsfc_sound_event_ptrs;
    *(volatile uint16_t *)(HSFC_TEST_HOLDER + 0x20u) = 1u;
}
void hsfc_sound_open(struct fn2r_menu_event *e)
{
    if (!e) return;
    uint32_t old = e->target;
    e->target = 0x6b8u;
    if (old != 0x6c6u) return;
    fn2r_hsfc_init();
    FN(0x403adbac, void (*)(uint32_t, uint32_t))(2u, 0x6c6u);
}
void hsfc_sound_page_refresh(void *ctx)
{
    hsfc_sound_publish();
    FN(0x405a54b4, void (*)(void *))(ctx);
    hsfc_sound_publish();
    fn2r_hsfc_update_row(ctx);
}
void hsfc_sound_list_refresh(void *ctx)
{
    /* 1220 debug-menu pattern: publish our row and skip the stock audio list
     * refresh.  Stock 0x405a575c reaches the audio/DSP save path, which reads
     * unmodeled QEMU MMIO 0x1508xxxx; skipping it keeps the custom page safe. */
    hsfc_sound_publish();
    fn2r_hsfc_update_row(ctx);
}
