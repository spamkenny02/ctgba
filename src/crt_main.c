/*
 * crt_main.c: Bare-metal GBA Chrono Trigger Ultimate Slice (native/gba).
 *
 * Features:
 *   - 3-hero party: Crono, Marle, and Lucca (real extracted 32x64 sprites + palettes!)
 *     walking in caterpillar formation on all 24 linked Chrono Trigger maps
 *   - 3-hero ATB Battle (MODE_BATTLE) with signature Techs:
 *       Crono: CYCLONE 2MP (AoE) | Marle: SOIN 2MP (heal) | Lucca: FLAMME 2MP (burn)
 *   - Dedicated integer SFX channel in IWRAM (cursor, confirm, hit, heal, magic, win)
 *   - All 8/8 complete 1536x1024 eras streamed at 60 FPS + time travel (L/R)
 *   - All 83 original Chrono Trigger songs (gba_music.c, DirectSound A/B 18,157 Hz)
 *   - Real GBA SRAM save/load (0x0E000000) + Title Screen NOUVELLE / CONTINUER
 */
#include "gba_platform.h"
#include "gba_save.h"
#include "gba_ui.h"
#include "title_assets.h"
#include "title_logo.h"
#include "world_places.h"
#include "eras_meta.h"
#include "sound_counts.h"
#include "data/data.h"
#include "data/battle_enemies_tables.h"
#include "data/field_places_tables.h"
#include "gba_field_rom.h"
#include "system/flow.h"
#include "system/game.h"
#include <stddef.h>
#include <string.h>
#include <tonc.h>

bool language_japanese = false;

extern void gba_music_init(void);
extern void gba_music_play(u8 song_id);
extern void gba_music_pause(bool pause);
extern void gba_music_mix_frame(void);
extern void gba_sfx_play(u8 sfx_id);

extern const u8  _bin_crono_tiles[];
extern const u16 _bin_crono_pal[];
extern const u8  _bin_marle_tiles[];
extern const u16 _bin_marle_pal[];
extern const u8  _bin_lucca_tiles[];
extern const u16 _bin_lucca_pal[];
extern const u8  _bin_enemy_a_tiles[];
extern const u16 _bin_enemy_a_pal[];
extern const u8  _bin_enemy_b_tiles[];
extern const u16 _bin_enemy_b_pal[];
extern const u8  _bin_enemy_c_tiles[];
extern const u16 _bin_enemy_c_pal[];
extern const u8  _bin_enemy_d_tiles[];
extern const u16 _bin_enemy_d_pal[];

#define HERO_TILES_BYTES    6144u   /* 6 poses x 32 tiles (32x64) */
#define HERO_FRAME_TILES    32u
#define HERO_SET_TILES      192u    /* tile offset between Crono / Marle / Lucca */
#define ENEMY_BASE_TILE     576u    /* 3 x 192 tiles (18,432 B) */
#define ENEMY_TILES_BYTES   2048u   /* 2 poses x 32 tiles (32x64) */
#define ENEMY_SET_TILES     64u
#define TRAIL_LEN           32u
#define OW_WORLD_W_PX       1536
#define OW_WORLD_H_PX       1024
#define OW_WORLD_TILES_W    192
#define OW_WORLD_TILES_H    128

typedef enum AppMode {
    MODE_TITLE  = 0,
    MODE_FIELD  = 1,
    MODE_WORLD  = 2,
    MODE_BATTLE = 3
} AppMode;

typedef struct TrailEntry { s16 x, y; u8 facing; } TrailEntry;

static GbaSaveData s_save;
static GbaLoadedPlace s_loaded_place;
static const GbaPlace *s_place;
static const GbaEra *s_era;
static s32 s_ow_last_tx;
static s32 s_ow_last_ty;
static TrailEntry s_trail[TRAIL_LEN];
static u8 s_trail_head;
static s16 s_npc_x = 180;
static s16 s_npc_y = 180;
static bool s_npc_active;

static void hide_all_sprites(void)
{
    for (u32 i = 0; i < 128u; i++) {
        oam_mem[i].attr0 = ATTR0_HIDE;
    }
}

static void load_party_sprites(void)
{
    /* OBJ VRAM: 3 heroes (18,432 B) + 4 real enemies (8,192 B) = 26,624 B / 32 KB! */
    dma3_cpy(&tile_mem[4][0 * HERO_SET_TILES], _bin_crono_tiles, HERO_TILES_BYTES);
    dma3_cpy(&tile_mem[4][1 * HERO_SET_TILES], _bin_marle_tiles, HERO_TILES_BYTES);
    dma3_cpy(&tile_mem[4][2 * HERO_SET_TILES], _bin_lucca_tiles, HERO_TILES_BYTES);

    dma3_cpy(&tile_mem[4][ENEMY_BASE_TILE + 0 * ENEMY_SET_TILES], _bin_enemy_a_tiles, ENEMY_TILES_BYTES);
    dma3_cpy(&tile_mem[4][ENEMY_BASE_TILE + 1 * ENEMY_SET_TILES], _bin_enemy_b_tiles, ENEMY_TILES_BYTES);
    dma3_cpy(&tile_mem[4][ENEMY_BASE_TILE + 2 * ENEMY_SET_TILES], _bin_enemy_c_tiles, ENEMY_TILES_BYTES);
    dma3_cpy(&tile_mem[4][ENEMY_BASE_TILE + 3 * ENEMY_SET_TILES], _bin_enemy_d_tiles, ENEMY_TILES_BYTES);

    dma3_cpy(&pal_obj_mem[0],   _bin_crono_pal,   16u * sizeof(u16));
    dma3_cpy(&pal_obj_mem[16],  _bin_marle_pal,   16u * sizeof(u16));
    dma3_cpy(&pal_obj_mem[32],  _bin_lucca_pal,   16u * sizeof(u16));
    dma3_cpy(&pal_obj_mem[48],  _bin_enemy_a_pal, 16u * sizeof(u16));
    dma3_cpy(&pal_obj_mem[64],  _bin_enemy_b_pal, 16u * sizeof(u16));
    dma3_cpy(&pal_obj_mem[80],  _bin_enemy_c_pal, 16u * sizeof(u16));
    dma3_cpy(&pal_obj_mem[96],  _bin_enemy_d_pal, 16u * sizeof(u16));
}

static void update_enemy_oam(u32 slot, u8 enemy_kind, s16 sx, s16 sy, u8 anim_frame)
{
    u16 tile_id = (u16)(ENEMY_BASE_TILE + (enemy_kind & 3u) * ENEMY_SET_TILES + (anim_frame & 1u) * HERO_FRAME_TILES);
    u8 palbank = (u8)(3u + (enemy_kind & 3u));
    s16 ox = (s16)(sx - 16);
    s16 oy = (s16)(sy - 52);
    oam_mem[slot].attr0 = (u16)((oy & 0x00FF) | ATTR0_TALL | ATTR0_4BPP);
    oam_mem[slot].attr1 = (u16)((ox & 0x01FF) | ATTR1_SIZE_64);
    oam_mem[slot].attr2 = (u16)(tile_id | ATTR2_PRIO(1) | ATTR2_PALBANK(palbank));
}

static void reset_trail(s16 x, s16 y, u8 facing)
{
    for (u32 i = 0; i < TRAIL_LEN; i++) {
        s_trail[i] = (TrailEntry){ x, y, facing };
    }
    s_trail_head = 0;
}

