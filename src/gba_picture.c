/*
 * gba_picture.c: Zero-RAM direct-VRAM GBA hardware backend for
 * native/ct/src/video/picture.h.
 *
 * Instead of allocating multi-MB desktop TileSet/TileMap arrays in EWRAM,
 * tiles and map cells stream directly into GBA hardware VRAM (0x06000000)
 * using 16-bit halfword writes:
 *   - BG0 (LAYER_1) map: SBB 28..31 (64x64)
 *   - BG1 (LAYER_2) map: SBB 24..27 (64x64)
 *   - Ground tiles:      CBB 0..1   (1024 4bpp tiles = 32 KB)
 *   - Sprite tiles:      CBB 4      (1024 4bpp tiles = 32 KB)
 */
#include "video/picture.h"
#include "world/world_map.h"
/* World and Field headers both declare OBJECT_LEADER. Keep their enum values
 * distinct in this backend, which needs the data definitions of both engines. */
#define OBJECT_LEADER GBA_FIELD_OBJECT_LEADER
#include "btlgfx/btlgfx_figures.h"
#include "btlgfx/btlgfx_screen.h"
#include "btlgfx/btlgfx_menus.h"
#include "field/field.h"
#undef OBJECT_LEADER
#include "data/btlgfx_windows_tables.h"
#include "gba_platform.h"
#include "gba_tunnel.h"
#include <string.h>
#include <tonc.h>

#include "scene/scene.h"
extern u16 scene_number;
extern void gba_race_present(bool entering);
static bool race_active;
Picture picture;

static s32 s_line_buf[SCREEN_LINES];
/* Share unused desktop HDMA/line-window scratch buffers in EWRAM (-8 KB).
 * Window producers are bounded to 0..223 (224 sentinel) via gba_window_bounds.h. */
static union {
    WindowEdge win_edges[2][226];
    WindowRow  win_rows[2][226];
    GroundEdge ground_edges[256];
} s_line_scratch;

/* Scratch tile/cells for out-of-range wide-screen side tiles (never displayed on 240x160). */
static Tile s_scratch_tile[4];
/* Pose identity for each native double-buffered fighter room. Art stays in ROM. */
static u8 s_battle_poses[FIGHTERS][FIGURE_ROOMS];
static u32 s_battle_pose_valid;
/* One ROM source per physical OBJ tile, including the mirror flag.
 * Zero means invalid, one means the transparent tile. ROM is immutable. */
extern TileSet battle_sprite_tiles;
static EWRAM_BSS u32 s_battle_sources[EFFECT_TILES];

/* A full, aligned OBJ is reusable if both its pose and art bank match.
 * Smaller and unaligned uploads still use the per-tile cache. */
typedef struct { const PoseSprite *part; const u8 *art; } PackedPart;
static EWRAM_BSS PackedPart s_parts[EFFECT_TILES / 4];

static void forget_battle_sources(TileSet *set, u32 first, u32 count)
{
    if (set != &battle_sprite_tiles || first >= EFFECT_TILES) { return; }
    if (count > EFFECT_TILES - first) { count = EFFECT_TILES - first; }
    memset(s_parts + first / 4, 0, ((first + count + 3) / 4 - first / 4) * sizeof(PackedPart));
    memset(s_battle_sources + first, 0, count * sizeof(u32));
}
/* Packed GBA entries for the currently published native Battle text page. */
static u16 s_battle_window_text[6][32];
static Cell s_scratch_cells[64];
static TileMap *s_map_at_map;
static u32 s_map_at_x, s_map_at_y;

extern TileSet menu_tiles;
extern TileSet menu_front_tiles;
extern TileSet menu_sprite_tiles;
extern TileSet world_layer_3_tiles;
extern TileSet world_wide_clouds_set;
extern TileSet world_sprite_tiles;
extern TileSet world_ground_tiles;
extern TileSet effect_layer_tiles;
extern TileSet scene_over_tiles;
extern TileSet scene_sprite_tiles;
extern TileSet scene_fine_tiles;
extern TileMap scene_maps[LAYERS];

#define MENU_FACES_FIRST  1024u
#define MENU_FACE_TILES   36u
#define MENU_FACES_COUNT  8u

static bool menu_front_remap_tile(u32 tile, u32 *out_vram)
{
    /* FRONT_CHAPTERS (0x1C0..0x27F, 3 slots x 2 rows x 32 cols) and
     * FRONT_SLOT_NUMBERS (0x280..0x33F) live past SBB 22 (tile 384).
     * Keep tile 256 (0x100) untouched as BG2's blank fill tile, and remap
     * visible columns into CBB 2 slots 257..370 (0 B RAM). */
    if (tile >= 0x1C0u && tile < 0x280u) {
        u32 off = tile - 0x1C0u;
        u32 slot = off >> 6;
        u32 row = (off >> 5) & 1u;
        u32 col = off & 31u;
        if (col < 17u) {
            *out_vram = 257u + slot * 34u + row * 17u + col;
            return true;
        }
        return false;
    }
    if (tile >= 0x280u && tile < 0x340u) {
        u32 off = tile - 0x280u;
        u32 slot = off >> 6;
        u32 row = (off >> 5) & 1u;
        u32 col = off & 31u;
        if (col < 2u) {
            *out_vram = 359u + slot * 4u + row * 2u + col;
            return true;
        }
        return false;
    }
    return false;
}

static inline u32 menu_face_vram_tile(u32 tile)
{
    /* Remap SNES TILES_FACES (1024..1311, 8 faces x 36 tiles) into verified
     * blank slots of menu_loaded_tiles: 508..759 (faces 0..6) and 408..443
     * (face 7), keeping all 8 portraits simultaneously resident in CBB 0..1. */
    u32 idx = tile - MENU_FACES_FIRST;
    if (idx < 7u * MENU_FACE_TILES) {
        return 508u + idx;
    }
    return 408u + (idx - 7u * MENU_FACE_TILES);
}

static bool is_pic_mode_active(void)
{
    return picture.sprite_tiles == &menu_sprite_tiles ||
           picture.sprite_tiles == &world_sprite_tiles ||
           picture.sprite_tiles == &battle_sprite_tiles ||
           picture.sprite_tiles == &scene_sprite_tiles;
}

/* Native dialogue letter tiles (field_over_tiles[0x100..0x1FF] = 4 lines x 2 rows x 32 cols). */
#define CT_TEXT_FIRST  0x100u
#define CT_TEXT_COUNT  256u
#define CT_TEXT_VRAM   64u
static union {
    Tile text[CT_TEXT_COUNT];
    TunnelScratch flight;
} s_over_letters;
_Static_assert(sizeof(TunnelScratch) <= sizeof s_over_letters.text, "tunnel exceeds text workspace");

TunnelScratch *gba_tunnel_scratch(void) { return &s_over_letters.flight; }

