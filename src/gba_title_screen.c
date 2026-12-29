/*
 * gba_title_screen.c: Pixel-perfect Mode 1 Chrono Trigger Title Screen
 * (hardware-rotated affine BG2 pendulum, exact SNES 'CHRONO' + 'TRIGGER' logo,
 * official TITLE_MUSIC_ID = 0x30) using ZERO EWRAM!
 */
#include "gba_platform.h"
#include "gba_ui.h"
#include "title_assets.h"
#include "title_logo.h"
#include <string.h>
#include <tonc.h>

extern void gba_music_play(u8 song_id);
extern void gba_music_mix_frame(void);

#define TITLE_MUSIC_ID 0x30u

static void hide_all_oam(void)
{
    for (u32 i = 0; i < 128u; i++) {
        oam_mem[i].attr0 = ATTR0_HIDE;
    }
}

static void draw_title_parts(u32 *oam_idx, const TitleLogoPart *parts, u32 count, s16 ax, s16 ay)
{
    for (u32 i = 0; i < count && *oam_idx < 128u; i++) {
        const TitleLogoPart *pt = &parts[i];
        s16 ox = (s16)(ax + pt->x);
        s16 oy = (s16)(ay + pt->y);
        u16 pal = (u16)(pt->flags & 7u);
        u16 hf  = (pt->flags & 0x10u) ? ATTR1_HFLIP : 0u;
        u16 vf  = (pt->flags & 0x20u) ? ATTR1_VFLIP : 0u;
        u32 idx = (*oam_idx)++;
        oam_mem[idx].attr0 = (u16)((oy & 0x00FF) | ATTR0_SQUARE | ATTR0_4BPP);
        oam_mem[idx].attr1 = (u16)((ox & 0x01FF) | ATTR1_SIZE_8 | hf | vf);
        oam_mem[idx].attr2 = (u16)((pt->tile & 0x03FFu) | ATTR2_PRIO(0) | ATTR2_PALBANK(pal));
    }
}

static void vram_zero16(void *dst, u32 bytes)
{
    volatile u16 *p = (volatile u16 *)dst;
    for (u32 i = 0; i < (bytes >> 1); i++) {
        p[i] = 0u;
    }
}

static void vram_copy16(void *dst, const void *src, u32 bytes)
{
    volatile u16 *d = (volatile u16 *)dst;
    const u16 *s = (const u16 *)src;
    for (u32 i = 0; i < (bytes >> 1); i++) {
        d[i] = s[i];
    }
}

static void build_affine_pendulum_bg2_zero_ram(void)
{
    u16 seen_key[256];
    u8  __attribute__((aligned(4))) tile8[64];
    u8  __attribute__((aligned(4))) map8[32u * 32u];
    memset(map8, 0, sizeof(map8));

    /* Clear tile 0 (transparent). */
    vram_zero16(&tile_mem[1][0], 64u);

    u8 next_idx = 1;
    for (u32 r = 0; r < 27u; r++) {
        for (u32 c = 0; c < 8u; c++) {
            u16 se = title_pendulum_map[r * 32u + c];
            u16 tid = se & 0x03FFu;
            if (tid == 0u) { continue; }
            u16 hf = (se >> 10) & 1u;
            u16 vf = (se >> 11) & 1u;
            u16 key = (u16)(tid | (hf << 10) | (vf << 11));
            u8 out_id = 0;
            for (u8 i = 1; i < next_idx; i++) {
                if (seen_key[i] == key) { out_id = i; break; }
            }
            if (out_id == 0 && next_idx < 255u) {
                out_id = next_idx++;
                seen_key[out_id] = key;
                const u8 *src = &title_picture_tiles_4bpp[tid * 32u];
                for (u32 py = 0; py < 8u; py++) {
                    u32 sy = vf ? (7u - py) : py;
                    for (u32 px = 0; px < 8u; px++) {
                        u32 sx = hf ? (7u - px) : px;
                        u8 b = src[sy * 4u + (sx >> 1)];
                        tile8[py * 8u + px] = (sx & 1u) ? (b >> 4) : (b & 0x0Fu);
                    }
                }
                vram_copy16((u8 *)&tile_mem[1][0] + (u32)out_id * 64u, tile8, 64u);
            }
            map8[r * 32u + (12u + c)] = out_id;
        }
    }
    vram_copy16(se_mem[24], map8, sizeof(map8));
}

static void set_pendulum_affine(s16 angle_bam, s16 pivot_scr_x, s16 pivot_scr_y, s16 tex_px, s16 tex_py, s32 scale_q8)
{
    /* scale_q8 > 256 zooms out so the 216px chain+bob fits nicely inside 160px height. */
    s32 cs = (lu_cos((u16)angle_bam) * scale_q8) >> 12;
    s32 sn = (lu_sin((u16)angle_bam) * scale_q8) >> 12;
    REG_BG2PA = (s16)cs;
    REG_BG2PB = (s16)sn;
    REG_BG2PC = (s16)-sn;
    REG_BG2PD = (s16)cs;
    REG_BG2X  = (tex_px << 8) - (cs * pivot_scr_x + sn * pivot_scr_y);
    REG_BG2Y  = (tex_py << 8) - (-sn * pivot_scr_x + cs * pivot_scr_y);
}