static void find_walkable_near(int cx, int cy, s16 *out_x, s16 *out_y)
{
    for (int r = 0; r < 16; r++) {
        for (int dy = -r; dy <= r; dy++) {
            for (int dx = -r; dx <= r; dx++) {
                int mx = cx + dx, my = cy + dy;
                if (mx >= 1 && mx < 31 && my >= 1 && my < 31) {
                    if (s_place->collision[my * 32 + mx] == 0u) {
                        *out_x = (s16)(mx * 16 + 8);
                        *out_y = (s16)(my * 16 + 8);
                        return;
                    }
                }
            }
        }
    }
    *out_x = (s16)(s_place->width_px / 2);
    *out_y = (s16)(s_place->height_px / 2);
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

static void set_pendulum_affine(s16 angle_bam, s16 pivot_scr_x, s16 pivot_scr_y, s16 tex_px, s16 tex_py)
{
    /* GBA affine matrix maps screen (x,y) -> texture (tx,ty).
     * 8.8 fixed point, scale = 1.0 (cos/sin from libtonc are .12). */
    s32 cs = lu_cos((u16)angle_bam) >> 4;
    s32 sn = lu_sin((u16)angle_bam) >> 4;
    REG_BG2PA = (s16)cs;
    REG_BG2PB = (s16)sn;
    REG_BG2PC = (s16)-sn;
    REG_BG2PD = (s16)cs;
    REG_BG2X  = (tex_px << 8) - (cs * pivot_scr_x + sn * pivot_scr_y);
    REG_BG2Y  = (tex_py << 8) - (-sn * pivot_scr_x + cs * pivot_scr_y);
}

static void update_title_anim(u16 tick, bool show_menu, bool has_save, u8 cursor)
{
    /* Exact SNES goals {0x0670, 0x0770, 0x0860, 0x09A0, 0x0A90} shifted to fit 240x160 GBA cleanly! */
    static const s16 g_goals[5] = { 103, 119, 134, 154, 169 };
    const s16 x_shift = -8;
    const s16 rest_y = 66;
    const s16 emblem_rest_x = 48;
    const s16 emblem_rest_y = 32;

    /* REAL hardware-rotated Mode 1 pendulum on BG2 (pivots from hook above screen, decays to rest)!
     * Scale/angle decays smoothly from ~28 deg swing down to subtle ~2 deg rest. */
    s32 amp = (tick < 220u) ? (s32)(4800 - (tick * 4400) / 220) : 320;
    s16 angle = (s16)((lu_cos((u16)(tick * 520u)) * amp) >> 12);
    /* Shift pivot gently from center-left (96) to resting left (40) during intro */
    s16 piv_x = (tick < 72u) ? (s16)(96 - ((tick * 56) / 72)) : 40;
    set_pendulum_affine(angle, piv_x, -28, 128, -28);

    /* 'TRIGGER' word enters cleanly after emblem lands (no 256px tilemap wrap!) */
    if (tick < 48u) {
        REG_DISPCNT &= (u16)~DCNT_BG0;
    } else {
        REG_DISPCNT |= DCNT_BG0;
        s16 word_scroll_x = 0;
        if (tick < 88u) {
            s32 rem = 88 - (s32)tick;
            word_scroll_x = (s16)(-(rem * rem) / 40);
        }
        gba_video_set_scroll(0, word_scroll_x, 0);
    }

    /* 'C' clock emblem sweeps in over first 48 frames along an arc */
    s16 ex = emblem_rest_x, ey = emblem_rest_y;
    if (tick < 48u) {
        s32 rem = 48 - (s32)tick;
        ex = (s16)(emblem_rest_x + (rem * 3) / 2);
        ey = (s16)(emblem_rest_y - (rem * rem) / 96);
    }

    u32 oam_idx = 0;
    draw_title_parts(&oam_idx, title_emblem_parts, TITLE_EMBLEM_COUNT, ex, ey);
    if (tick >= 48u) {
        draw_title_parts(&oam_idx, title_line_parts, TITLE_LINE_COUNT,
                         (s16)(emblem_rest_x + 2), (s16)(emblem_rest_y + 42));
    }

    /* 5 letter groups ('H', 'R', 'O', 'N', 'O') slide out from behind the 'C' at exact SNES speeds! */
    for (u32 g = 0; g < TITLE_GROUP_COUNT; g++) {
        s32 start_x = 90;
        s32 gx = start_x + (((s32)tick * (s32)gba_title_group_speeds[g]) >> 4);
        if (gx > g_goals[g]) { gx = g_goals[g]; }
        draw_title_parts(&oam_idx,
                         &title_group_parts[title_group_starts[g]],
                         title_group_counts[g],
                         (s16)(gx + x_shift), rest_y);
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

static void build_affine_pendulum_bg2(void)
{
    /* Convert the 70 unique (tile, hflip, vflip) pendulum tiles (all palette 0!) into
     * 8bpp affine tiles in CharBlock 1, and place them centered at col 12..19 on SBB 24.
     * IMPORTANT: GBA VRAM is 16-bit bus only — build in RAM and DMA16/32 copy! */
    static EWRAM_BSS u8 s_chr8[256u * 64u] __attribute__((aligned(4)));
    static EWRAM_BSS u8 s_map8[32u * 32u]  __attribute__((aligned(4)));
    memset(s_chr8, 0, sizeof(s_chr8));
    memset(s_map8, 0, sizeof(s_map8));

    u16 seen_key[256];
    u8  next_idx = 1; /* 0 = transparent empty tile */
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
                u8 *dst = &s_chr8[(u32)out_id * 64u];
                for (u32 py = 0; py < 8u; py++) {
                    u32 sy = vf ? (7u - py) : py;
                    for (u32 px = 0; px < 8u; px++) {
                        u32 sx = hf ? (7u - px) : px;
                        u8 b = src[sy * 4u + (sx >> 1)];
                        dst[py * 8u + px] = (sx & 1u) ? (b >> 4) : (b & 0x0Fu);
                    }
                }
            }
            /* Center horizontally (col 12..19 -> center tex_x = 128). */
            s_map8[r * 32u + (12u + c)] = out_id;
        }
    }
    dma3_cpy(&tile_mem[1][0], s_chr8, (u32)next_idx * 64u);
    dma3_cpy(se_mem[24], s_map8, sizeof(s_map8));
}

static void load_title_screen(bool has_save, u8 cursor)
{
    hide_all_sprites();
    /* MODE 1: BG0='TRIGGER' (reg), BG1=UI menu (reg, prio 0), BG2=rotating pendulum (affine, prio 2)! */
    REG_DISPCNT = DCNT_MODE1 | DCNT_BG0 | DCNT_BG1 | DCNT_BG2 | DCNT_OBJ | DCNT_OBJ_1D;
    REG_BG0CNT  = BG_CBB(0) | BG_SBB(28) | BG_4BPP | BG_REG_32x32 | BG_PRIO(1);
    REG_BG2CNT  = BG_CBB(1) | BG_SBB(24) | BG_AFF_32x32 | BG_PRIO(2); /* BG_WRAP OFF! */
    gba_ui_init();
    /* Route UI overlay to BG1 (regular) while BG2 is affine pendulum in Mode 1. */
    REG_BG1CNT  = BG_CBB(2) | BG_SBB(22) | BG_4BPP | BG_REG_32x32 | BG_PRIO(0);
    gba_video_set_scroll(1, 0, 0);
    REG_BG1HOFS = 0;
    REG_BG1VOFS = 0;
    REG_BG2CNT  = BG_CBB(1) | BG_SBB(24) | BG_AFF_32x32 | BG_PRIO(2);

    dma3_cpy(&tile_mem[0][0], title_picture_tiles_4bpp, TITLE_TILES_BYTES);
    memset(se_mem[28], 0, 32u * 32u * sizeof(u16));
    dma3_cpy(&se_mem[28][9u * 32u], title_word_map, TITLE_WORD_CELLS * sizeof(u16));
    build_affine_pendulum_bg2();

    /* Load real original Chrono Trigger title sprites ('C' clock + 'H R O N O') into OBJ VRAM! */
    dma3_cpy(&tile_mem[4][0], title_logo_tiles_4bpp, TITLE_LOGO_TILES_BYTES);
    dma3_cpy(&pal_obj_mem[0], title_logo_pal_bgr15, TITLE_LOGO_PAL_COUNT * sizeof(u16));

    for (u16 i = 0; i < TITLE_PAL_COUNT && i < 240u; i++) {
        screen_colours[i] = title_palette_bgr15[i];
        shown_colours[i] = title_palette_bgr15[i];
        gba_video_set_bg_palette(i, title_palette_bgr15[i]);
    }
    gba_video_set_bg_palette(0, RGB15(0, 0, 0));
    update_title_anim(0, false, has_save, cursor);
}