static inline u16 gba_cell_se(const Cell *c, u16 first_tile)
{
    u32 raw_tid = (u32)c->tile + first_tile;
    if (picture.sprite_tiles == &menu_sprite_tiles &&
        raw_tid >= MENU_FACES_FIRST &&
        raw_tid < (MENU_FACES_FIRST + MENU_FACES_COUNT * MENU_FACE_TILES)) {
        raw_tid = menu_face_vram_tile(raw_tid);
    }
    u16 tid = (u16)(raw_tid & 0x03FFu);
    return (u16)(tid |
                 ((u16)(c->hflip & 1u) << 10) |
                 ((u16)(c->vflip & 1u) << 11) |
                 ((u16)(c->palette & 0x0Fu) << 12));
}

static void write_tile_vram_4bpp(u32 cbb, u32 t, const Tile *tile)
{
    if (t >= 1024u) { return; }
    const u8 *dots = &tile->dots[0][0];
    u16 *dst = (u16 *)&tile_mem[cbb][t];
    for (u32 i = 0; i < 64u; i += 4u) {
        u16 p0 = (u16)((dots[i + 0] & 0x0Fu) | ((dots[i + 1] & 0x0Fu) << 4));
        u16 p1 = (u16)((dots[i + 2] & 0x0Fu) | ((dots[i + 3] & 0x0Fu) << 4));
        dst[i >> 2] = (u16)(p0 | (p1 << 8));
    }
}

static void write_text_tile_vram_4bpp(u32 cbb, u32 t, const Tile *tile)
{
    if (t >= 1024u) { return; }
    const u8 *dots = &tile->dots[0][0];
    u16 *dst = (u16 *)&tile_mem[cbb][t];
    for (u32 i = 0; i < 64u; i += 4u) {
        /* Shift 0..3 -> 1..4 so pixel 0 becomes opaque Chrono deep blue inside the window box. */
        u16 p0 = (u16)(((dots[i + 0] & 0x03u) + 1u) | (((dots[i + 1] & 0x03u) + 1u) << 4));
        u16 p1 = (u16)(((dots[i + 2] & 0x03u) + 1u) | (((dots[i + 3] & 0x03u) + 1u) << 4));
        dst[i >> 2] = (u16)(p0 | (p1 << 8));
    }
}

/* Only the Equipment preview needs room for a right-hand text column.
 * Rotate the first 24 BG1 cells so the 16-cell box starts at column 0.
 * Move its six icons and both arrows by the same amount in OAM. */
extern u8 menu_screen, menu_step, main_choice;
static inline bool equipment_preview(void)
{
    return picture.sprite_tiles == &menu_sprite_tiles && menu_screen == 0u && main_choice == 0u;
}

static void write_cell_vram(u32 sbb_base, u32 x, u32 y, const Cell *cell, u16 first_tile)
{
    if (sbb_base == 22u) {
        /* BG2 is 32x32 (1 screenblock) so never overflow into BG1 at SBB 24.
         * Also remap MENU_SAVE chapter/slot tiles into CBB 2 256..375 and mask
         * anything else >= 384 so SBB 22..31 tilemaps are never drawn as garbage. */
        if (x >= 32u || y >= 32u) { return; }
        u32 raw_tid = (u32)cell->tile + first_tile;
        if (picture.sprite_tiles == &menu_sprite_tiles && raw_tid >= 384u) {
            u32 mapped = 0u;
            if (menu_front_remap_tile(raw_tid, &mapped)) {
                Cell c = *cell;
                c.tile = (u16)(mapped - first_tile);
                se_mem[22u][y * 32u + x] = gba_cell_se(&c, first_tile);
                return;
            }
            se_mem[22u][y * 32u + x] = 0u;
            return;
        }
        se_mem[22u][y * 32u + x] = gba_cell_se(cell, first_tile);
        return;
    }
    if (picture.sprite_tiles == &world_sprite_tiles) {
        /* World maps are 128x128 tiles; wrap cleanly onto GBA 64x64 screenblocks. */
        x &= 63u;
        y &= 63u;
    } else if (x >= 64u || y >= 64u) {
        return;
    }
    if (sbb_base == 24u && y >= 12u && y < 18u && x < 24u && equipment_preview()) {
        x = x < 8u ? x + 16u : x - 8u;
    }
    u32 sb = sbb_base + (y >> 5) * 2u + (x >> 5);
    se_mem[sb][(y & 31u) * 32u + (x & 31u)] = gba_cell_se(cell, first_tile);
}

static u32 tileset_cbb(const TileSet *set)
{
    if (set == picture.sprite_tiles ||
        set == &menu_sprite_tiles ||
        set == &world_sprite_tiles ||
        set == &battle_sprite_tiles ||
        set == &scene_sprite_tiles) {
        return 4u;
    }
    return 0u; /* ground tiles live in CBB 0..1 */
}

static u32 tilemap_sbb(const TileMap *map)
{
    /* Scene setup writes its maps before assigning picture.layer[]. */
    if (map == &scene_maps[LAYER_1]) { return 28u; }
    if (map == &scene_maps[LAYER_2]) { return 24u; }
    if (map == &scene_maps[LAYER_3]) { return 22u; }
    if (map == picture.layer[LAYER_1].map) { return 28u; }
    if (map == picture.layer[LAYER_2].map) { return 24u; }
    if (map == picture.layer[LAYER_3].map) { return 22u; }
    return 0u;
}

/* MenuFigureTilesSend builds one tile at a time through tile_at, then
 * calls tiles_changed. Keep the 512 common OBJ tiles intact. Each hero
 * needs at most eight 16x16 parts, the two extra slots can use 24. */
static u16 pending_menu_tile;

static unsigned menu_obj_index(unsigned logical)
{
    unsigned slot = (logical - 512u) / 256u;
    unsigned offset = logical & 255u;
    if (slot < 7u && offset < 32u) { return 512u + slot * 32u + offset; }
    if (slot >= 7u && slot < 9u && offset < 96u) {
        return 736u + (slot - 7u) * 96u + offset;
    }
    return 1024u;
}

static void flush_menu_tile(void)
{
    if (pending_menu_tile) {
        write_tile_vram_4bpp(4u, pending_menu_tile, &s_scratch_tile[3]);
        pending_menu_tile = 0;
    }
}

Tile *tile_at(TileSet *set, u32 tile)
{
    if (set == &menu_sprite_tiles && tile >= 512u) {
        flush_menu_tile();
        pending_menu_tile = (u16)menu_obj_index(tile);
        return &s_scratch_tile[3];
    }
    if (set == &menu_front_tiles) {
        u32 mapped = 0u;
        if (menu_front_remap_tile(tile, &mapped)) {
            return &s_over_letters.text[(mapped - 257u) + 142u];
        }
    }
    if (set != NULL && set->colours == 4u &&
        tile >= CT_TEXT_FIRST && tile < (CT_TEXT_FIRST + CT_TEXT_COUNT)) {
        return &s_over_letters.text[tile - CT_TEXT_FIRST];
    }
    (void)set;
    (void)tile;
    memset(&s_scratch_tile[0], 0, sizeof(s_scratch_tile[0]));
    return &s_scratch_tile[0];
}