static void update_title_anim(u16 tick, bool show_menu, bool has_save, u8 cursor)
{
    static const s16 g_goals[5] = { 103, 119, 134, 154, 169 };
    /* Measured directly from snes_intro_f180..f1560.png (Chrono Trigger USA .sfc):
     *   - f180: pendulum starts HUGE on the left, swinging rightward while zooming out
     *   - f540: pendulum settles vertical on the FAR RIGHT (~223/256 -> ~208/240 GBA)
     *   - f780: C emblem arrives in an arc on the left
     *   - f1080: HRONO slides out from behind C
     *   - f1200..f1560: TRIGGER appears below, pendulum stays vertical on the far right */
    const s16 pend_left_x = 32;
    const s16 pend_right_x = 208;
    const s16 emblem_rest_x = 48;
    const s16 emblem_rest_y = 38;
    const s16 x_shift = -12;
    const s16 rest_y = 72;
    const s16 word_rest_x = -2;
    const s16 word_rest_y = -2;

    /* Phase 1 (0..64): zoom out + travel left -> far right while swinging. */
    s16 piv_x = pend_right_x;
    s32 scale_q8 = 395;
    s32 amp = 0;
    if (tick < 64u) {
        piv_x = (s16)(pend_left_x + ((pend_right_x - pend_left_x) * (s32)tick) / 64);
        scale_q8 = 192 + ((395 - 192) * (s32)tick) / 64;
        amp = (s32)(3200 - (tick * 2400) / 64);
    } else if (tick < 200u) {
        amp = (s32)(800 - ((tick - 64u) * 800) / 136u);
    }
    s16 angle = (s16)((lu_cos((u16)(tick * 480u)) * amp) >> 12);
    set_pendulum_affine(angle, piv_x, 0, 124, 0, scale_q8);

    /* Word TRIGGER appears after CHRONO forms (matches snes_intro_f1200.png). */
    bool show_word = (tick >= 120u);
    if (!show_word) {
        REG_DISPCNT &= (u16)~DCNT_BG0;
    } else {
        REG_DISPCNT |= DCNT_BG0;
        u16 wt = (u16)(tick - 120u);
        s16 word_scroll_x = word_rest_x;
        if (wt < 24u) {
            s32 rem = 24 - (s32)wt;
            word_scroll_x = (s16)(word_rest_x - (rem * rem) / 18);
        }
        gba_video_set_scroll(0, word_scroll_x, word_rest_y);
    }

    u32 oam_idx = 0;
    if (tick >= 64u) {
        u16 et = (u16)(tick - 64u);
        /* Match SNES SceneTitleWheelIn: circular arc settles BEFORE HRONO slides out. */
        s16 ex = emblem_rest_x, ey = emblem_rest_y;
        if (et < 32u) {
            u16 arc_bam = (u16)((32u - et) * 380u);
            s32 off_x = (lu_sin(arc_bam) * 56) >> 12;
            s32 off_y = ((4096 - lu_cos(arc_bam)) * 32) >> 12;
            ex = (s16)(emblem_rest_x + off_x);
            ey = (s16)(emblem_rest_y - off_y);
        }
        /* Match SNES SceneTitleColoursTwo: brief yellow/white flash when TITLE_LINE lands. */
        if (et >= 24u && et < 40u) {
            u16 boost = (u16)(40u - et);
            for (u32 c = 1u; c < TITLE_LOGO_PAL_COUNT && c < 128u; c++) {
                u16 base = title_logo_pal_bgr15[c];
                u16 r = (u16)((base & 31u) + boost);
                u16 g = (u16)(((base >> 5) & 31u) + boost);
                u16 b = (u16)((base >> 10) & 31u);
                if (r > 31u) { r = 31u; }
                if (g > 31u) { g = 31u; }
                pal_obj_mem[c] = (u16)(r | (g << 5) | (b << 10));
            }
        } else if (et == 40u) {
            dma3_cpy(&pal_obj_mem[0], title_logo_pal_bgr15, TITLE_LOGO_PAL_COUNT * sizeof(u16));
        }

        draw_title_parts(&oam_idx, title_emblem_parts, TITLE_EMBLEM_COUNT, ex, ey);
        if (et >= 24u) {
            draw_title_parts(&oam_idx, title_line_parts, TITLE_LINE_COUNT,
                             (s16)(emblem_rest_x + 2), (s16)(emblem_rest_y + 42));
        }

        /* HRONO slides out from behind the settled C emblem. */
        if (tick >= 96u) {
            u16 ht = (u16)(tick - 96u);
            for (u32 g = 0; g < TITLE_GROUP_COUNT; g++) {
                s32 start_x = 90;
                s32 gx = start_x + (((s32)ht * (s32)gba_title_group_speeds[g]) >> 3);
                if (gx > g_goals[g]) { gx = g_goals[g]; }
                draw_title_parts(&oam_idx,
                                 &title_group_parts[title_group_starts[g]],
                                 title_group_counts[g],
                                 (s16)(gx + x_shift), rest_y);
            }
        }
    }
    for (u32 i = oam_idx; i < 128u; i++) {
        oam_mem[i].attr0 = ATTR0_HIDE;
    }

    if (show_menu) {
        gba_ui_title_menu(has_save, cursor);
    } else {
        gba_ui_clear();
    }
}

