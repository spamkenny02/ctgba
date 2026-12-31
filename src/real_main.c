/*
 * real_main.c: Bare-metal GBA entrypoint running the REAL unmodified
 * Chrono Trigger GameMain() (native/ct/src/field/main_loop.c), streaming
 * any of the 512 maps from ct_gamedata.bin and rendering live characters
 * from field_objects[] onto GBA hardware OAM at 60 FPS!
 */
#include "gba_platform.h"
#include "gba_field_rom.h"
#include "gba_ui.h"
#include "gba_tunnel.h"
#include "data/data.h"
#include "field/field.h"
#include "field/field_frame.h"
#include "field/field_objects.h"
#include "input/pads.h"
#include "sound/sound.h"
#include "system/flow.h"
#include "system/game.h"
#include "system/system.h"
#include "video/picture.h"
#include <string.h>
#include <tonc.h>

extern void gba_music_init(void);
extern bool gba_run_title_screen(void);
extern Flow GameMain(void);
extern void FieldFrameWork(void);
extern void MenuFrameWork(void);
extern void WorldFrameWork(void);
extern void BattleGfxFrameWork(void);
extern void SceneFrameWork(void);
extern volatile bool gba_restart_requested;

extern bool gba_scene_warp_params(u16 *phase, u8 *slope);

static EWRAM_BSS GbaLoadedPlace s_place_cache;
/* Each OAM slot owns four fixed OBJ tiles. The two immutable ROM
 * addresses identify both the artwork and the per-tile flip flags. */
typedef struct {
    const Tile *figure;
    const PoseSprite *part;
} SpriteCacheEntry;
static EWRAM_BSS SpriteCacheEntry s_sprite_cache[128];

static bool load_field(u16 place)
{
    /* A menu, battle or tunnel may have reused OBJ VRAM. */
    memset(s_sprite_cache, 0, sizeof(s_sprite_cache));
    return gba_field_load_place(place, &s_place_cache);
}

static u16 s_last_place = 0xFFFFu;
static WalkStep s_saved_walk_step;
static u8 s_saved_view_align;
static bool s_has_saved_walk;

static volatile u16 s_warp_base_x0, s_warp_base_x1;
static volatile u16 s_warp_isr_phase;
static volatile u8  s_warp_isr_amp;
static bool s_warp_hblank_on;

static const s8 k_warp_sin[32] = {
      0,   6,  12,  18,  23,  27,  30,  31,
     32,  31,  30,  27,  23,  18,  12,   6,
      0,  -6, -12, -18, -23, -27, -30, -31,
    -32, -31, -30, -27, -23, -18, -12,  -6
};

IWRAM_CODE static void warp_hblank_isr(void)
{
    u16 y = REG_VCOUNT;
    if (y >= 160u) {
        return;
    }
    int s = k_warp_sin[((y >> 2) + (s_warp_isr_phase >> 2)) & 31u];
    int dx = (s * (int)s_warp_isr_amp) >> 4;
    REG_BG0HOFS = (u16)(s_warp_base_x0 + dx);
    REG_BG1HOFS = (u16)(s_warp_base_x1 - (dx >> 1));
}

static void hide_all_oam(void)
{
    for (u32 i = 0; i < 128u; i++) {
        oam_mem[i].attr0 = ATTR0_HIDE;
    }
}

static void write_figure_tile_1d(u32 vram_tile, const Tile *tile, bool hflip)
{
    if (vram_tile >= 1024u) { return; }
    u16 *dst = (u16 *)&tile_mem[4][vram_tile];
    for (u32 r = 0; r < 8u; r++) {
        const u8 *row = tile->dots[r];
        u32 p0 = hflip ? row[7] : row[0];
        u32 p1 = hflip ? row[6] : row[1];
        u32 p2 = hflip ? row[5] : row[2];
        u32 p3 = hflip ? row[4] : row[3];
        u32 p4 = hflip ? row[3] : row[4];
        u32 p5 = hflip ? row[2] : row[5];
        u32 p6 = hflip ? row[1] : row[6];
        u32 p7 = hflip ? row[0] : row[7];
        dst[r * 2u + 0u] = (u16)((p0 & 0x0Fu) | ((p1 & 0x0Fu) << 4) | ((p2 & 0x0Fu) << 8) | ((p3 & 0x0Fu) << 12));
        dst[r * 2u + 1u] = (u16)((p4 & 0x0Fu) | ((p5 & 0x0Fu) << 4) | ((p6 & 0x0Fu) << 8) | ((p7 & 0x0Fu) << 12));
    }
}