/* The two battle message rows start at offsets 0 and 48. The normal
 * text base (64) would put row two on the HUD digits at 0x73..0x7C.
 * Reserve 257..336 in CBB2, after the font and transparent tile 256,
 * before divider 371 and the map at 384. */
static inline u32 text_vram_index(const TileSet *set, u32 idx)
{
    if (picture.sprite_tiles == &battle_sprite_tiles &&
        (set == &field_over_tiles || set == &effect_layer_tiles) &&
        idx < MESSAGE_LOWER - MESSAGE_UPPER + MESSAGE_COLUMNS) {
        return 257u + idx;
    }
    return CT_TEXT_VRAM + idx;
}

void tiles_changed(TileSet *set, u32 first, u32 count)
{
    if (set == NULL || count == 0u) { return; }
    if (set == &menu_sprite_tiles) { flush_menu_tile(); }
    if (set == &battle_sprite_tiles && first >= FIGURE_TILES) {
        u32 slot = (first - FIGURE_TILES) / FIGURE_ROOM;
        if (slot < FIGHTERS * FIGURE_ROOMS) {
            s_battle_poses[slot / FIGURE_ROOMS][slot % FIGURE_ROOMS] = figures[slot / FIGURE_ROOMS].picture;
            s_battle_pose_valid |= 1u << slot;
        }
    }
    if (set == &menu_front_tiles && (first + count) > 0x1C0u && first < 0x340u) {
        u32 lo = (first > 0x1C0u) ? first : 0x1C0u;
        u32 hi = ((first + count) < 0x340u) ? (first + count) : 0x340u;
        for (u32 t = lo; t < hi; t++) {
            u32 mapped = 0u;
            if (menu_front_remap_tile(t, &mapped)) {
                write_tile_vram_4bpp(2u, mapped, &s_over_letters.text[(mapped - 257u) + 142u]);
            }
        }
        set->version++;
        if (first >= 0x1C0u) { return; }
    }
    if (set->colours == 4u) {
        u32 end = first + count;
        u32 lo = (first > CT_TEXT_FIRST) ? first : CT_TEXT_FIRST;
        u32 hi = (end < (CT_TEXT_FIRST + CT_TEXT_COUNT)) ? end : (CT_TEXT_FIRST + CT_TEXT_COUNT);
        for (u32 t = lo; t < hi; t++) {
            u32 idx = t - CT_TEXT_FIRST;
            if (set == &menu_front_tiles && (CT_TEXT_VRAM + idx) >= 256u) { continue; }
            if (set == &field_over_tiles && picture.sprite_tiles != &battle_sprite_tiles) {
                /* Dialogue uses 12 rows starting at row 4 in each 16-row
                 * line. Expand into its top padding, preserving descenders,
                 * horizontal advances and native line breaks. Both source
                 * tiles have already been drawn when TextDrawLetter commits. */
                static const u8 sample[16] = {0,4,5,5,6,7,8,8,9,10,10,11,12,13,14,15};
                Tile enlarged;
                const Tile *pair = &s_over_letters.text[idx & ~32u];
                for (u32 row = 0; row < 8u; row++) {
                    u32 y = sample[(idx & 32u ? 8u : 0u) + row];
                    memcpy(enlarged.dots[row], pair[y >= 8u ? 32u : 0u].dots[y & 7u], 8);
                }
                write_text_tile_vram_4bpp(2u, CT_TEXT_VRAM + idx, &enlarged);
            } else {
                write_text_tile_vram_4bpp(2u, text_vram_index(set, idx), &s_over_letters.text[idx]);
            }
        }
    }
    set->version++;
}

void tiles_write(TileSet *set, u32 first, const Tile *tiles, u32 count)
{
    if (set == NULL || tiles == NULL || count == 0u) { return; }
    forget_battle_sources(set, first, count);
    if (set == &scene_fine_tiles) {
        /* Text BG0 supports 512 8bpp tiles in the same 32 KiB ground area. */
        for (u32 t = 0; t < count && first + t < 512u; t++) {
            volatile u16 *to = (volatile u16 *)(0x06000000u + (first + t) * 64u);
            const u8 *dots = &tiles[t].dots[0][0];
            for (u32 p = 0; p < 64u; p += 2u) {
                to[p / 2u] = (u16)(dots[p] | (u16)dots[p + 1u] << 8);
            }
        }
        set->version++;
        return;
    }
    if ((set == &effect_layer_tiles || set == &field_over_tiles) && tiles == battle_font) {
        /* Reserve tile 256 as transparent. Font pixels 0..3 become 1..4,
         * allowing opaque text backgrounds without another hardware layer. */
        for (u32 i = 0; i < count && i < 256u; i++) {
            write_text_tile_vram_4bpp(2u, i, &tiles[i]);
        }
        Tile empty = { 0 };
        write_tile_vram_4bpp(2u, 256u, &empty);
        set->version++;
        return;
    }
    if (set == &menu_front_tiles || set == &world_layer_3_tiles ||
        set == &effect_layer_tiles || set == &scene_over_tiles) {
        /* 2bpp layer-3 tiles live in CBB 2 (BG2). SBB 22 (BG2 map) starts at
         * tile index 384 (0x180), so never write at or past 384 into it. */
        for (u32 i = 0; i < count; i++) {
            u32 t = first + i;
            /* Battle BG2 displays the command map, never the native effect
             * map. Its 256 effect tiles would replace the entire HUD font
             * in CBB2 during boss dissolves. Font uploads are handled above. */
            if (set == &effect_layer_tiles && t < 256u) { continue; }
            if (t < 384u) {
                write_tile_vram_4bpp(2u, t, &tiles[i]);
            } else if (set == &menu_front_tiles) {
                u32 mapped = 0u;
                if (menu_front_remap_tile(t, &mapped)) {
                    write_tile_vram_4bpp(2u, mapped, &tiles[i]);
                }
            }
        }
        set->version++;
        return;
    }
    /* Skip 2bpp layer-3 (4-colour) tiles and unused widescreen cloud sheet. */
    if (set->colours == 4u || set == &world_wide_clouds_set) { return; }
    if (set == &menu_tiles && first >= MENU_FACES_FIRST &&
        first < (MENU_FACES_FIRST + MENU_FACES_COUNT * MENU_FACE_TILES)) {
        for (u32 i = 0; i < count && (first + i) < (MENU_FACES_FIRST + MENU_FACES_COUNT * MENU_FACE_TILES); i++) {
            write_tile_vram_4bpp(0u, menu_face_vram_tile(first + i), &tiles[i]);
        }
        set->version++;
        return;
    }
    u32 cbb = tileset_cbb(set);
    /* Both CBB 0..1 (BG) and CBB 4..5 (OBJ) hold 1024 4bpp tiles (32 KB) in Mode 0. */
    u32 max_tile = 1024u;
    for (u32 i = 0; i < count && (first + i) < max_tile; i++) {
        write_tile_vram_4bpp(cbb, first + i, &tiles[i]);
    }
    set->version++;
}

