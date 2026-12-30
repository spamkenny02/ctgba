/* GBA implementation of the two drawing hooks used by field/tunnel_scene.c.
 * The native event loop still owns the course, iris, flicker and destination. */
#include "gba_tunnel.h"
#include "data/field_numbers_tables.h"
#include "data/field_screen_tables.h"
#include "field/field_frame.h"
#include "video/picture.h"
#include <string.h>
#include <tonc.h>

_Static_assert(sizeof(TunnelLine) == 16, "DMA must cover BG2PA through BG2Y");

static unsigned wave(unsigned phase)
{
    return 128 + sine_table[phase & 255u];
}

static void make_star(TunnelScratch *work)
{
    /* Only the inner 128x128 of a quadrant can be seen. Pack it once and
     * mirror the tile references around (120,80), with no OBJ allocation. */
    memset(work->star, 0, sizeof work->star);
    for (unsigned a = 0; a <= 64; ++a) {
        unsigned dx = sine_table[a], dy = sine_table[a + 64];
        unsigned value = 256;
        int speed = 256 + wave(a * 16) / 8;
        for (unsigned x = 0, y = 0; x < 128 * 256 && y < 128 * 256; x += dx, y += dy) {
            unsigned col = x >> 8, row = y >> 8;
            unsigned tile = (row / 8) * 16 + col / 8;
            unsigned shift = (col & 3) * 4;
            u16 *word = &work->star[tile][(row & 7) * 2 + ((col >> 2) & 1)];
            unsigned colour = 16 - ((value >> 8) & 15);
            *word = (u16)((*word & ~(15u << shift)) | (colour << shift));
            value = (value + speed) & 65535;
            if (!(value & 0xF00)) { value += 256; }
            --speed;
        }
    }
    dma3_cpy(&tile_mem[2][0], work->star, sizeof work->star);
    for (unsigned y = 0; y < 20; ++y) {
        for (unsigned x = 0; x < 30; ++x) {
            unsigned tx = x < 15 ? 14 - x : x - 15;
            unsigned ty = y < 10 ? 9 - y : y - 10;
            se_mem[28][y * 32 + x] = (u16)((tx + ty * 16 + (9 << 12)) |
                (x < 15 ? SE_HFLIP : 0) | (y < 10 ? SE_VFLIP : 0));
        }
    }
}

void TunnelPictureMake(void)
{
    picture_reset();
    picture.wide = picture.tall = true;
    picture.mode = 3;
    REG_DISPCNT = DCNT_MODE1;
    pal_bg_mem[0] = 0;
    /* BG2: 128 solid 8bpp tiles. Index zero is the black backdrop. */
    for (unsigned i = 0; i < 128; ++i) {
        u32 fill = (i + 1) * 0x01010101u;
        for (unsigned j = 0; j < 16; ++j) { tile8_mem[0][i].data[j] = fill; }
    }
    volatile u16 *map = (volatile u16 *)&se_mem[8][0];
    for (unsigned y = 0; y < 128; ++y) {
        unsigned start = wave(4 * y) / 2;
        for (unsigned x = 0; x < 128; x += 2) {
            unsigned t = (start + x) & 127;
            *map++ = (u16)(t | (((t + 1) & 127) << 8));
        }
    }
    TunnelScratch *work = gba_tunnel_scratch();
    make_star(work);
    memset(&work->scan, 0, sizeof work->scan);
    /* Fixed point equivalent of the native ground_size at the centre crop.
     * Each row's scale and X stay constant throughout the flight. */
    for (int y = 0; y <= 160; ++y) {
        int edge = y + 32;
        int twice_way = edge < 112 ? 2 * edge + 31 : 479 - 2 * edge;
        int d = 1920 - 7 * twice_way;
        int scale = (1020 * 8 * 256 + d / 2) / d;
        TunnelLine row = { .pa = (s16)scale, .x = 128 * 256 - 120 * scale };
        work->scan.page[0].line[y] = work->scan.page[1].line[y] = row;
    }
}

void TunnelPictureShow(unsigned frame)
{
    gba_tunnel_scratch()->scan.frame = frame;
}

/* Re-arm on every hardware VBlank, even if a game update missed one.
 * DMA1 and DMA2 remain dedicated to Direct Sound. */