/* Large enemies may remain script objects after a win. In Manoria the
 * ROM renderer would redraw Yakra even though Battle removed his figure.
 * Only suppress that returned sprite, leaving scripted actors untouched. */
static bool s_yakra_gone;

/* FieldFrameWork and FieldTakeScreen both publish through this hook.
 * Field rendering below writes OBJ tiles, palettes and OAM directly.
 * picture_send() is reserved for menus, world, scenes and battles, each
 * with its own sprite producer. Keep the field tile binding for transfers
 * without populating the unused 1024-entry software sprite array. */
void __wrap_FieldSpritesShow(void)
{
    picture.sprite_tiles = &field_sprite_tiles;
    picture.sprite_small = 8;
    picture.sprite_large = 16;
    picture.side_sprite_count = 0;
}

static void sync_real_field_sprites(u16 frame)
{
    (void)frame;
    /* Locate real OBJECT_LEADER position to drive the 240x160 GBA camera. */
    s16 cam_x = 0, cam_y = 0;
    bool found_leader = false;
    for (u32 i = 0; i < object_count && i < FIELD_OBJECTS; i++) {
        const FieldObject *o = &field_objects[i];
        if (o->out_of_play || o->x == NO_PLACE_YET) { continue; }
        if (o->type == OBJECT_LEADER) {
            cam_x = (s16)((o->x >> 4) - GBA_SCREEN_WIDTH / 2);
            cam_y = (s16)((o->y >> 4) - GBA_SCREEN_HEIGHT / 2);
            found_leader = true;
            break;
        }
    }
    if (!found_leader) {
        cam_x = 0;
        cam_y = 0;
    }
    /* The wreck is 93 pixels left of Crono on the upper bridge.
     * Keep it and Lucca in frame until the Chancellor takes its place. */
    if (s_last_place == 0x1cu && !field_party.player_control && found_leader &&
        battle_request.enemies[0].there && battle_request.enemies[0].kind == 0x93u &&
        game.story[STORY_BATTLE_RESULT] == BATTLE_WON) {
        cam_x -= 48;
    }
    /* Marle reappears above the stairs in the queen's chamber. On a
     * 160-line screen the leader can be more than half a screen below
     * her. Follow her down until normal framing fits both characters. */
    if (s_last_place == 0x7Au && !field_party.player_control && found_leader) {
        for (u32 i = 0; i < object_count && i < FIELD_OBJECTS; i++) {
            const FieldObject *o = &field_objects[i];
            if (o->type != OBJECT_APART || o->kind != MARLE || o->out_of_play ||
                o->drawing_state <= 0 || o->y == NO_PLACE_YET) { continue; }
            s16 focus = (s16)((o->y >> 4) - GBA_SCREEN_HEIGHT / 4);
            if (focus < cam_y && cam_y - focus < GBA_SCREEN_HEIGHT / 2) {
                cam_y = focus;
            }
            break;
        }
    }
    /* During the trip home Lucca and Marle stand up to 49 pixels
     * below Crono. Frame the group in the 80 lines above the text. */
    if (found_leader && !field_party.player_control &&
        dialogue.step != DIALOGUE_NONE && dialogue.place != 0u &&
        ((s_last_place == 0x71u && game.story[0] == 33u) ||
         (s_last_place == 8u && game.story[0] == 36u))) {
        cam_y += GBA_SCREEN_HEIGHT / 2 - 32;
    }
    s16 max_x = (s16)s_place_cache.width_px - GBA_SCREEN_WIDTH;
    s16 max_y = (s16)s_place_cache.height_px - GBA_SCREEN_HEIGHT;
    if (max_x < 0) { max_x = 0; }
    if (max_y < 0) { max_y = 0; }
    if (cam_x < 0)     { cam_x = 0; }
    if (cam_x > max_x) { cam_x = max_x; }
    if (cam_y < 0)     { cam_y = 0; }
    if (cam_y > max_y) { cam_y = max_y; }
    gba_video_set_scroll(0, cam_x, cam_y);
    gba_video_set_scroll(1, cam_x, cam_y);
    if (s_place_cache.width_px > 512u || s_place_cache.height_px > 512u) {
        gba_field_stream_layers(s_last_place, cam_x, cam_y);
    }

    /* Collect visible objects and sort descending by Y so lower sprites draw in front. */
    u8 vis[FIELD_OBJECTS];
    u32 vis_count = 0;
    for (u32 i = 0; i < object_count && i < FIELD_OBJECTS; i++) {
        const FieldObject *o = &field_objects[i];
        if (o->out_of_play || o->drawing_state <= 0 || !o->has_sprites || o->x == NO_PLACE_YET) {
            continue;
        }
        if (s_yakra_gone && i == battle_objects[0] &&
            o->type == OBJECT_ENEMY && o->kind == 0x90u) { continue; }
        if (o->look.figure >= FIGURES || o->look.poses >= figure_poses.count) {
            continue;
        }
        s16 ox = (s16)((o->x >> 4) - cam_x);
        s16 oy = (s16)((o->y >> 4) - cam_y);
        if (ox < -48 || ox > GBA_SCREEN_WIDTH + 48 || oy < -64 || oy > GBA_SCREEN_HEIGHT + 64) {
            continue;
        }
        vis[vis_count++] = (u8)i;
    }
    for (u32 a = 1; a < vis_count; a++) {
        u8 key = vis[a];
        u16 ky = field_objects[key].y;
        u32 b = a;
        while (b > 0 && field_objects[vis[b - 1]].y < ky) {
            vis[b] = vis[b - 1];
            b--;
        }
        vis[b] = key;
    }

    /* Render REAL field_figures SNES sprites (poses, flips, palettes) directly from ROM! */
    u32 oam_slot = 0;
    u32 vram_tile = 0;
    u8  palbank = 0;
    for (u32 v = 0; v < vis_count && oam_slot < 120u && palbank < 16u; v++) {
        const FieldObject *o = &field_objects[vis[v]];
        s16 ox = (s16)((o->x >> 4) - cam_x);
        s16 oy = (s16)((o->y >> 4) - cam_y);
        Bytes fbytes = block(&figure_tiles, o->look.figure);
        const Tile *ftiles = (const Tile *)(const void *)fbytes.at;
        u32 ftile_count = fbytes.size / sizeof(Tile);
        Bytes pbytes = block(&figure_poses, o->look.poses);
        unsigned count = look_sprites(o->look.size);
        u32 pose_count = (count != 0u) ? (pbytes.size / (count * sizeof(PoseSprite))) : 0u;
        if (ftiles == NULL || pose_count == 0u || o->pose >= pose_count) {
            continue;
        }
        const PoseSprite *parts = (const PoseSprite *)(const void *)pbytes.at + o->pose * count;

        /* Load exact 12-colour figure palette into OBJ palbank. */
        u16 pal_row = (o->colours < FIGURE_COLOUR_ROWS) ? o->colours : o->look.colours;
        pal_obj_mem[palbank * 16u + 0u] = 0;
        if (pal_row < FIGURE_COLOUR_ROWS) {
            for (u32 c = 0; c < FIGURE_COLOURS; c++) {
                pal_obj_mem[palbank * 16u + 1u + c] = figure_colours[pal_row][c];
            }
        }

        u8 gba_prio = (o->lower_priority >= 2u || o->upper_priority >= 2u)
                      ? 1u
                      : (u8)(3u - (o->lower_priority & 3u));
        /* The canyon arrival script leaves both priorities unset while
         * the leader drops from the gate. Keep the two gate halves and
         * leader above the opaque grass only during this cutscene. */
        if (s_last_place == 0x71u && !field_party.player_control &&
            !o->lower_priority && !o->upper_priority &&
            (vis[v] == field_party.members[0] ||
             ((o->x >> 4) == 136 && (o->y >> 4) == 95))) {
            gba_prio = 1u;
        }
        for (unsigned p = 0; p < count && oam_slot < 128u && (vram_tile + 4u) <= 1024u; p++) {
            const PoseSprite *sp = &parts[p];
            s16 sx = (s16)(ox + sp->dx);
            s16 sy = (s16)(oy + sp->dy);
            if (sx <= -16 || sx >= GBA_SCREEN_WIDTH || sy <= -16 || sy >= GBA_SCREEN_HEIGHT) {
                continue;
            }
            SpriteCacheEntry *entry = &s_sprite_cache[oam_slot];
            if (entry->figure != ftiles || entry->part != sp) {
                /* Check if all 4 tiles are valid and apply per-tile horizontal flip. */
                u16 raw0 = sp->tiles[0], raw1 = sp->tiles[1], raw2 = sp->tiles[2], raw3 = sp->tiles[3];
                u16 t0 = (u16)(raw0 & POSE_TILE), t1 = (u16)(raw1 & POSE_TILE);
                u16 t2 = (u16)(raw2 & POSE_TILE), t3 = (u16)(raw3 & POSE_TILE);
                if (t0 >= ftile_count || t1 >= ftile_count || t2 >= ftile_count || t3 >= ftile_count) {
                    continue;
                }
                /* For DCNT_OBJ_1D 16x16: [TL, TR, BL, BR] with per-tile hflip flag from SNES pose data. */
                write_figure_tile_1d(vram_tile + 0u, &ftiles[t0], (raw0 & POSE_TILE_FLIPPED) != 0u);
                write_figure_tile_1d(vram_tile + 1u, &ftiles[t1], (raw1 & POSE_TILE_FLIPPED) != 0u);
                write_figure_tile_1d(vram_tile + 2u, &ftiles[t2], (raw2 & POSE_TILE_FLIPPED) != 0u);
                write_figure_tile_1d(vram_tile + 3u, &ftiles[t3], (raw3 & POSE_TILE_FLIPPED) != 0u);
                entry->figure = ftiles;
                entry->part = sp;
            }
            oam_mem[oam_slot].attr0 = (u16)((sy & 0x00FF) | ATTR0_SQUARE | ATTR0_4BPP);
            oam_mem[oam_slot].attr1 = (u16)((sx & 0x01FF) | ATTR1_SIZE_16);
            oam_mem[oam_slot].attr2 = (u16)(vram_tile | ATTR2_PRIO(gba_prio) | ATTR2_PALBANK(palbank));
            oam_slot++;
            vram_tile += 4u;
        }
        palbank++;
    }
    for (u32 i = oam_slot; i < 128u; i++) {
        oam_mem[i].attr0 = ATTR0_HIDE;
    }
}