void tiles_clear(TileSet *set, u32 first, u32 count)
{
    if (set == NULL || count == 0u) { return; }
    if (set == &scene_fine_tiles) {
        Tile empty = { 0 };
        for (u32 t = 0; t < count && first + t < 512u; t++) {
            tiles_write(set, first + t, &empty, 1u);
        }
        return;
    }
    forget_battle_sources(set, first, count);
    if (set == &battle_sprite_tiles && first == 0u) { s_battle_pose_valid = 0u; }
    if (set == &menu_front_tiles && (first + count) > 0x1C0u && first < 0x340u) {
        u32 lo = (first > 0x1C0u) ? first : 0x1C0u;
        u32 hi = ((first + count) < 0x340u) ? (first + count) : 0x340u;
        for (u32 t = lo; t < hi; t++) {
            u32 mapped = 0u;
            if (menu_front_remap_tile(t, &mapped)) {
                u32 idx = (mapped - 257u) + 142u;
                memset(&s_over_letters.text[idx], 0, sizeof(Tile));
                write_tile_vram_4bpp(2u, mapped, &s_over_letters.text[idx]);
            }
        }
        set->version++;
        if (first >= 0x1C0u) { return; }
    }
    if (set->colours == 4u) {
        u32 end = first + count;
        u32 lo = (first > CT_TEXT_FIRST) ? first : CT_TEXT_FIRST;
        u32 hi = (end < (CT_TEXT_FIRST + CT_TEXT_COUNT)) ? end : (CT_TEXT_FIRST + CT_TEXT_COUNT);
        for (u32 t = lo; t < hi; t++) {
            u32 idx = t - CT_TEXT_FIRST;
            memset(&s_over_letters.text[idx], 0, sizeof(Tile));
            write_text_tile_vram_4bpp(2u, text_vram_index(set, idx), &s_over_letters.text[idx]);
        }
        set->version++;
        return;
    }
    u32 cbb = tileset_cbb(set);
    Tile zero;
    memset(&zero, 0, sizeof(zero));
    for (u32 i = 0; i < count && (first + i) < 1024u; i++) {
        write_tile_vram_4bpp(cbb, first + i, &zero);
    }
    set->version++;
}

Cell *map_at(TileMap *map, u32 x, u32 y)
{
    s_map_at_map = map;
    s_map_at_x = x;
    s_map_at_y = y;
    return &s_scratch_cells[0];
}

void map_changed(TileMap *map, u32 y, u32 rows)
{
    if (map == NULL) { return; }
    if (is_pic_mode_active() && map == s_map_at_map && y == s_map_at_y && rows == 1u) {
        u32 sbb = tilemap_sbb(map);
        if (sbb != 0u) {
            u16 ft = 0u;
            if (sbb == 28u)      { ft = picture.layer[LAYER_1].first_tile; }
            else if (sbb == 24u) { ft = picture.layer[LAYER_2].first_tile; }
            else if (sbb == 22u) { ft = picture.layer[LAYER_3].first_tile; }
            u32 max_cols = (sbb == 22u) ? 32u : 32u;
            for (u32 col = 0; col < max_cols && (s_map_at_x + col) < 64u; col++) {
                write_cell_vram(sbb, s_map_at_x + col, y, &s_scratch_cells[col], ft);
            }
        }
        s_map_at_map = NULL;
    }
    map->version++;
}

void map_put(TileMap *map, u32 x, u32 y, Cell cell)
{
    if (map == NULL) { return; }
    if (map == &field_maps[LAYER_3] && x < 32u &&
        y >= FIELD_BATTLE_ROWS + 1u && y < FIELD_BATTLE_ROWS + 7u) {
        if (cell.tile >= FIELD_OVER_LETTERS && cell.tile < FIELD_OVER_LETTERS + 256u) {
            Cell packed = cell;
            packed.tile -= FIELD_OVER_LETTERS;
            packed.palette = cell.palette == 3u ? 15u : 14u;
            s_battle_window_text[y - FIELD_BATTLE_ROWS - 1u][x] = gba_cell_se(&packed, 0u);
        } else {
            s_battle_window_text[y - FIELD_BATTLE_ROWS - 1u][x] = (u16)(14u << 12);
        }
        map->version++;
        return;
    }
    u32 sbb = tilemap_sbb(map);
    if (sbb != 0u) {
        u16 ft = (sbb == 28u) ? picture.layer[LAYER_1].first_tile :
                 (sbb == 22u) ? picture.layer[LAYER_3].first_tile :
                                picture.layer[LAYER_2].first_tile;
        write_cell_vram(sbb, x, y, &cell, ft);
    }
    map->version++;
}

/* The desktop SceneMapPut writes many map_at pointers then notifies a row.
 * GBA has only a scratch cell, so publish each cell directly to VRAM. */
void SceneMapPut(TileMap *map, u32 x, u32 y, u32 wide, u32 high, const Cell *cells)
{
    for (u32 row = 0; row < high; row++) {
        for (u32 col = 0; col < wide; col++) {
            map_put(map, x + col, y + row, *cells++);
        }
    }
}

void map_fill(TileMap *map, u32 x, u32 y, u32 width, u32 height, Cell cell)
{
    if (map == NULL) { return; }
    u32 sbb = tilemap_sbb(map);
    if (sbb != 0u) {
        u16 ft = (sbb == 28u) ? picture.layer[LAYER_1].first_tile :
                 (sbb == 22u) ? picture.layer[LAYER_3].first_tile :
                                picture.layer[LAYER_2].first_tile;
        for (u32 dy = 0; dy < height; dy++) {
            for (u32 dx = 0; dx < width; dx++) {
                write_cell_vram(sbb, x + dx, y + dy, &cell, ft);
            }
        }
    }
    map->version++;
}

GroundEdge *picture_ground(TileSet *tiles, TileMap *map, int first, int end)
{
    picture.ground.on = true;
    picture.ground.tiles = tiles;
    picture.ground.map = map;
    picture.ground.first = (s16)first;
    picture.ground.end = (s16)end;
    return s_line_scratch.ground_edges;
}

void picture_ground_off(void) { picture.ground.on = false; }

void picture_reset(void)
{
    memset(&picture, 0, sizeof(picture));
    memset(s_line_buf, 0, sizeof(s_line_buf));
    picture.off = true;
    s_map_at_map = NULL;
}

/* Reconstruct one virtual fighter sprite from the native pose's four tiles.
 * Common UI tiles also come from ROM because the first 512 OBJ tiles are reused
 * for the visible sprite list. Effect tiles at 512..1023 stay untouched. */