static void load_place(u8 slot, u8 *song_id)
{
    if (slot >= GBA_WORLD_PLACE_COUNT) { slot = 0; }
    s_place = &gba_world_places[slot];

    hide_all_sprites();
    REG_DISPCNT = DCNT_MODE0 | DCNT_BG0 | DCNT_BG1 | DCNT_BG2 | DCNT_OBJ | DCNT_OBJ_1D;
    REG_BG0CNT  = BG_CBB(0) | BG_SBB(24) | BG_4BPP | BG_REG_64x64 | BG_PRIO(1);
    REG_BG1CNT  = BG_CBB(0) | BG_SBB(28) | BG_4BPP | BG_REG_64x64 | BG_PRIO(2);
    gba_ui_init();

    /* Load live from the full 512-map zero-copy ct_gamedata.bin ROM pack! */
    if (gba_field_load_place(s_place->place_id, &s_loaded_place)) {
        for (u16 i = 0; i < 240u; i++) {
            screen_colours[i] = s_loaded_place.palette[i];
            shown_colours[i] = s_loaded_place.palette[i];
            gba_video_set_bg_palette(i, s_loaded_place.palette[i]);
        }
    } else {
        dma3_cpy(&tile_mem[0][0], s_place->tiles_4bpp, 32768u);
        dma3_cpy(se_mem[24], s_place->bg2_map, 4u * 32u * 32u * sizeof(u16));
        dma3_cpy(se_mem[28], s_place->bg1_map, 4u * 32u * 32u * sizeof(u16));
        for (u16 i = 0; i < 240u; i++) {
            screen_colours[i] = s_place->palette[i];
            shown_colours[i] = s_place->palette[i];
            gba_video_set_bg_palette(i, s_place->palette[i]);
        }
    }
    gba_video_set_bg_palette(0, RGB15(0, 0, 0));
    load_party_sprites();

    s_npc_active = (s_place->place_id == 1 || s_place->place_id == 2 ||
                    s_place->place_id == 3 || s_place->place_id == 4 ||
                    s_place->place_id == 5 || s_place->place_id == 7);
    if (s_npc_active) {
        find_walkable_near((int)(s_place->width_px / 32) + 2, (int)(s_place->height_px / 32),
                           &s_npc_x, &s_npc_y);
        if (s_place->place_id == 1) {
            /* Mom waits right beside Crono in 1F! */
            find_walkable_near(12, 10, &s_npc_x, &s_npc_y);
        } else if (s_place->place_id == 5) {
            /* Marle stands clearly in the middle of Leene Square! */
            find_walkable_near(18, 26, &s_npc_x, &s_npc_y);
        }
    }

    if (s_place->music_id != 0xFFu && s_place->music_id != *song_id) {
        *song_id = s_place->music_id;
        gba_music_play(*song_id);
    }
}

static inline void ow_put_tile(u32 sbb_base, s32 tx, s32 ty, u16 val)
{
    u32 mx = (u32)tx & 63u, my = (u32)ty & 63u;
    u32 sb = sbb_base + ((my >> 5) * 2u) + (mx >> 5);
    se_mem[sb][(my & 31u) * 32u + (mx & 31u)] = val;
}

static void ow_stream_region(s32 tx0, s32 ty0, s32 tw, s32 th)
{
    if (s_era == NULL) { return; }
    for (s32 dy = 0; dy < th; dy++) {
        s32 ty = ty0 + dy;
        if (ty < 0 || ty >= OW_WORLD_TILES_H) { continue; }
        u32 row = (u32)ty * OW_WORLD_TILES_W;
        for (s32 dx = 0; dx < tw; dx++) {
            s32 tx = tx0 + dx;
            if (tx < 0 || tx >= OW_WORLD_TILES_W) { continue; }
            ow_put_tile(24u, tx, ty, s_era->bg0[row + (u32)tx]);
            ow_put_tile(28u, tx, ty, s_era->bg1[row + (u32)tx]);
        }
    }
}

static void show_era_banner(const char *label, const char *hint)
{
    gba_ui_clear();
    gba_ui_box(1, 0, 28, 3);
    gba_ui_put_str(2, 1, label);
    gba_ui_put_str(24, 1, hint);
}

static void load_overworld_era(u8 era_slot, s16 cam_x, s16 cam_y, u8 *song_id)
{
    if (era_slot >= GBA_ERA_COUNT) { era_slot = 0; }
    s_era = &gba_eras[era_slot];
    hide_all_sprites();
    REG_DISPCNT = DCNT_MODE0 | DCNT_BG0 | DCNT_BG1 | DCNT_BG2 | DCNT_OBJ | DCNT_OBJ_1D;
    REG_BG0CNT  = BG_CBB(0) | BG_SBB(24) | BG_4BPP | BG_REG_64x64 | BG_PRIO(1);
    REG_BG1CNT  = BG_CBB(0) | BG_SBB(28) | BG_4BPP | BG_REG_64x64 | BG_PRIO(2);
    gba_ui_init();
    show_era_banner(s_era->label, "L/R");

    dma3_cpy(&tile_mem[0][0], s_era->tiles, 32768u);
    for (u16 i = 0; i < 240u; i++) {
        screen_colours[i] = s_era->pal[i];
        shown_colours[i] = s_era->pal[i];
        gba_video_set_bg_palette(i, s_era->pal[i]);
    }
    gba_video_set_bg_palette(0, s_era->pal[0]);
    load_party_sprites();

    s_ow_last_tx = cam_x >> 3;
    s_ow_last_ty = cam_y >> 3;
    ow_stream_region(s_ow_last_tx - 1, s_ow_last_ty - 1, 34, 24);
    gba_video_set_scroll(0, (s16)(cam_x & 511), (s16)(cam_y & 511));
    gba_video_set_scroll(1, (s16)(cam_x & 511), (s16)(cam_y & 511));

    if (s_era->song_id != *song_id) {
        *song_id = s_era->song_id;
        gba_music_play(*song_id);
    }
}

static bool is_walkable(s16 px, s16 py)
{
    if (s_place == NULL) { return false; }
    if (px < 16 || py < 16 || px > (s16)s_place->width_px - 16 || py > (s16)s_place->height_px - 16) {
        return false;
    }
    u32 mx = (u32)px >> 4, my = (u32)py >> 4;
    if (mx >= 32u || my >= 32u) { return false; }
    return s_place->collision[my * 32u + mx] == 0u;
}