static void sync_native_dialogue_bg2(void)
{
    static bool s_was_open = false;
    static u32  s_last_box_row = 0xFFu;
    bool is_open = (dialogue.step != DIALOGUE_NONE);
    if (!is_open) {
        if (s_was_open) {
            gba_ui_clear();
            gba_video_set_scroll(2, 0, 0);
            s_was_open = false;
            s_last_box_row = 0xFFu;
        }
        return;
    }
    /* Palette bank 14: shifted 0..3 -> 1..4 (1=opaque Chrono deep blue, 2=shadow, 3=grey, 4=white). */
    pal_bg_mem[14u * 16u + 0u] = RGB15(0, 0, 0);
    pal_bg_mem[14u * 16u + 1u] = RGB15(2, 4, 14);
    pal_bg_mem[14u * 16u + 2u] = RGB15(0, 0, 4);
    pal_bg_mem[14u * 16u + 3u] = RGB15(20, 20, 24);
    pal_bg_mem[14u * 16u + 4u] = RGB15(31, 31, 31);

    u32 box_row = (dialogue.place == 0u) ? 1u : 10u; /* top or bottom */
    if (!s_was_open || box_row != s_last_box_row) {
        gba_ui_clear();
        gba_ui_box(0u, box_row, 32u, 10u);
        for (u32 line = 0; line < 4u; line++) {
            for (u32 half = 0; half < 2u; half++) {
                u32 row = box_row + 1u + line * 2u + half;
                for (u32 col = 0; col < 30u; col++) {
                    u16 tile = (u16)(64u + line * 64u + half * 32u + col);
                    se_mem[22][row * 32u + col] = (u16)(tile | SE_PALBANK(14u));
                }
            }
        }
        /* Hide the 1-cell border on col 0 and show full 240px text cleanly. */
        gba_video_set_scroll(2, 4, 0);
        s_last_box_row = box_row;
    }
    s_was_open = true;
}