static bool upload_battle_sprite(u16 logical, u16 physical, unsigned pixels)
{
    static const u16 offsets[4] = { 0, 1, 16, 17 };
    unsigned quarters = pixels == 16u ? 4u : 1u;
    const PoseSprite *part = NULL;
    Bytes art = { 0 };
    if (logical >= FIGURE_TILES) {
        u32 slot = (logical - FIGURE_TILES) / FIGURE_ROOM;
        u32 within = (logical - FIGURE_TILES) % FIGURE_ROOM;
        u32 figure = slot / FIGURE_ROOMS;
        u32 sprite = within / 32u * 8u + within % 32u / 2u;
        if (slot >= FIGHTERS * FIGURE_ROOMS || !(s_battle_pose_valid & (1u << slot))) { return false; }
        const FigureLook *look = &figures[figure].look;
        unsigned parts = look_sprites(look->size);
        Bytes poses = block(&figure_poses, look->poses);
        u32 pose = s_battle_poses[figure][slot % FIGURE_ROOMS];
        if (sprite >= parts || (pose + 1u) * parts * sizeof(PoseSprite) > poses.size) { return false; }
        part = (const PoseSprite *)(const void *)poses.at + pose * parts + sprite;
        art = block(&figure_tiles, look->figure);
    }
    PackedPart *cached = &s_parts[physical / 4];
    if (part && quarters == 4 && !(physical & 3u)) {
        if (cached->part == part && cached->art == art.at) { return true; }
        *cached = (PackedPart){part, art.at};
    } else {
        cached->part = NULL;
        if ((physical & 3u) && quarters == 4) { cached[1].part = NULL; }
    }
    for (unsigned q = 0; q < quarters; q++) {
        const Tile *source = NULL;
        bool flip = false;
        if (part != NULL) {
            u16 wanted = part->tiles[q];
            unsigned number = wanted & POSE_TILE;
            if (number && number < art.size / sizeof(Tile)) {
                source = (const Tile *)(const void *)art.at + number;
                flip = (wanted & POSE_TILE_FLIPPED) != 0;
            }
        } else if (logical + offsets[q] < BATTLE_COMMON_TILES) {
            source = &battle_common_tiles[logical + offsets[q]];
        }
        u32 key = source ? (u32)(uintptr_t)source | (flip ? 0x80000000u : 0u) : 1u;
        if (s_battle_sources[physical + q] == key) { continue; }
        s_battle_sources[physical + q] = key;
        if (!source) {
            static const Tile empty = { 0 };
            write_tile_vram_4bpp(4u, physical + q, &empty);
        } else if (!flip) {
            write_tile_vram_4bpp(4u, physical + q, source);
        } else {
            Tile mirrored;
            for (u32 y = 0; y < 8u; y++) {
                for (u32 x = 0; x < 8u; x++) {
                    mirrored.dots[y][x] = source->dots[y][7u - x];
                }
            }
            write_tile_vram_4bpp(4u, physical + q, &mirrored);
        }
    }
    return true;
}

extern u8 menu_lines_on, bag_cursor;

static bool item_targets(void)
{
    /* LINE_WINDOW from menu/item_use.c while choosing a party member. */
    return menu_step == 3u && (menu_lines_on & 4u);
}

static int bag_scroll_pixels(void)
{
    return menu_step >= 2u && bag_cursor > 7u ? (bag_cursor - 7) * 16 : 0;
}

/* The Guardian's head belongs to the backdrop. A single camera translation
 * that includes the party at y=185 would discard most of the boss. Keep
 * the head and project each fighter as a unit into the 112-pixel arena. */
static bool guardian_battle(void)
{
    return picture.sprite_tiles == &battle_sprite_tiles &&
           battle_request.enemies[0].there && battle_request.enemies[0].kind == 0xd4u;
}

static int guardian_lift(unsigned fighter)
{
    int y = figure_mover(fighter)->y;
    if (y <= 80) { return 0; }
    /* Leave the Bits above the party even at the bottom of their orbit. */
    return fighter < MEMBERS ? (y - 80) / 2 : (y - 80) * 3 / 4;
}

static void guardian_sprite(Sprite *sp, unsigned i)
{
    if (sp->tile >= FIGURE_TILES) {
        unsigned n = (sp->tile - FIGURE_TILES) / (FIGURE_ROOM * FIGURE_ROOMS);
        if (n < FIGHTERS) { sp->y -= guardian_lift(n); }
    } else if (i < menu_sprite_count) {
        if (sp->tile == 6 && battle_menu.active < MEMBERS) {
            sp->y -= guardian_lift(battle_menu.active);
        } else {
            for (unsigned n = 0; n < FIGHTERS; ++n) {
                if (figures[n].present &&
                    menu_sprites[i].x == figure_mover(n)->x + figures[n].body_x - 16 &&
                    menu_sprites[i].y == figure_mover(n)->y + figures[n].body_y) {
                    sp->y -= guardian_lift(n);
                    break;
                }
            }
        }
    } else if (sp->y > 80) {
        sp->y -= (sp->y - 80) / 2;
    }
}

/* Keep the formation in frame on the shorter screen. Anchor the crop
 * to starting positions so attacks and damage numbers never move it.
 * Leave four pixels below the lowest member for the selection marker. */
static int battle_view_y(bool tank)
{
    if (picture.sprite_tiles != &battle_sprite_tiles) { return 0; }
    if (guardian_battle()) { return battle_screen.windows_low ? 32 : -16; }
    /* Reserve the six-row panel below the Dragon Tank. */
    if (battle_screen.windows_low) {
        return tank ? 48 : 0;
    }
    int crop = 0;
    for (unsigned i = 0; i < MEMBERS; ++i) {
        if (!figures[i].present) { continue; }
        const BattlePlace *place = &battle_request.party[i];
        int bottom = place->row * 16 + place->dot_y + 4;
        if (bottom > GBA_SCREEN_HEIGHT + crop) { crop = bottom - GBA_SCREEN_HEIGHT; }
    }
    int limit = SCREEN_LINES - GBA_SCREEN_HEIGHT;
    return crop < limit ? crop : limit;
}