static const GbaExit *check_exit(s16 px, s16 py)
{
    if (s_place == NULL) { return NULL; }
    int mx = px >> 4, my = py >> 4;
    for (u8 i = 0; i < s_place->exit_count; i++) {
        const GbaExit *ex = &s_place->exits[i];
        int x0 = ex->col, y0 = ex->row;
        int x1 = ex->vert ? x0 : (x0 + ex->size - 1);
        int y1 = ex->vert ? (y0 + ex->size - 1) : y0;
        if (mx >= x0 && mx <= x1 && my >= y0 && my <= y1) {
            return ex;
        }
    }
    return NULL;
}

static void update_hero_oam(u32 slot, u8 hero_id, s16 sx, s16 sy, u8 facing, u8 anim_frame, u8 palbank)
{
    u16 tile_id = (u16)(hero_id * HERO_SET_TILES);
    u16 hflip = 0;
    switch (facing) {
    case 0: tile_id = (u16)(tile_id + (0u + anim_frame) * HERO_FRAME_TILES); break;
    case 1: tile_id = (u16)(tile_id + (2u + anim_frame) * HERO_FRAME_TILES); break;
    case 2: tile_id = (u16)(tile_id + (4u + anim_frame) * HERO_FRAME_TILES); hflip = ATTR1_HFLIP; break;
    default: tile_id = (u16)(tile_id + (4u + anim_frame) * HERO_FRAME_TILES); break;
    }
    s16 ox = (s16)(sx - 16);
    s16 oy = (s16)(sy - 52);
    oam_mem[slot].attr0 = (u16)((oy & 0x00FF) | ATTR0_TALL | ATTR0_4BPP);
    oam_mem[slot].attr1 = (u16)((ox & 0x01FF) | ATTR1_SIZE_64 | hflip);
    oam_mem[slot].attr2 = (u16)(tile_id | ATTR2_PRIO(1) | ATTR2_PALBANK(palbank));
}

static void clamp_camera(s16 px, s16 py, s16 *cx, s16 *cy)
{
    s16 max_x = (s16)s_place->width_px - GBA_SCREEN_WIDTH;
    s16 max_y = (s16)s_place->height_px - GBA_SCREEN_HEIGHT;
    if (max_x < 0) { max_x = 0; }
    if (max_y < 0) { max_y = 0; }
    *cx = (s16)(px - GBA_SCREEN_WIDTH / 2);
    *cy = (s16)(py - GBA_SCREEN_HEIGHT / 2);
    if (*cx < 0)     { *cx = 0; }
    if (*cx > max_x) { *cx = max_x; }
    if (*cy < 0)     { *cy = 0; }
    if (*cy > max_y) { *cy = max_y; }
}

static void show_npc_dialog(u16 place_id, GbaSaveData *save, bool *trigger_portal)
{
    *trigger_portal = false;
    switch (place_id) {
    case 1:
        if (!(save->story_flags & STORY_WOKE_BY_MOM)) {
            save->story_flags |= STORY_WOKE_BY_MOM;
            save->gold += 200u;
            gba_sfx_play(4);
            gba_ui_dialog("MAMAN: DEBOUT CRONO!", "VOILA 200G POUR LA FOIRE.", "VA A LEENE SQUARE (P:5)!");
        } else {
            gba_ui_dialog("MAMAN:", "VA VOIR MARLE ET LUCCA!", "R: MENU / OBJECTIF");
        }
        break;
    case 2:
        if (!(save->story_flags & STORY_CHEST_HOUSE)) {
            save->story_flags |= STORY_CHEST_HOUSE;
            save->gold += 100u;
            save->tonics++;
            gba_sfx_play(4);
            gba_ui_dialog("COFFRE OUVERT!", "+100G ET +1 TONIQUE!", "PARFAIT POUR L'AVENTURE!");
        } else {
            gba_ui_dialog("CHAMBRE DE CRONO:", "LE COFFRE EST DEJA VIDE.", "DESCENDS PAR L'ESCALIER.");
        }
        break;
    case 3:
        gba_ui_dialog("MARCHAND:", "BIENVENUE A TRUCE!", "FOIRE: P:5 | LUCCA: P:7");
        break;
    case 4:
        gba_ui_dialog("HABITANT:", "SELECT: CARTE DU MONDE!", "8 EPOQUES DISPONIBLES!");
        break;
    case 5:
        if (!(save->story_flags & STORY_MET_MARLE)) {
            save->story_flags |= STORY_MET_MARLE;
            gba_sfx_play(6);
            gba_ui_dialog("MARLE: SALUT CRONO!", "MARLE REJOINT L'EQUIPE!", "ALLONS AU TELEPOD (P:7)!");
        } else {
            gba_ui_dialog("MARLE:", "J'AI HATE DE VOIR", "L'INVENTION DE LUCCA!");
        }
        break;
    case 7:
        if (!(save->story_flags & STORY_MET_LUCCA)) {
            save->story_flags |= STORY_MET_LUCCA;
            gba_sfx_play(6);
            gba_ui_dialog("LUCCA: VOICI LE TELEPOD!", "LUCCA REJOINT L'EQUIPE!", "REPARLE-MOI POUR 600 AD!");
        } else {
            save->story_flags |= STORY_PORTAL_600;
            *trigger_portal = true;
            gba_sfx_play(5);
            gba_ui_dialog("PORTAIL TEMPOREL!", "DESTINATION: 600 AD", "CANYON DE TRUCE!");
        }
        break;
    default:
        gba_ui_dialog("GARDE:", "VIVE LE ROYAUME!", "L/R: VOYAGE TEMPOREL!");
        break;
    }
}

static u32 s_rng = 0x12345678u;
static u32 rng_next(void) { s_rng = s_rng * 1664525u + 1013904223u; return s_rng >> 16; }