void gba_run_title_demo(void)
{
    static const u16 k_demo_places[4] = { 5u, 112u, 340u, 10u };
    extern void gba_music_play(u8 song_id);

    REG_DISPCNT = DCNT_MODE0 | DCNT_BG0 | DCNT_BG1 | DCNT_BG2 | DCNT_OBJ_1D;
    REG_BG2CNT  = BG_CBB(2) | BG_SBB(22) | BG_4BPP | BG_REG_32x32 | BG_PRIO(0);
    gba_ui_init();
    gba_video_set_scroll(2, 0, 0);

    for (u32 i = 0; i < 4u; i++) {
        if (!load_field(k_demo_places[i])) { continue; }
        bool bg1_front = gba_field_bg1_front();
        REG_BG0CNT = BG_CBB(0) | BG_SBB(28) | BG_4BPP | BG_REG_64x64 | BG_PRIO(bg1_front ? 2 : 1);
        REG_BG1CNT = BG_CBB(0) | BG_SBB(24) | BG_4BPP | BG_REG_64x64 | BG_PRIO(bg1_front ? 1 : 2);
        for (u16 c = 0; c < 128u; c++) {
            gba_video_set_bg_palette(c, s_place_cache.palette[c]);
        }
        gba_video_set_bg_palette(0u, RGB15(0, 0, 0));
        if (s_place_cache.music_id != 0xFFu) {
            gba_music_play(s_place_cache.music_id);
        }
        gba_ui_clear();

        s16 max_x = (s_place_cache.width_px > GBA_SCREEN_WIDTH)
            ? (s16)(s_place_cache.width_px - GBA_SCREEN_WIDTH) : 0;
        s16 max_y = (s_place_cache.height_px > GBA_SCREEN_HEIGHT)
            ? (s16)(s_place_cache.height_px - GBA_SCREEN_HEIGHT) : 0;
        if (max_x > 160) { max_x = 160; }
        if (max_y > 160) { max_y = 160; }

        for (u16 f = 0; f < 240u; f++) {
            VBlankIntrWait();
            u16 hit = (u16)(gba_input_poll(), gba_input_pressed());
            if (hit & (KEY_A | KEY_START | KEY_B)) {
                gba_ui_clear();
                return;
            }
            s16 br = 15;
            if (f < 16u) { br = (s16)f; }
            else if (f >= 224u) { br = (s16)(239u - f); }
            gba_video_set_brightness(br);

            s16 cx = (s16)((max_x * (s32)f) / 239);
            s16 cy = (s16)((max_y * (s32)f) / 239);
            gba_video_set_scroll(0, cx, cy);
            gba_video_set_scroll(1, cx, cy);
            gba_video_vblank_flush();
        }
    }
    gba_ui_clear();
}