static void flush_sprites_oam(int view_x, int view_y)
{
    u32 oam_slot = 0;
    u16 battle_tile = 0;
    bool guardian = guardian_battle();
    bool snes_2d_sprites = is_pic_mode_active();
    for (u32 i = 0; i < SPRITES && oam_slot < 128u; i++) {
        if (!picture.sprites[i].shown) { continue; }
        Sprite adjusted = picture.sprites[i];
        if (guardian) { guardian_sprite(&adjusted, i); }
        adjusted.x -= view_x;
        adjusted.y -= view_y;
        if (race_active) {
            adjusted.x -= 8;
            if (adjusted.y >= 160) { adjusted.y -= 64; }
        }
        if (picture.sprite_tiles == &menu_sprite_tiles && menu_screen == 2u) {
            if (item_targets()) {
                adjusted.x -= adjusted.tile >= 512u ? 80 : 120;
                adjusted.y -= adjusted.tile >= 512u ? 72 : 88;
            } else if (adjusted.y >= 80) {
                adjusted.y -= 48 + bag_scroll_pixels();
            }
        }
        if (i < 8u && equipment_preview()) {
            adjusted.x -= 64;
        }
        if (picture.sprite_tiles == &scene_sprite_tiles &&
            picture.layer[LAYER_1].tiles == &scene_fine_tiles) {
            adjusted.x -= (SCREEN_WIDTH - GBA_SCREEN_WIDTH) / 2;
            adjusted.y -= (SCREEN_LINES - GBA_SCREEN_HEIGHT) / 2;
        }
        const Sprite *sp = &adjusted;
        u16 hf = sp->hflip ? ATTR1_HFLIP : 0u;
        u16 vf = sp->vflip ? ATTR1_VFLIP : 0u;
        /* SNES priority 3=front..0=back -> GBA priority 0=front..3=back. */
        u16 prio = (u16)(3u - (sp->priority & 3u));
        /* In Battle, keep fighter/effect sprites behind the BG2 HUD panel (prio 0)
         * while letting common UI sprites (cursor hand, numbers) draw above it. */
        if (picture.sprite_tiles == &battle_sprite_tiles && prio == 0u && sp->tile >= BATTLE_COMMON_TILES) {
            prio = 1u;
        }
        u16 pb = (u16)(sp->palette & 15u);
        unsigned px = sp->large ? picture.sprite_large : picture.sprite_small;
        u16 obj_tile = sp->tile;
        if (picture.sprite_tiles == &menu_sprite_tiles && obj_tile >= 512u) {
            obj_tile = (u16)menu_obj_index(obj_tile);
            if (obj_tile >= 1024u) { continue; }
            if (sp->palette == 16u) {
                pb = 7u;
                for (unsigned c = 0; c < 16; ++c) {
                    pal_obj_mem[7 * 16 + c] = picture.more_colours[8 * 16 + c];
                }
            }
        }
        bool packed = false;
        if (picture.sprite_tiles == &battle_sprite_tiles &&
            (obj_tile < BATTLE_COMMON_TILES || obj_tile >= FIGURE_TILES) &&
            (px == 8u || px == 16u)) {
            unsigned needed = px == 16u ? 4u : 1u;
            /* Packed quarters are already in GBA 1D order. One OBJ per
             * part leaves room for the party even with a 32-part boss. */
            if (battle_tile + needed > EFFECT_TILES ||
                !upload_battle_sprite(obj_tile, battle_tile, px)) { continue; }
            obj_tile = battle_tile;
            battle_tile += needed;
            packed = true;
        }
        if (snes_2d_sprites && !packed && px == 16u) {
            if (oam_slot + 4u > 128u) { continue; }
            /* SNES 16-tile-wide sprite sheets: [t, t+1, t+16, t+17]. */
            static const u16 k_off[4] = { 0u, 1u, 16u, 17u };
            for (u32 q = 0; q < 4u; q++) {
                s16 qx = (s16)(sp->x + (((q & 1u) ^ (sp->hflip ? 1u : 0u)) ? 8 : 0));
                s16 qy = (s16)(sp->y + ((((q >> 1) & 1u) ^ (sp->vflip ? 1u : 0u)) ? 8 : 0));
                oam_mem[oam_slot].attr0 = (u16)(((u16)qy & 0x00FFu) | ATTR0_SQUARE | ATTR0_4BPP);
                oam_mem[oam_slot].attr1 = (u16)(((u16)qx & 0x01FFu) | ATTR1_SIZE_8 | hf | vf);
                oam_mem[oam_slot].attr2 = (u16)(((obj_tile + k_off[q]) & 0x03FFu) |
                                                ATTR2_PRIO(prio) |
                                                ATTR2_PALBANK(pb));
                oam_slot++;
            }
            continue;
        }
        u16 size_attr = (px >= 32u) ? ATTR1_SIZE_32 : ((px >= 16u) ? ATTR1_SIZE_16 : ATTR1_SIZE_8);
        oam_mem[oam_slot].attr0 = (u16)(((u16)sp->y & 0x00FFu) | ATTR0_SQUARE | ATTR0_4BPP);
        oam_mem[oam_slot].attr1 = (u16)(((u16)sp->x & 0x01FFu) | size_attr | hf | vf);
        oam_mem[oam_slot].attr2 = (u16)((obj_tile & 0x03FFu) |
                                        ATTR2_PRIO(prio) |
                                        ATTR2_PALBANK(pb));
        oam_slot++;
    }
    for (u32 i = oam_slot; i < 128u; i++) {
        oam_mem[i].attr0 = ATTR0_HIDE;
    }
}

static u16 s_world_last_bx[2] = { 0xFFFFu, 0xFFFFu };
static u16 s_world_last_by[2] = { 0xFFFFu, 0xFFFFu };
static u8  s_world_last_num = 0xFFu;

u8 gba_world_number(void)
{
    return world_map.number;
}

void gba_world_stream_reset(void)
{
    s_world_last_bx[0] = 0xFFFFu;
    s_world_last_bx[1] = 0xFFFFu;
    s_world_last_by[0] = 0xFFFFu;
    s_world_last_by[1] = 0xFFFFu;
    s_world_last_num = 0xFFu;
}

void gba_world_reload_vram(void)
{
    if (world_records == NULL) { return; }
    const WorldRecord *record = &world_records[world_map.number];
    for (unsigned part = 0; part < WORLD_TILE_PARTS; part++) {
        if (record->tiles[part] != 0xFFu) {
            WorldPutBlock(&world_ground_tiles, WORLD_PART_TILES * part, &world_tile_blocks,
                          record->tiles[part], WORLD_PART_TILES);
        }
    }
    for (unsigned part = 0; part < WORLD_SPRITE_PARTS; part++) {
        if (record->sprites[part] != 0xFFu) {
            WorldPutBlock(&world_sprite_tiles, WORLD_PART_TILES * part, &world_sprite_blocks,
                          record->sprites[part], WORLD_PART_TILES);
        }
    }
    extern void WorldLoadParty(void);
    WorldLoadParty();
}

void gba_world_stream_layers(void)
{
    if (world_records == NULL || world_big_tiles == NULL) { return; }
    const WorldRecord *rec = &world_records[world_map.number];
    for (u32 layer = 0; layer < 2u; layer++) {
        u16 sx = (u16)picture.layer[layer].scroll_x;
        u16 sy = (u16)picture.layer[layer].scroll_y;
        u16 base_tx = (u16)(sx >> 3);
        u16 base_ty = (u16)(sy >> 3);
        if (world_map.number == s_world_last_num && base_tx == s_world_last_bx[layer] && base_ty == s_world_last_by[layer]) {
            continue;
        }
        s_world_last_bx[layer] = base_tx;
        s_world_last_by[layer] = base_ty;
        u32 sbb = (layer == 0u) ? 28u : 24u;
        const Cell (*bt)[4] = world_big_tiles[rec->big_tiles][layer];
        u16 ft = picture.layer[layer].first_tile;
        for (u32 dy = 0; dy < 22u; dy++) {
            u32 ty = (base_ty + dy) % WORLD_ROWS;
            u32 by = ty >> 1;
            u32 qy = ty & 1u;
            u32 vy = (base_ty + dy) & 63u;
            u32 sb_y = (vy >> 5) * 2u;
            u32 ly = (vy & 31u) * 32u;
            for (u32 dx = 0; dx < 32u; dx++) {
                u32 tx = (base_tx + dx) % WORLD_COLUMNS;
                u32 bx = tx >> 1;
                u32 qx = tx & 1u;
                u8 big = world_map.map[layer][by][bx];
                const Cell *c = &bt[big][qy * 2u + qx];
                u32 vx = (base_tx + dx) & 63u;
                se_mem[sbb + sb_y + (vx >> 5)][ly + (vx & 31u)] = gba_cell_se(c, ft);
            }
        }
    }
    s_world_last_num = world_map.number;
}