static Flow GameMain_GBA(void)
{
    enum { START, FADE_IN, FADE_OUT, RUN };
    struct {
        u16 frame, walk_tick, exit_cooldown;
        s16 cam_x, cam_y, px, py, pending_px, pending_py;
        u8  facing, mode, place_slot, era_slot, pending_slot, pending_spawn;
        u8  song_id, ui_state, menu_cursor, title_cursor, has_save, music_paused;
        u8  btl_hero, btl_atb, btl_cursor, btl_enemy_tmr, btl_msg_tmr, btl_over;
        u8  btl_e0_kind, btl_e1_kind, btl_shake, pending_portal, title_menu_on;
        u16 title_tick;
        s16 btl_e0_hp, btl_e1_hp;
        char btl_msg[28], menu_msg[24];
    } *k;
    FlowStep *step = FLOW_ENTER(k);

    for (;;) {
        switch (step->at) {
        case START:
            memset(&game, 0, offsetof(Game, story));
            last_saved_place = 0;
            play_time_stopped = false;
            gba_save_init_new(&s_save);
            k->has_save = gba_save_exists() ? 1u : 0u;
            k->title_cursor = 0; k->menu_cursor = 0;
            k->mode = MODE_TITLE; k->place_slot = 0; k->era_slot = 0;
            k->song_id = TITLE_MUSIC_ID; k->frame = 0; k->walk_tick = 0; k->exit_cooldown = 0;
            k->title_tick = 0; k->title_menu_on = 0;
            k->facing = 0; k->ui_state = 0; k->music_paused = 0;
            k->pending_portal = 0;
            k->cam_x = (256 - GBA_SCREEN_WIDTH) / 2;
            k->cam_y = (224 - GBA_SCREEN_HEIGHT) / 2;
            k->menu_msg[0] = '\0';
            load_title_screen(k->has_save != 0, k->title_cursor);
            gba_music_play(k->song_id);
            gba_video_set_brightness(0);
            step->at = FADE_IN;
            return flow_wait();

        case FADE_IN:
            if (k->frame < 24u) {
                gba_video_set_brightness((u8)((k->frame * 15u) / 24u));
                k->frame++;
                return flow_wait();
            }
            gba_video_set_brightness(15);
            step->at = RUN;
            return flow_wait();

        case FADE_OUT:
            if (k->frame < 12u) {
                gba_video_set_brightness((u8)(15u - (k->frame * 15u) / 12u));
                k->frame++;
                return flow_wait();
            }
            gba_video_set_brightness(0);
            k->ui_state = 0;
            k->mode = MODE_FIELD;
            k->place_slot = k->pending_slot;
            load_place(k->place_slot, &k->song_id);
            if (k->pending_spawn) {
                if (s_place->place_id == 5) {
                    /* Leene Square walkable fairground starts at y=19..31. */
                    find_walkable_near(16, 26, &k->px, &k->py);
                } else {
                    find_walkable_near((int)(s_place->width_px / 32), (int)(s_place->height_px / 32),
                                       &k->px, &k->py);
                }
            } else { k->px = k->pending_px; k->py = k->pending_py; }
            reset_trail(k->px, k->py, k->facing);
            k->exit_cooldown = 45;
            k->walk_tick = 0;
            clamp_camera(k->px, k->py, &k->cam_x, &k->cam_y);
            gba_video_set_scroll(0, k->cam_x, k->cam_y);
            gba_video_set_scroll(1, k->cam_x, k->cam_y);
            k->frame = 0;
            step->at = FADE_IN;
            return flow_wait();

        default: {
            u16 held = gba_input_held();
            u16 hit  = gba_input_pressed();

            if (k->mode == MODE_TITLE) {
                k->title_tick++;
                if (k->title_tick >= 96u || (hit & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_B))) {
                    k->title_menu_on = 1;
                }
                if (k->has_save && (hit & (KEY_UP | KEY_DOWN))) {
                    k->title_cursor ^= 1u;
                    gba_sfx_play(1);
                }
                update_title_anim(k->title_tick, k->title_menu_on != 0, k->has_save != 0, k->title_cursor);
                if (hit & KEY_R) { k->song_id = (u8)((k->song_id + 1u) % GBA_SOUND_SONG_COUNT); gba_music_play(k->song_id); }
                if (hit & KEY_L) { k->song_id = (u8)(k->song_id == 0 ? GBA_SOUND_SONG_COUNT - 1u : k->song_id - 1u); gba_music_play(k->song_id); }
                if (hit & (KEY_START | KEY_A)) {
                    gba_sfx_play(2);
                    if (k->has_save && k->title_cursor == 1) {
                        (void)gba_save_load(&s_save);
                        k->place_slot = s_save.place_slot;
                        k->era_slot = s_save.era_slot;
                        k->px = s_save.px; k->py = s_save.py;
                    } else {
                        gba_save_init_new(&s_save);
                        k->place_slot = 0; k->era_slot = 0;
                    }
                    k->mode = MODE_FIELD;
                    load_place(k->place_slot, &k->song_id);
                    if (!(k->has_save && k->title_cursor == 1)) {
                        if (s_place->place_id == 1) {
                            /* Spawn right in the middle of Crono's House 1F! */
                            find_walkable_near(10, 10, &k->px, &k->py);
                        } else {
                            find_walkable_near((int)(s_place->width_px / 32), (int)(s_place->height_px / 32),
                                               &k->px, &k->py);
                        }
                    }
                    reset_trail(k->px, k->py, k->facing);
                    clamp_camera(k->px, k->py, &k->cam_x, &k->cam_y);
                    k->exit_cooldown = 30;
                    k->frame = 0;
                    step->at = FADE_IN;
                }
                return flow_wait();
            }

            if (k->mode == MODE_WORLD) {
                s16 spd = (held & KEY_A) ? 4 : 2;
                s16 dx = 0, dy = 0;
                if (held & KEY_LEFT)  { dx = -spd; k->facing = 3; }
                if (held & KEY_RIGHT) { dx =  spd; k->facing = 2; }
                if (held & KEY_UP)    { dy = -spd; k->facing = 1; }
                if (held & KEY_DOWN)  { dy =  spd; k->facing = 0; }
                k->cam_x = (s16)(k->cam_x + dx);
                k->cam_y = (s16)(k->cam_y + dy);
                if (k->cam_x < 0) { k->cam_x = 0; }
                if (k->cam_x > OW_WORLD_W_PX - GBA_SCREEN_WIDTH)  { k->cam_x = OW_WORLD_W_PX - GBA_SCREEN_WIDTH; }
                if (k->cam_y < 0) { k->cam_y = 0; }
                if (k->cam_y > OW_WORLD_H_PX - GBA_SCREEN_HEIGHT) { k->cam_y = OW_WORLD_H_PX - GBA_SCREEN_HEIGHT; }
                k->walk_tick = (dx != 0 || dy != 0) ? (u16)(k->walk_tick + 1u) : 0u;

                s32 tx = k->cam_x >> 3, ty = k->cam_y >> 3;
                if (tx != s_ow_last_tx || ty != s_ow_last_ty) {
                    ow_stream_region(tx - 1, ty - 1, 34, 24);
                    s_ow_last_tx = tx; s_ow_last_ty = ty;
                }
                gba_video_set_scroll(0, (s16)(k->cam_x & 511), (s16)(k->cam_y & 511));
                gba_video_set_scroll(1, (s16)(k->cam_x & 511), (s16)(k->cam_y & 511));
                update_hero_oam(0, 0, 120, 96, k->facing, (u8)((k->walk_tick >> 3) & 1u), 0);

                bool near_truce = (k->era_slot == 0 && k->cam_x >= 180 && k->cam_x <= 340 &&
                                   k->cam_y >= 100 && k->cam_y <= 220);
                if (near_truce) {
                    /* Right side near balloons = Leene Square (P:5), left/center = Crono/Truce (P:1). */
                    bool at_fair = (k->cam_x >= 260);
                    show_era_banner(at_fair ? "FOIRE LEENE" : "TRUCE / CRONO", "A:GO");
                    if (hit & KEY_A) {
                        gba_sfx_play(2);
                        k->pending_slot = at_fair ? 4u : 0u; /* slot 4 = Place 5 (Leene Square) */
                        k->pending_spawn = 1;
                        k->frame = 0; step->at = FADE_OUT;
                        return flow_wait();
                    }
                }
                if (hit & KEY_R) {
                    gba_sfx_play(2);
                    k->era_slot = (u8)((k->era_slot + 1u) % GBA_ERA_COUNT);
                    load_overworld_era(k->era_slot, k->cam_x, k->cam_y, &k->song_id);
                    k->frame = 0; step->at = FADE_IN;
                }
                if (hit & KEY_L) {
                    gba_sfx_play(2);
                    k->era_slot = (u8)(k->era_slot == 0 ? GBA_ERA_COUNT - 1u : k->era_slot - 1u);
                    load_overworld_era(k->era_slot, k->cam_x, k->cam_y, &k->song_id);
                    k->frame = 0; step->at = FADE_IN;
                }
                if (hit & KEY_B) { k->music_paused ^= 1u; gba_music_pause(k->music_paused != 0); }
                if (hit & KEY_SELECT) {
                    k->mode = MODE_FIELD;
                    load_place(k->place_slot, &k->song_id);
                    clamp_camera(k->px, k->py, &k->cam_x, &k->cam_y);
                    k->frame = 0; step->at = FADE_IN;
                }
                if (hit & KEY_START) {
                    k->mode = MODE_TITLE; k->title_tick = 0; k->title_menu_on = 0;
                    k->song_id = TITLE_MUSIC_ID; gba_music_play(k->song_id);
                    k->has_save = gba_save_exists() ? 1u : 0u;
                    load_title_screen(k->has_save != 0, k->title_cursor);
                    k->frame = 0; step->at = FADE_IN;
                }
                return flow_wait();
            }

            if (k->mode == MODE_BATTLE) {
                if (k->btl_msg_tmr > 0u) {
                    k->btl_msg_tmr--;
                    if (k->btl_msg_tmr == 0u) {
                        k->btl_msg[0] = '\0';
                        if (k->btl_over != 0u) {
                            if (k->btl_over == 2u) { s_save.hp = s_save.hp_max; }
                            k->mode = MODE_FIELD;
                            load_place(k->place_slot, &k->song_id);
                            clamp_camera(k->px, k->py, &k->cam_x, &k->cam_y);
                            k->frame = 0; step->at = FADE_IN;
                            return flow_wait();
                        }
                    }
                }
                if (k->btl_over == 0u) {
                    if (k->btl_atb < 100u && (k->frame & 1u) == 0u) { k->btl_atb++; }
                    k->btl_enemy_tmr++;
                    if (k->btl_enemy_tmr >= 150u && k->btl_msg_tmr == 0u) {
                        k->btl_enemy_tmr = 0;
                        if (k->btl_e0_hp > 0 || k->btl_e1_hp > 0) {
                            s16 edmg = (s16)(6 + (rng_next() % 7u));
                            s_save.hp = (s16)(s_save.hp - edmg);
                            gba_sfx_play(3);
                            memcpy(k->btl_msg, "ENNEMI FRAPPE: -10HP!", 22);
                            k->btl_msg_tmr = 45;
                            if (s_save.hp <= 0) {
                                s_save.hp = 0; k->btl_over = 2;
                                memcpy(k->btl_msg, "DEFAITE... RETOUR!", 19);
                                k->btl_msg_tmr = 90;
                            }
                        }
                    }
                    if (hit & KEY_UP)   { k->btl_cursor = (u8)((k->btl_cursor + 4u) % 5u); gba_sfx_play(1); }
                    if (hit & KEY_DOWN) { k->btl_cursor = (u8)((k->btl_cursor + 1u) % 5u); gba_sfx_play(1); }

                    if ((hit & KEY_A) && k->btl_cursor == 4 && k->btl_msg_tmr == 0u) {
                        /* Escape immediately without waiting for ATB gauge! */
                        gba_sfx_play(2);
                        k->mode = MODE_FIELD;
                        load_place(k->place_slot, &k->song_id);
                        clamp_camera(k->px, k->py, &k->cam_x, &k->cam_y);
                        k->frame = 0; step->at = FADE_IN;
                        return flow_wait();
                    }

                    if ((hit & KEY_A) && k->btl_atb >= 100u && k->btl_msg_tmr == 0u) {
                        k->btl_atb = 0;
                        if (k->btl_cursor == 0) {
                            s16 dmg = (s16)(18 + s_save.level * 4 + (rng_next() % 8u));
                            if (k->btl_e0_hp > 0) { k->btl_e0_hp = (s16)(k->btl_e0_hp - dmg); }
                            else { k->btl_e1_hp = (s16)(k->btl_e1_hp - dmg); }
                            k->btl_shake = 8;
                            gba_sfx_play(3);
                            memcpy(k->btl_msg, "ATTAQUE! ENNEMI TOUCHE!", 24);
                            k->btl_msg_tmr = 38;
                        } else if (k->btl_cursor == 1) {
                            if (s_save.mp >= 2) {
                                s_save.mp = (s16)(s_save.mp - 2);
                                if (k->btl_hero == 0) {
                                    s16 dmg = (s16)(26 + s_save.level * 5);
                                    if (k->btl_e0_hp > 0) { k->btl_e0_hp = (s16)(k->btl_e0_hp - dmg); }
                                    if (k->btl_e1_hp > 0) { k->btl_e1_hp = (s16)(k->btl_e1_hp - dmg); }
                                    k->btl_shake = 12;
                                    gba_sfx_play(5);
                                    memcpy(k->btl_msg, "CYCLONE! TOUS TOUCHES!", 23);
                                } else if (k->btl_hero == 1) {
                                    s_save.hp = (s16)(s_save.hp + 60);
                                    if (s_save.hp > s_save.hp_max) { s_save.hp = s_save.hp_max; }
                                    gba_sfx_play(4);
                                    memcpy(k->btl_msg, "SOIN! +60 HP!", 14);
                                } else {
                                    s16 dmg = (s16)(40 + s_save.level * 6);
                                    if (k->btl_e0_hp > 0) { k->btl_e0_hp = (s16)(k->btl_e0_hp - dmg); }
                                    else { k->btl_e1_hp = (s16)(k->btl_e1_hp - dmg); }
                                    k->btl_shake = 12;
                                    gba_sfx_play(5);
                                    memcpy(k->btl_msg, "FLAMME! DEGATS MASSIFS!", 24);
                                }
                                k->btl_msg_tmr = 46;
                            } else {
                                gba_sfx_play(1);
                                memcpy(k->btl_msg, "PAS ASSEZ DE MP!", 17);
                                k->btl_msg_tmr = 35;
                                k->btl_atb = 100;
                            }
                        } else if (k->btl_cursor == 2) {
                            /* Double Techs (4 MP)! */
                            if (s_save.mp >= 4) {
                                s_save.mp = (s16)(s_save.mp - 4);
                                k->btl_shake = 20;
                                gba_sfx_play(5);
                                if (k->btl_hero == 0) {
                                    /* Aura Whirl: heal + AoE strike */
                                    s_save.hp = (s16)(s_save.hp + 80);
                                    if (s_save.hp > s_save.hp_max) { s_save.hp = s_save.hp_max; }
                                    if (k->btl_e0_hp > 0) { k->btl_e0_hp = (s16)(k->btl_e0_hp - 30); }
                                    if (k->btl_e1_hp > 0) { k->btl_e1_hp = (s16)(k->btl_e1_hp - 30); }
                                    memcpy(k->btl_msg, "AURA TORN.! SOIN+DMG!", 22);
                                } else if (k->btl_hero == 1) {
                                    /* Fire Sword: massive strike */
                                    if (k->btl_e0_hp > 0) { k->btl_e0_hp = (s16)(k->btl_e0_hp - 65); }
                                    else { k->btl_e1_hp = (s16)(k->btl_e1_hp - 65); }
                                    memcpy(k->btl_msg, "EPEE FEU! 65 DEGATS!", 21);
                                } else {
                                    /* Antipode: huge AoE ice/fire */
                                    if (k->btl_e0_hp > 0) { k->btl_e0_hp = (s16)(k->btl_e0_hp - 50); }
                                    if (k->btl_e1_hp > 0) { k->btl_e1_hp = (s16)(k->btl_e1_hp - 50); }
                                    memcpy(k->btl_msg, "GLACE FEU! AOE MASSIF!", 23);
                                }
                                k->btl_msg_tmr = 58;
                            } else {
                                gba_sfx_play(1);
                                memcpy(k->btl_msg, "4 MP REQUIS (DUO)!", 19);
                                k->btl_msg_tmr = 35;
                                k->btl_atb = 100;
                            }
                        } else if (k->btl_cursor == 3) {
                            if (s_save.tonics > 0u) {
                                s_save.tonics--;
                                s_save.hp = (s16)(s_save.hp + 50);
                                if (s_save.hp > s_save.hp_max) { s_save.hp = s_save.hp_max; }
                                gba_sfx_play(4);
                                memcpy(k->btl_msg, "TONIQUE! +50 HP!", 17);
                                k->btl_msg_tmr = 38;
                            } else {
                                gba_sfx_play(1);
                                memcpy(k->btl_msg, "PLUS DE TONIQUE!", 17);
                                k->btl_msg_tmr = 35;
                                k->btl_atb = 100;
                            }
                        } else {
                            gba_sfx_play(2);
                            k->mode = MODE_FIELD;
                            load_place(k->place_slot, &k->song_id);
                            clamp_camera(k->px, k->py, &k->cam_x, &k->cam_y);
                            k->frame = 0; step->at = FADE_IN;
                            return flow_wait();
                        }
                        k->btl_hero = (u8)((k->btl_hero + 1u) % 3u);

                        if (k->btl_e0_hp <= 0 && k->btl_e1_hp <= 0) {
                            gba_sfx_play(6);
                            if ((s_save.story_flags & STORY_PORTAL_600) && !(s_save.story_flags & STORY_BOSS_DONE)) {
                                s_save.story_flags |= STORY_BOSS_DONE;
                                s_save.xp += 100u; s_save.gold += 200u;
                                memcpy(k->btl_msg, "CHAPITRE 1 TERMINE!", 20);
                            } else {
                                s_save.xp += 40u; s_save.gold += 60u;
                                memcpy(k->btl_msg, "VICTOIRE! +40XP +60G!", 22);
                            }
                            if (s_save.xp >= (u32)s_save.level * 50u) {
                                s_save.level++;
                                s_save.hp_max = (s16)(s_save.hp_max + 15);
                                s_save.hp = s_save.hp_max;
                                s_save.mp_max = (s16)(s_save.mp_max + 2);
                                s_save.mp = s_save.mp_max;
                                memcpy(k->btl_msg, "VICTOIRE! LEVEL UP!", 20);
                            }
                            k->btl_over = 1;
                            k->btl_msg_tmr = 95;
                        }
                    }
                }

                /* Screen-shake feedback on hits and Double Techs! */
                s16 shake_x = 0;
                if (k->btl_shake > 0u) {
                    shake_x = (k->btl_shake & 1u) ? 4 : -4;
                    k->btl_shake--;
                }
                gba_video_set_scroll(0, (s16)(k->cam_x + shake_x), k->cam_y);
                gba_video_set_scroll(1, (s16)(k->cam_x + shake_x), k->cam_y);

                /* Draw all 3 heroes left, 2 REAL Chrono Trigger enemies right (above battle panels)! */
                u8 anim = (u8)((k->frame >> 4) & 1u);
                update_hero_oam(0, 0, 56,  72, 2, anim, 0);
                update_hero_oam(1, 1, 38,  86, 2, anim, 1);
                update_hero_oam(2, 2, 74,  90, 2, anim, 2);
                if (k->btl_e0_hp > 0) { update_enemy_oam(3, k->btl_e0_kind, 172, 74, anim); }
                else { oam_mem[3].attr0 = ATTR0_HIDE; }
                if (k->btl_e1_hp > 0) { update_enemy_oam(4, k->btl_e1_kind, 200, 90, anim); }
                else { oam_mem[4].attr0 = ATTR0_HIDE; }

                gba_ui_battle(&s_save, k->btl_hero, k->btl_atb, k->btl_cursor,
                              k->btl_e0_hp, k->btl_e1_hp, k->btl_msg);
                k->frame++;
                return flow_wait();
            }

            /* MODE_FIELD */
            if (k->ui_state == 2) {
                if (hit & (KEY_R | KEY_B)) {
                    gba_sfx_play(1);
                    k->ui_state = 0; k->menu_msg[0] = '\0'; gba_ui_clear();
                } else if (hit & KEY_UP) {
                    gba_sfx_play(1);
                    k->menu_cursor = (u8)((k->menu_cursor + 4u) % 5u);
                    k->menu_msg[0] = '\0';
                    gba_ui_menu(&s_save, s_place->place_id, k->song_id, k->music_paused,
                                k->place_slot, GBA_WORLD_PLACE_COUNT, k->menu_cursor, k->menu_msg);
                } else if (hit & KEY_DOWN) {
                    gba_sfx_play(1);
                    k->menu_cursor = (u8)((k->menu_cursor + 1u) % 5u);
                    k->menu_msg[0] = '\0';
                    gba_ui_menu(&s_save, s_place->place_id, k->song_id, k->music_paused,
                                k->place_slot, GBA_WORLD_PLACE_COUNT, k->menu_cursor, k->menu_msg);
                } else if (hit & KEY_A) {
                    gba_sfx_play(2);
                    if (k->menu_cursor == 0) {
                        k->ui_state = 0; k->mode = MODE_BATTLE;
                        k->btl_hero = 0; k->btl_atb = 100; k->btl_cursor = 0;
                        k->btl_enemy_tmr = 0; k->btl_msg_tmr = 45; k->btl_shake = 0;
                        k->btl_e0_kind = (u8)(rng_next() & 3u);
                        k->btl_e1_kind = (u8)((k->btl_e0_kind + 1u + (rng_next() & 1u)) & 3u);
                        k->btl_e0_hp = 65; k->btl_e1_hp = 55; k->btl_over = 0;
                        memcpy(k->btl_msg, "EMBUSCADE! PRET!", 17);
                        k->song_id = 24; gba_music_play(k->song_id);
                    } else if (k->menu_cursor == 1) {
                        s_save.place_slot = k->place_slot; s_save.era_slot = k->era_slot;
                        s_save.song_id = k->song_id; s_save.px = k->px; s_save.py = k->py;
                        gba_save_write(&s_save); k->has_save = 1;
                        gba_sfx_play(4);
                        memcpy(k->menu_msg, "PARTIE SAUVEGARDEE!", 20);
                        gba_ui_menu(&s_save, s_place->place_id, k->song_id, k->music_paused,
                                    k->place_slot, GBA_WORLD_PLACE_COUNT, k->menu_cursor, k->menu_msg);
                    } else if (k->menu_cursor == 2) {
                        k->ui_state = 0; k->mode = MODE_WORLD;
                        k->cam_x = 240; k->cam_y = 140;
                        load_overworld_era(k->era_slot, k->cam_x, k->cam_y, &k->song_id);
                        k->frame = 0; step->at = FADE_IN;
                    } else if (k->menu_cursor == 3) {
                        k->pending_slot = (u8)((k->place_slot + 1u) % GBA_WORLD_PLACE_COUNT);
                        k->pending_spawn = 1; k->frame = 0; step->at = FADE_OUT;
                    } else {
                        k->song_id = (u8)((k->song_id + 1u) % GBA_SOUND_SONG_COUNT);
                        gba_music_play(k->song_id);
                        gba_ui_menu(&s_save, s_place->place_id, k->song_id, k->music_paused,
                                    k->place_slot, GBA_WORLD_PLACE_COUNT, k->menu_cursor, k->menu_msg);
                    }
                }
                return flow_wait();
            }

            if (k->ui_state == 1) {
                if (hit & (KEY_A | KEY_B)) {
                    gba_sfx_play(1);
                    k->ui_state = 0;
                    gba_ui_clear();
                    if (k->pending_portal) {
                        k->pending_portal = 0;
                        k->era_slot = 1; /* 600 AD Middle Ages */
                        k->pending_slot = 17; /* Place 19: Truce Canyon 600 AD */
                        k->pending_spawn = 1;
                        k->frame = 0;
                        step->at = FADE_OUT;
                    }
                }
                return flow_wait();
            }

            s16 dx = 0, dy = 0;
            if (held & KEY_LEFT)  { dx = -2; k->facing = 3; }
            if (held & KEY_RIGHT) { dx =  2; k->facing = 2; }
            if (held & KEY_UP)    { dy = -2; k->facing = 1; }
            if (held & KEY_DOWN)  { dy =  2; k->facing = 0; }

            bool moved = false;
            if (dx != 0 && is_walkable((s16)(k->px + dx), k->py)) { k->px = (s16)(k->px + dx); moved = true; }
            if (dy != 0 && is_walkable(k->px, (s16)(k->py + dy))) { k->py = (s16)(k->py + dy); moved = true; }
            if (moved) {
                s_trail_head = (u8)((s_trail_head + 1u) & (TRAIL_LEN - 1u));
                s_trail[s_trail_head] = (TrailEntry){ k->px, k->py, k->facing };
                k->walk_tick++;
            } else { k->walk_tick = 0; }
            if (k->exit_cooldown > 0u) { k->exit_cooldown--; }

            clamp_camera(k->px, k->py, &k->cam_x, &k->cam_y);
            gba_video_set_scroll(0, k->cam_x, k->cam_y);
            gba_video_set_scroll(1, k->cam_x, k->cam_y);

            /* Dynamic caterpillar party: Crono -> Marle (if met) -> Lucca (if met) */
            u8 anim = (u8)((k->walk_tick >> 3) & 1u);
            TrailEntry *t1 = &s_trail[(s_trail_head - 10u) & (TRAIL_LEN - 1u)];
            TrailEntry *t2 = &s_trail[(s_trail_head - 20u) & (TRAIL_LEN - 1u)];
            update_hero_oam(0, 0, (s16)(k->px - k->cam_x), (s16)(k->py - k->cam_y), k->facing, anim, 0);
            if (s_save.story_flags & STORY_MET_MARLE) {
                update_hero_oam(1, 1, (s16)(t1->x - k->cam_x), (s16)(t1->y - k->cam_y), t1->facing, anim, 1);
            } else { oam_mem[1].attr0 = ATTR0_HIDE; }
            if (s_save.story_flags & STORY_MET_LUCCA) {
                update_hero_oam(2, 2, (s16)(t2->x - k->cam_x), (s16)(t2->y - k->cam_y), t2->facing, anim, 2);
            } else { oam_mem[2].attr0 = ATTR0_HIDE; }
            if (s_npc_active) {
                u8 npc_hero = (s_place->place_id == 7) ? 2u : 1u;
                u8 npc_pal  = (s_place->place_id == 7) ? 2u : 1u;
                update_hero_oam(3, npc_hero, (s16)(s_npc_x - k->cam_x), (s16)(s_npc_y - k->cam_y), 0, 0, npc_pal);
            } else { oam_mem[3].attr0 = ATTR0_HIDE; }
            oam_mem[4].attr0 = ATTR0_HIDE;

            /* Chapter 1 story ambush when arriving in 600 AD Truce Canyon (Place 19)! */
            if (s_place->place_id == 19 && (s_save.story_flags & STORY_PORTAL_600) &&
                !(s_save.story_flags & STORY_BOSS_DONE)) {
                k->mode = MODE_BATTLE;
                k->btl_hero = 0; k->btl_atb = 100; k->btl_cursor = 0;
                k->btl_enemy_tmr = 0; k->btl_msg_tmr = 55; k->btl_shake = 0;
                k->btl_e0_kind = 1; k->btl_e1_kind = 3; /* Green Imp + Blue Imp */
                k->btl_e0_hp = 60; k->btl_e1_hp = 60; k->btl_over = 0;
                memcpy(k->btl_msg, "600 AD! EMBUSCADE IMP!", 23);
                k->song_id = 24; gba_music_play(k->song_id);
                return flow_wait();
            }

            if (k->exit_cooldown == 0u) {
                /* South mat of Crono's House 1F exits to 1000 AD World Map. */
                if (s_place->place_id == 1 && (k->py >> 4) >= 14) {
                    gba_sfx_play(2);
                    k->mode = MODE_WORLD; k->era_slot = 0;
                    k->cam_x = 240; k->cam_y = 140;
                    load_overworld_era(k->era_slot, k->cam_x, k->cam_y, &k->song_id);
                    k->frame = 0; step->at = FADE_IN;
                    return flow_wait();
                }
                /* Physical north transition: Leene Square (P:5) -> Telepod Exhibit (P:7). */
                if (s_place->place_id == 5 && (k->py >> 4) <= 2) {
                    gba_sfx_play(2);
                    k->pending_slot = 6u; /* slot 6 = Place 7 (Telepod) */
                    k->pending_spawn = 1;
                    k->frame = 0; step->at = FADE_OUT;
                    return flow_wait();
                }
                /* Physical south transition: Telepod Exhibit (P:7) -> Leene Square (P:5). */
                if (s_place->place_id == 7 && (k->py >> 4) >= 14) {
                    gba_sfx_play(2);
                    k->pending_slot = 4u; /* slot 4 = Place 5 (Leene Square) */
                    k->pending_spawn = 1;
                    k->frame = 0; step->at = FADE_OUT;
                    return flow_wait();
                }
                const GbaExit *ex = check_exit(k->px, k->py);
                if (ex != NULL) {
                    gba_sfx_play(2);
                    k->pending_slot = ex->dest_slot;
                    k->pending_px = (s16)(ex->dest_col * 16 + 8);
                    k->pending_py = (s16)(ex->dest_row * 16 + 8);
                    k->pending_spawn = 0;
                    k->frame = 0; step->at = FADE_OUT;
                    return flow_wait();
                }
            }

            if (hit & KEY_A) {
                if (s_npc_active) {
                    s16 ddx = (s16)(k->px - s_npc_x), ddy = (s16)(k->py - s_npc_y);
                    if (ddx < 0) { ddx = -ddx; }
                    if (ddy < 0) { ddy = -ddy; }
                    if (ddx < 48 && ddy < 48) {
                        bool trig = false;
                        show_npc_dialog(s_place->place_id, &s_save, &trig);
                        k->pending_portal = trig ? 1u : 0u;
                        k->ui_state = 1;
                        return flow_wait();
                    }
                }
            }
            if (hit & KEY_B) { k->music_paused ^= 1u; gba_music_pause(k->music_paused != 0); }
            if (hit & KEY_L) { k->song_id = (u8)((k->song_id + 1u) % GBA_SOUND_SONG_COUNT); gba_music_play(k->song_id); }
            if (hit & KEY_R) {
                gba_sfx_play(1);
                k->ui_state = 2; k->menu_msg[0] = '\0';
                gba_ui_menu(&s_save, s_place->place_id, k->song_id, k->music_paused,
                            k->place_slot, GBA_WORLD_PLACE_COUNT, k->menu_cursor, k->menu_msg);
            }
            if (hit & KEY_SELECT) {
                gba_sfx_play(2);
                k->mode = MODE_WORLD; k->cam_x = 240; k->cam_y = 140;
                load_overworld_era(k->era_slot, k->cam_x, k->cam_y, &k->song_id);
                k->frame = 0; step->at = FADE_IN;
            }
            if (hit & KEY_START) {
                k->mode = MODE_TITLE;
                k->has_save = gba_save_exists() ? 1u : 0u;
                load_title_screen(k->has_save != 0, k->title_cursor);
                k->frame = 0; step->at = FADE_IN;
            }
            return flow_wait();
        }
        }
    }
}

int main(void)
{
    irq_init(NULL);
    irq_add(II_VBLANK, NULL);
    gba_state_init();
    data_load(false);
    gba_video_init();
    hide_all_sprites();
    gba_music_init();
    for (;;) {
        VBlankIntrWait();
        gba_input_poll();
        flow_run(GameMain_GBA);
        gba_music_mix_frame();
        gba_video_vblank_flush();
    }
}