static void configure_game_video(void)
{
    REG_DISPCNT = DCNT_MODE0 | DCNT_BG0 | DCNT_BG1 | DCNT_BG2 | DCNT_OBJ | DCNT_OBJ_1D;
    REG_BG0CNT  = BG_CBB(0) | BG_SBB(28) | BG_4BPP | BG_REG_64x64 | BG_PRIO(1);
    REG_BG1CNT  = BG_CBB(0) | BG_SBB(24) | BG_4BPP | BG_REG_64x64 | BG_PRIO(2);
    gba_ui_init();
}

static void start_or_load_game(bool want_continue)
{
    extern void gba_new_game(void);
    extern int  MenuSaveCheck(unsigned place);
    extern void MenuSaveRead(unsigned place);
    extern void gba_set_pending_save_slot(u8 slot);
    extern void gba_world_stream_reset(void);
    bool loaded_save = false;
    gba_set_pending_save_slot(0xFFu);
    if (want_continue) {
        for (unsigned slot = 0; slot < 3u; slot++) {
            if (MenuSaveCheck(slot) == 0 /* SAVED_GOOD */) {
                MenuSaveRead(slot);
                gba_set_pending_save_slot((u8)slot);
                loaded_save = true;
                break;
            }
        }
    }
    if (!loaded_save) {
        gba_new_game();
    }
    gba_world_stream_reset();
    bool is_world = (game.arrival.place >= 0x1F0u && game.arrival.place <= 0x1F7u);
    if (is_world) {
        /* Keep screen black until WorldFrameWork uploads its real palette and tiles. */
        gba_video_set_brightness(0);
        s_last_place = 0xFFFFu;
    } else if (load_field(game.arrival.place)) {
        for (u16 i = 0; i < 240u; i++) {
            gba_video_set_bg_palette(i, s_place_cache.palette[i]);
        }
        gba_video_set_brightness(0);
        s_last_place = game.arrival.place;
    }
}