void picture_send(void)
{
    bool previous_race = race_active;
    unsigned scene = scene_number & SCENE_MASK;
    race_active = picture.sprite_tiles == &scene_sprite_tiles &&
                  (scene == SCENE_RACE || scene == SCENE_RACE_OTHER);
    if (race_active) {
        gba_video_set_brightness(picture.off ? 0u : picture.brightness);
        dma_cpy(pal_obj_mem, &picture.colours[128], 128, 3, DMA_CPY16);
        flush_sprites_oam(0, 0);
        gba_race_present(!previous_race);
        return;
    }
    bool fine_scene = picture.sprite_tiles == &scene_sprite_tiles &&
                      picture.layer[LAYER_1].tiles == &scene_fine_tiles;
    if (fine_scene) {
        REG_BG0CNT |= BG_8BPP;
        REG_DISPCNT &= ~(DCNT_BG1 | DCNT_BG2);
    } else {
        if (REG_BG0CNT & BG_8BPP) { REG_DISPCNT |= DCNT_BG1; }
        REG_BG0CNT &= ~BG_8BPP;
    }
    gba_video_set_brightness(picture.off ? 0u : picture.brightness);
    if (picture.layer[LAYER_1].tiles == NULL &&
        picture.layer[LAYER_2].tiles == NULL &&
        picture.sprite_tiles == NULL) {
        return;
    }
    bool has_bg_pal = false;
    for (u16 i = 16u; i < 128u; i++) {
        if (picture.colours[i] != 0u) { has_bg_pal = true; break; }
    }
    if (has_bg_pal && picture.sprite_tiles == &battle_sprite_tiles) {
        gba_video_set_bg_bank(picture.colours);
    } else if (has_bg_pal) {
        for (u16 i = 0; i < (fine_scene ? 256u : 128u); i++) {
            gba_video_set_bg_palette(i, picture.colours[i]);
        }
    }
    /* 16-bit copy avoids GBA DMA3 32-bit alignment truncation (picture.colours
     * can sit at 2 mod 4, which shifted every OBJ palette entry by +1!). */
    if (picture.sprite_tiles == &battle_sprite_tiles) {
        dma_cpy(pal_obj_mem, &picture.colours[128], 128, 3, DMA_CPY16);
    } else {
        for (u16 i = 0; i < 128u; i++) {
            pal_obj_mem[i] = picture.colours[128u + i];
        }
    }
    /* On MENU_SAVE, native code pre-draws the "Erase old save? Yes/No" box on
     * BG0 cols 22..29 rows 0..11 and hides it with an HDMA window mask until
     * menu_question_open is true. Clear that rect here while closed. */
    if (picture.sprite_tiles == &menu_sprite_tiles) {
        extern bool menu_question_open;
        for (unsigned i = 0; i < 128; ++i) { pal_obj_mem[128 + i] = picture.more_colours[i]; }
        if (menu_screen == 2u) {
            /* The native help window and header use the same scanlines
             * with different scroll values. Keep the header unobstructed. */
            for (unsigned i = 2 * 32; i < 4 * 32; ++i) { se_mem[22][i] = 0xF000u; }
        }
        if (menu_screen == 12u) {
            /* ShopCountOpen uses per-column scroll to show rows 55 and
             * 58. Present the item, quantity and sum above the list on GBA.
             * The old dialogue text on BG2 otherwise leaks into this area. */
            bool counting = menu_step == 4u || menu_step == 5u;
            for (unsigned x = 0; x < 30; ++x) {
                se_mem[22][2 * 32 + x] = se_mem[22][3 * 32 + x] = 0xF000u;
                if (x >= 14) {
                    se_mem[28][32 + x] = counting ? se_mem[30][23 * 32 + x] : 0xFFu;
                    se_mem[28][3 * 32 + x] = counting ? se_mem[30][26 * 32 + x] : 0xFFu;
                }
            }
        }
        if (menu_screen == 6u && !menu_question_open) {
            for (u32 r = 0u; r < 12u; r++) {
                for (u32 c = 22u; c < 30u; c++) {
                    se_mem[28u][r * 32u + c] = 0u;
                }
            }
        }
        /* Replace empty pal-0 tiles 992..1007 (0x3E0..0x3EF) on BG1 during
         * MENU_SAVE so occupied slots don't show black patches. */
        if (menu_screen == 6u) {
            for (u32 r = 0u; r < 20u; r++) {
                for (u32 c = 0u; c < 30u; c++) {
                    u16 e = se_mem[24u][r * 32u + c];
                    u16 tid = (u16)(e & 0x03FFu);
                    if (tid >= 992u && tid < 1008u && (e >> 12) == 0u) {
                        se_mem[24u][r * 32u + c] = (c >= 22u && c <= 25u && r >= 2u && r <= 12u)
                            ? se_mem[24u][r * 32u + 21u]
                            : 0u;
                    }
                }
            }
            /* Fill the empty 0x0000 era-box hole on BG2 (r=17..18, c=4..12)
             * with the surrounding blank tile 0x0100 instead of showing black. */
            for (u32 r = 16u; r < 20u; r++) {
                for (u32 c = 0u; c < 16u; c++) {
                    if (se_mem[22u][r * 32u + c] == 0u) {
                        se_mem[22u][r * 32u + c] = 0x0100u;
                    }
                }
            }
        }
    }
    if (picture.sprite_tiles == &battle_sprite_tiles) {
        /* Battle menus, damage digits and status marks own palettes 8 onward.
         * GBA exposes eight additional banks. Copy halfwords as for banks 0-7
         * because the native Picture palette storage may be only 2-byte aligned.
         */
        dma_cpy(&pal_obj_mem[128], picture.more_colours, 128, 3, DMA_CPY16);
        bool windows = battle_screen.layout != LAYOUT_LEAVING &&
                       battle_screen.layout != LAYOUT_NO_WINDOWS;
        if (windows) {
            /* The GBA has 20 visible tile rows. Fit the native six-row page
             * at either edge without changing Battle's commands or text. */
            u32 top = battle_screen.windows_low ? 14u : 0u;
            /* The panel reserves an empty column before HP (or the names
             * when gauges precede them). Remove that spacer to keep the
             * complete gauge and MP value inside the GBA's 30 columns. */
            bool panel = battle_menu.level == LEVEL_COMMANDS || battle_menu.put_aside;
            /* The first command window replaces columns 0..6 of the
             * enemy list, but English enemy names occupy columns 1..11.
             * The second window owns the tail when it is open. */
            bool hide_tail = battle_menu.level == LEVEL_COMMANDS && !battle_menu.put_aside &&
                             battle_menu.window_open[0] && !battle_menu.window_open[1];
            u32 spacer = battle_menu.gauges == GAUGES_WITH_NAMES ? 19u : 18u;
            /* Keep the current panel and divider intact until overwritten.
             * Clearing them during scanout leaves transparent horizontal gaps. */
            u32 clear_start = top ? 0u : 7u * 32u;
            dma_fill(&se_mem[22][clear_start], 256u, 13u * 32u, 3, DMA_FILL16);
            for (u32 y = 0; y < 6u; y++) {
                for (u32 x = 0; x < 30u; x++) {
                    u32 source = x + (panel && x >= spacer ? 1u : 0u);
                    se_mem[22][(top + y) * 32u + x] =
                        hide_tail && (source >= 7u && source <= KIND_NAME_LETTERS)
                        ? (u16)((14u << 12) | LETTER_BLANK) : s_battle_window_text[y][source];
                }
            }
            for (u32 bank = 0; bank < 2u; bank++) {
                for (u32 c = 0; c < 4u; c++) {
                    u16 col = picture.colours[(2u + bank) * 4u + c];
                    /* Give Battle windows the classic Chrono Trigger deep-blue backdrop
                     * instead of harsh pure black when the native slot is 0. */
                    if (c == 0u && col == 0u) {
                        col = RGB15(2, 3, 14);
                    }
                    gba_video_set_bg_palette((14u + bank) * 16u + c + 1u, col);
                }
            }
            /* Subtle white/blue divider bar separating the BG2 HUD from the arena
             * (tile 371 in CBB 2, clear of both font 0..255 and SBB 22 at 384). */
            {
                volatile u16 *dst = (volatile u16 *)&tile_mem[2][371u];
                u16 top_edge = (u16)(battle_screen.windows_low ? 0u : 1u);
                for (u32 r = 0u; r < 8u; r++) {
                    u16 pix = 0u;
                    if (top_edge) {
                        if (r == 0u || r == 1u) { pix = 0x4444u; }
                        else if (r == 2u) { pix = 0x1111u; }
                    } else {
                        if (r == 6u || r == 7u) { pix = 0x4444u; }
                        else if (r == 5u) { pix = 0x1111u; }
                    }
                    dst[r * 2u + 0u] = pix;
                    dst[r * 2u + 1u] = pix;
                }
                u32 edge_row = battle_screen.windows_low ? (top - 1u) : (top + 6u);
                for (u32 x = 0u; x < 30u; x++) {
                    se_mem[22][edge_row * 32u + x] = (u16)(371u | (15u << 12));
                }
            }
            REG_DISPCNT |= DCNT_BG2;
        } else {
            REG_DISPCNT &= ~DCNT_BG2;
        }
    }
    bool tank = picture.sprite_tiles == &battle_sprite_tiles &&
                battle_request.enemies[0].there && battle_request.enemies[0].kind == 0x93u;
    int view_y = battle_view_y(tank);
    /* Lucca stands at x=260 after the scripted entry. Allow a full
     * 16-pixel half-width for her pose and the targeting hand. */
    int view_x = tank ? 260 + 16 - GBA_SCREEN_WIDTH : 0;
    gba_video_set_scroll(0, picture.layer[LAYER_1].scroll_x + view_x, picture.layer[LAYER_1].scroll_y + view_y);
    if (fine_scene) {
        gba_video_set_scroll(0,
            picture.layer[LAYER_1].scroll_x + (SCREEN_WIDTH - GBA_SCREEN_WIDTH) / 2,
            picture.layer[LAYER_1].scroll_y + (SCREEN_LINES - GBA_SCREEN_HEIGHT) / 2);
    }
    /* The bridge sky repeats every 256 pixels independently of the
     * playable layer. Center it without exposing its wrapping edge. */
    int sky_x = tank ? (SCREEN_WIDTH - GBA_SCREEN_WIDTH) / 2 : view_x;
    gba_video_set_scroll(1, picture.layer[LAYER_2].scroll_x + sky_x, picture.layer[LAYER_2].scroll_y + view_y);
    if (is_pic_mode_active()) {
        gba_video_set_scroll(2, picture.layer[LAYER_3].scroll_x, picture.layer[LAYER_3].scroll_y);
        if (picture.sprite_tiles == &battle_sprite_tiles) { gba_video_set_scroll(2, 0, 0); }
    }
    if (picture.sprite_tiles == &menu_sprite_tiles && menu_screen == 2u) {
        /* Use the lower page directly. All three five-row member records
         * fit in the viewport without the original column shifts. */
        gba_video_set_scroll(0, 0, (item_targets() ? 31 * 8 : bag_scroll_pixels()) - 1);
    }
    flush_sprites_oam(view_x, view_y);
}