bool gba_run_title_screen(void)
{
    extern bool gba_save_exists(void);
    extern void gba_run_title_demo(void);
restart_title:
    hide_all_oam();
    REG_DISPCNT = DCNT_MODE1 | DCNT_BG0 | DCNT_BG1 | DCNT_BG2 | DCNT_OBJ | DCNT_OBJ_1D;
    REG_BG0CNT  = BG_CBB(0) | BG_SBB(28) | BG_4BPP | BG_REG_32x32 | BG_PRIO(1);
    REG_BG2CNT  = BG_CBB(1) | BG_SBB(24) | BG_AFF_32x32 | BG_PRIO(2);
    gba_ui_init();
    REG_BG1CNT  = BG_CBB(2) | BG_SBB(22) | BG_4BPP | BG_REG_32x32 | BG_PRIO(0);
    gba_video_set_scroll(1, 0, 0);
    REG_BG1HOFS = 0;
    REG_BG1VOFS = 0;
    REG_BG2CNT  = BG_CBB(1) | BG_SBB(24) | BG_AFF_32x32 | BG_PRIO(2);

    dma3_cpy(&tile_mem[0][0], title_picture_tiles_4bpp, TITLE_TILES_BYTES);
    dma3_fill(se_mem[28], 0u, 32u * 32u * sizeof(u16));
    dma3_cpy(&se_mem[28][9u * 32u], title_word_map, TITLE_WORD_CELLS * sizeof(u16));
    build_affine_pendulum_bg2_zero_ram();

    dma3_cpy(&tile_mem[4][0], title_logo_tiles_4bpp, TITLE_LOGO_TILES_BYTES);
    dma3_cpy(&pal_obj_mem[0], title_logo_pal_bgr15, TITLE_LOGO_PAL_COUNT * sizeof(u16));
    for (u16 i = 0; i < TITLE_PAL_COUNT && i < 240u; i++) {
        gba_video_set_bg_palette(i, title_palette_bgr15[i]);
    }
    gba_video_set_bg_palette(0, RGB15(0, 0, 0));
    REG_BLDCNT = BLD_BLACK | BLD_ALL;
    gba_video_set_brightness(0);
    gba_music_play(TITLE_MUSIC_ID);

    u16 tick = 0;
    u16 idle_ticks = 0;
    bool show_menu = false;
    bool has_save = gba_save_exists();
    u8 cursor = 0;
    for (;;) {
        VBlankIntrWait();
        u16 hit = (u16)(gba_input_poll(), gba_input_pressed());
        if (hit != 0u) {
            idle_ticks = 0u;
        } else if (++idle_ticks >= 720u) {
            /* Launch attract-mode showcase after ~12s idle, then restart title. */
            gba_ui_clear();
            hide_all_oam();
            gba_run_title_demo();
            goto restart_title;
        }
        if (tick >= 148u || (hit & (KEY_UP | KEY_DOWN | KEY_B))) {
            show_menu = true;
        }
        if (show_menu && has_save && (hit & (KEY_UP | KEY_DOWN))) {
            cursor ^= 1u;
        }
        if (hit & (KEY_A | KEY_START)) {
            if (!show_menu && tick < 148u) {
                tick = 148u;
                show_menu = true;
            } else {
                break;
            }
        }
        if (tick < 16u) {
            gba_video_set_brightness((s16)tick);
        } else if (tick == 16u) {
            gba_video_set_brightness(15);
        }
        update_title_anim(tick++, show_menu, has_save, cursor);
        gba_music_mix_frame();
        gba_video_vblank_flush();
    }
    /* Match SNES SceneTitleLeaveByButton: smooth fade out before entering game. */
    for (s16 f = 15; f >= 0; f--) {
        VBlankIntrWait();
        gba_video_set_brightness(f);
        gba_music_mix_frame();
        gba_video_vblank_flush();
    }
    gba_ui_clear();
    hide_all_oam();
    return has_save && cursor == 1u;
}