int main(void)
{
    irq_init(NULL);
    irq_add(II_VBLANK, NULL);

    gba_state_init();
    data_load(false);
    gba_video_init();
    gba_music_init();
    bool want_continue = gba_run_title_screen();

    picture_reset();
    hide_all_oam();
    configure_game_video();

    /* Load saved game if CONTINUER was chosen and a valid slot exists; otherwise start Place 1. */
    start_or_load_game(want_continue);
    gba_video_vblank_flush();

    u16 frame = 0;
    void (*last_fw)(void) = NULL;
    bool flying = false;
    for (;;) {
        VBlankIntrWait();
        gba_input_poll();
        pads_read();
        if (gba_restart_requested) {
            if (flying) { gba_tunnel_leave(); flying = false; }
            gba_restart_requested = false;
            bool continue_game = gba_run_title_screen();
            flow_restart();
            picture_reset();
            hide_all_oam();
            configure_game_video();
            last_fw = NULL;
            start_or_load_game(continue_game);
            gba_video_vblank_flush();
        }
        flow_run(GameMain);
        const FrameWork *fw = system_frame_work_now();
        void (*cur_fw)(void) = (fw != NULL) ? fw->run : NULL;
        if (cur_fw != NULL) {
            cur_fw();
        }
        bool in_pic_mode = (cur_fw == MenuFrameWork ||
                            cur_fw == WorldFrameWork ||
                            cur_fw == BattleGfxFrameWork ||
                            cur_fw == SceneFrameWork);
        bool in_tunnel_mode = (cur_fw != NULL && cur_fw != FieldFrameWork && !in_pic_mode);
        bool tunnel = in_tunnel_mode && picture.mode == 3 && picture.wide && picture.tall;
        if (flying && !tunnel) {
            gba_tunnel_leave();
            configure_game_video();
            s_last_place = 0xFFFFu;
        }
        if (tunnel) {
            gba_tunnel_publish(!flying);
        } else if (in_tunnel_mode) {
            if (cur_fw != last_fw) {
                if (s_warp_hblank_on) {
                    irq_disable(II_HBLANK);
                    s_warp_hblank_on = false;
                }
                hide_all_oam();
                gba_ui_clear();
                gba_video_set_brightness(0);
            }
        } else if (in_pic_mode) {
            if (cur_fw != last_fw) {
                hide_all_oam();
                gba_ui_clear();
                REG_BG2CNT = BG_CBB(2) | BG_SBB(22) | BG_4BPP | BG_REG_32x32 | BG_PRIO(0);
                gba_video_set_scroll(2, 0, 0);
                if (cur_fw == WorldFrameWork) {
                    extern void gba_world_stream_reset(void);
                    extern void gba_world_reload_vram(void);
                    gba_world_stream_reset();
                    if (last_fw == MenuFrameWork) {
                        gba_world_reload_vram();
                    }
                    REG_DISPCNT &= ~DCNT_BG2;
                } else {
                    REG_BG0CNT = BG_CBB(0) | BG_SBB(28) | BG_4BPP | BG_REG_64x64 | BG_PRIO(1);
                    REG_BG1CNT = BG_CBB(0) | BG_SBB(24) | BG_4BPP | BG_REG_64x64 | BG_PRIO(2);
                    REG_DISPCNT |= DCNT_BG2;
                }
            }
            if (cur_fw == WorldFrameWork) {
                extern u8 gba_world_number(void);
                bool zeal = (gba_world_number() == 5u); /* 0x1F5: islands on BG1 sit above clouds on BG0 */
                REG_BG0CNT = BG_CBB(0) | BG_SBB(28) | BG_4BPP | BG_REG_64x64 | BG_PRIO(zeal ? 2 : 1);
                REG_BG1CNT = BG_CBB(0) | BG_SBB(24) | BG_4BPP | BG_REG_64x64 | BG_PRIO(zeal ? 1 : 2);
            }
            picture_send();
            if (cur_fw == SceneFrameWork) {
                u16 wphase = 0u;
                u8 wslope = 0u;
                if (gba_scene_warp_params(&wphase, &wslope)) {
                    s_warp_base_x0 = (u16)picture.layer[LAYER_1].scroll_x;
                    s_warp_base_x1 = (u16)picture.layer[LAYER_2].scroll_x;
                    s_warp_isr_phase = wphase;
                    s_warp_isr_amp = (u8)(wslope ? (wslope * 3u) : 6u);
                    if (!s_warp_hblank_on) {
                        irq_add(II_HBLANK, warp_hblank_isr);
                        s_warp_hblank_on = true;
                    }
                } else if (s_warp_hblank_on) {
                    irq_disable(II_HBLANK);
                    s_warp_hblank_on = false;
                }
            } else if (s_warp_hblank_on) {
                irq_disable(II_HBLANK);
                s_warp_hblank_on = false;
            }
            if (cur_fw == WorldFrameWork) {
                extern void gba_world_stream_layers(void);
                gba_world_stream_layers();
            }
        } else {
            if (s_warp_hblank_on) {
                irq_disable(II_HBLANK);
                s_warp_hblank_on = false;
            }
            REG_DISPCNT |= DCNT_BG0 | DCNT_BG1 | DCNT_BG2;
            {
                bool bg1_front = gba_field_bg1_front();
                REG_BG0CNT = BG_CBB(0) | BG_SBB(28) | BG_4BPP | BG_REG_64x64 | BG_PRIO(bg1_front ? 2 : 1);
                REG_BG1CNT = BG_CBB(0) | BG_SBB(24) | BG_4BPP | BG_REG_64x64 | BG_PRIO(bg1_front ? 1 : 2);
            }
            bool left_pic_mode = (last_fw != NULL && last_fw != FieldFrameWork);
            if (game.arrival.place != s_last_place) { s_yakra_gone = false; }
            if (last_fw == BattleGfxFrameWork) {
                const BattleEnemyPlace *boss = &battle_request.enemies[0];
                s_yakra_gone = game.arrival.place == 0xC6u &&
                    game.story[STORY_BATTLE_RESULT] == BATTLE_WON &&
                    boss->there && boss->kind == 0x90u && !boss->seen;
            }
            if (left_pic_mode || game.arrival.place != s_last_place) {
                if (left_pic_mode) {
                    gba_ui_init();
                    if (s_has_saved_walk && game.arrival.place == s_last_place) {
                        walk_step = s_saved_walk_step;
                        field_view_align = s_saved_view_align;
                    }
                    if (walk_step.leader_height == 0u) {
                        walk_step.leader_height = 1u;
                    }
                }
                if (load_field(game.arrival.place)) {
                    for (u16 i = 0; i < 240u; i++) {
                        gba_video_set_bg_palette(i, s_place_cache.palette[i]);
                    }
                    s_last_place = game.arrival.place;
                }
            }
            s_saved_walk_step = walk_step;
            s_saved_view_align = field_view_align;
            s_has_saved_walk = true;
            sync_real_field_sprites(frame);
            sync_native_dialogue_bg2();
        }
        flying = tunnel;
        last_fw = cur_fw;
        frame++;
        if (!flying) { gba_video_vblank_flush(); }
        /* The native field does not use picture_send. Reveal it only
         * after the map, sprites, palette and scroll have been published. */
        if (cur_fw == FieldFrameWork) {
            gba_video_set_brightness(picture.off ? 0u : picture.brightness);
        }
    }
}