void picture_came_back(void) {}
void picture_draw(void) {}
void picture_black_off(void) { picture.off = false; }

s32 *picture_lines(nshvc_line_field field) { (void)field; return s_line_buf; }
void picture_lines_off(nshvc_line_field field) { (void)field; }
s32 *picture_lines_tall(nshvc_line_field field) { (void)field; return s_line_buf; }
void picture_lines_off_all(void) { memset(s_line_buf, 0, sizeof(s_line_buf)); }
void picture_middle(int left, int right) { (void)left; (void)right; }
s32 *picture_lines_beside(nshvc_line_field field) { return picture_lines(field); }
void picture_shift_lines(int a, int b, u8 c, int d, int e, bool f, s16 g) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; }
void picture_shifts_off(void) {}
WindowEdge *picture_window_edges(unsigned w) { return s_line_scratch.win_edges[w & 1u]; }
WindowRow  *picture_window_rows(unsigned w)  { return s_line_scratch.win_rows[w & 1u]; }
void picture_window_edges_off(unsigned w) { (void)w; }
void picture_line_set(LineSet s, unsigned l, u8 lay) { (void)s; (void)l; (void)lay; }
void picture_line_set_tall(LineSet s, int l, u8 lay) { (void)s; (void)l; (void)lay; }
void picture_line_set_beside(LineSet s, int l, u8 lay) { (void)s; (void)l; (void)lay; }
void picture_line_sets_off(LineSet s) { (void)s; }

void __real_BattleGfxShowScreen(void);

/* GBA draws the battle panel directly in BG2. The SNES per-line scroll,
 * window and colour tables are not consumed by picture_send. Retain the
 * native setup and teardown, map drift, fades and effect map selection. */
void __wrap_BattleGfxShowScreen(void)
{
    if (battle_screen.stage != STAGE_WHOLE) {
        __real_BattleGfxShowScreen();
        return;
    }
    FieldBattlePicture();
    picture.brightness = battle_look.brightness;
    picture.off = battle_look.brightness == 0;
    picture.layer[LAYER_3].tiles = screen_effect.layers_taken ? &effect_layer_tiles : &field_over_tiles;
    picture.layer[LAYER_3].map = screen_effect.layers_taken ? &effect_layer_map : &field_maps[LAYER_3];
    FieldCutShow();
}
