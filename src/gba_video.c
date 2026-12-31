/*
 * gba_video.c: GBA PPU backend (Mode 0/1/2, 240x160, 128 OBJ max, DMA3 in VBlank).
 */
#include "gba_platform.h"
#include <tonc.h>

static u16 s_bg_pal_shadow[256];
static s16 s_scroll_x[4];
static s16 s_scroll_y[4];
static u8  s_brightness = 15;
static u8  s_mode = 0;
static bool s_pal_dirty;

void gba_video_init(void)
{
    REG_DISPCNT = DCNT_MODE0 | DCNT_BG0 | DCNT_BG1 | DCNT_OBJ | DCNT_OBJ_1D;
    REG_BG0CNT  = BG_CBB(0) | BG_SBB(28) | BG_4BPP | BG_REG_32x32 | BG_PRIO(1);
    REG_BG1CNT  = BG_CBB(0) | BG_SBB(29) | BG_4BPP | BG_REG_32x32 | BG_PRIO(2);
    REG_BLDCNT  = BLD_BLACK | BLD_ALL;
    REG_BLDY    = 0;

    s_bg_pal_shadow[0] = RGB15(0, 0, 8);
    s_pal_dirty = true;
}

void gba_video_set_mode(u8 gba_mode)
{
    s_mode = gba_mode & 0x07u;
    REG_DISPCNT = (REG_DISPCNT & ~0x0007u) | s_mode;
}

void gba_video_set_brightness(u8 level_0_to_15)
{
    s_brightness = level_0_to_15 > 15 ? 15 : level_0_to_15;
    /* SNES INIDISP brightness 15 = full bright -> GBA BLDY 0; 0 = black -> BLDY 16. */
    REG_BLDY = 16u - (s_brightness == 15 ? 16u : s_brightness);
}

void gba_video_set_bg_palette(u16 index, u16 bgr15)
{
    if (index < 256u) {
        s_bg_pal_shadow[index] = bgr15 & 0x7FFFu;
        s_pal_dirty = true;
    }
}

/* Update the eight background palettes in one pass, leaving UI banks alone. */
void gba_video_set_bg_bank(const u16 *colours)
{
    for (unsigned i = 0; i < 128; ++i) {
        s_bg_pal_shadow[i] = colours[i] & 0x7fffu;
    }
    s_pal_dirty = true;
}

void gba_video_set_scroll(u8 bg, s16 x, s16 y)
{
    if (bg < 4u) {
        s_scroll_x[bg] = x;
        s_scroll_y[bg] = y;
    }
}

void gba_video_vblank_flush(void)
{
    if (s_pal_dirty) {
        /* Keep palette bank 15 (indices 240..255) untouched for gba_ui.c overlay. */
        dma3_cpy(pal_bg_mem, s_bg_pal_shadow, 240u * sizeof(u16));
        s_pal_dirty = false;
    }
    REG_BG0HOFS = (u16)s_scroll_x[0];
    REG_BG0VOFS = (u16)s_scroll_y[0];
    REG_BG1HOFS = (u16)s_scroll_x[1];
    REG_BG1VOFS = (u16)s_scroll_y[1];
    REG_BG2HOFS = (u16)s_scroll_x[2];
    REG_BG2VOFS = (u16)s_scroll_y[2];
    REG_BG3HOFS = (u16)s_scroll_x[3];
    REG_BG3VOFS = (u16)s_scroll_y[3];
}