static void tunnel_vblank(void)
{
    TunnelScratch *work = gba_tunnel_scratch();
    const TunnelPage *p = &work->scan.page[work->scan.front];
    REG_DMA0CNT = REG_DMA3CNT = 0;
    REG_BG2PA = p->line[0].pa;
    REG_BG2PB = REG_BG2PC = REG_BG2PD = 0;
    REG_BG2X = p->line[0].x;
    REG_BG2Y = p->line[0].y;
    REG_WIN0H = p->iris[0];
    REG_WININ = p->inside;
    REG_WINOUT = p->outside;
    for (unsigned i = 0; i < 160; ++i) { pal_bg_mem[i] = p->palette[i]; }
    REG_DMA0SAD = (u32)&p->line[1];
    REG_DMA0DAD = (u32)&REG_BG2PA;
    REG_DMA0CNT = DMA_HDMA | DMA_32 | 4;
    REG_DMA3SAD = (u32)&p->iris[1];
    REG_DMA3DAD = (u32)&REG_WIN0H;
    REG_DMA3CNT = DMA_HDMA | 1;
    REG_DISPCNT = p->display;
    gba_music_vblank();
}

static u16 fade(unsigned colour, unsigned level)
{
    if (level == 15) { return colour; }
    unsigned rb = ((colour & 0x7C1F) * level >> 4) & 0x7C1F;
    return (u16)(rb | (((colour & 0x03E0) * level >> 4) & 0x03E0));
}

void gba_tunnel_publish(bool first)
{
    TunnelScratch *work = gba_tunnel_scratch();
    unsigned next = work->scan.front ^ 1;
    TunnelPage *p = &work->scan.page[next];
    unsigned f = work->scan.frame;
    unsigned level = picture.brightness;
    for (unsigned i = 0; i < TUNNEL_GROUND_COLOURS; ++i) {
        unsigned c = tunnel_ground_blues[i] << 10;
        if (i >= 16 && i < 16 + TUNNEL_TINTS) {
            unsigned tint = tunnel_tint_shades[i - 16];
            c |= (wave(f) * tint >> 8) | ((wave(~f) * tint >> 8) << 5);
        } else {
            c |= tunnel_ground_reds[i];
        }
        p->palette[i + 1] = fade(c, level);
    }
    for (unsigned i = 0; i < 15; ++i) {
        p->palette[145 + i] = fade(tunnel_star_blues[1 + (i + 2 * f) % 15] << 10, level);
    }
    WindowEdge *edges = picture_window_edges(0);
    for (int y = 0; y < 160; ++y) {
        int distance = y < 80 ? 112 + 4 * (int)f : -4 * ((int)f + 1);
        p->line[y].y = distance * 256 + p->line[y].pa * (2 * y - 159) / 2;
        if (picture.window_main) {
            int left = (int)edges[y + 32].left - 8;
            int right = (int)edges[y + 32].right - 8;
            if (left < 0) { left = 0; }
            if (right > 240) { right = 240; }
            p->iris[y] = (u16)((left << 8) | right);
        }
    }
    unsigned layers = WIN_BG0 | WIN_BG2 | WIN_BLD;
    bool opening = picture.window_use[LAYER_1] & NSHVC_WIN1_INVERT;
    p->inside = opening ? layers : 0;
    p->outside = opening ? 0 : layers;
    p->display = DCNT_MODE1;
    if (picture.main && !picture.off) {
        p->display |= DCNT_BG0 | DCNT_BG2 | (picture.window_main ? DCNT_WIN0 : 0);
    }
    __asm__ volatile ("" ::: "memory");
    work->scan.front = next;
    if (first) {
        REG_BG0CNT = BG_CBB(2) | BG_SBB(28) | BG_REG_32x32 | BG_PRIO(0);
        REG_BG0HOFS = REG_BG0VOFS = 0;
        REG_BG2CNT = BG_CBB(0) | BG_SBB(8) | BG_AFF_128x128 | BG_WRAP | BG_PRIO(1);
        REG_WIN0V = 160;
        REG_BLDCNT = BLD_TOP(BLD_BG0) | BLD_STD | BLD_BOT(BLD_BG2);
        REG_BLDALPHA = 0x0808;
        irq_add(II_VBLANK, tunnel_vblank);
    }
}

void gba_tunnel_leave(void)
{
    irq_add(II_VBLANK, gba_music_vblank);
    REG_DMA0CNT = REG_DMA3CNT = 0;
    REG_DISPCNT = DCNT_MODE0;
    REG_BLDCNT = BLD_BLACK | BLD_ALL;
    REG_BLDALPHA = 0;
    REG_WININ = REG_WINOUT = 0;
    gba_video_set_brightness(0);
}
