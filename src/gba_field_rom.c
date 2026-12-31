/*
 * gba_field_rom.c: Zero-copy runtime loader for ALL 512 real Chrono Trigger maps
 * directly from ct_gamedata.bin in GBA ROM (0x08xxxxxx) into GBA VRAM.
 * Uses the exact FIRST = 0x100 sheet layout from native/ct tile_graphics_load.c.
 */
#include "gba_field_rom.h"
#include "gba_stream_window.h"
#include "field/field_map.h"
#include <string.h>
#include <tonc.h>

static u16 s_stream_place = 0xFFFFu;
/* The visible window touches at most 17 x 12 metatiles including the
 * streaming margin. Fold the 32-row VRAM ring in half and tag bit 4 of Y.
 * A collision forces a rewrite, never a false hit. */
static EWRAM_BSS u16 s_stream_tags[2][16][32];
static StreamWindow s_window[2];

static void forget_windows(void)
{
    memset(s_window, 0, sizeof(s_window));
}

/* All writers to field_map.tiles in the native field engine. After a
 * script edit, recheck both visible windows against the existing tags.
 * A map reload also resets the tags in gba_field_load_place. */
void __real_MapSetTile(unsigned layer, TileSpot tile, u16 number);
void __real_MapCopyBlock(const MapCopy *copy);
void __real_MapLayersLoad(void);
void __real_MapTreasuresPlane(void);

void __wrap_MapSetTile(unsigned layer, TileSpot tile, u16 number)
{
    __real_MapSetTile(layer, tile, number);
    forget_windows();
}

void __wrap_MapCopyBlock(const MapCopy *copy)
{
    __real_MapCopyBlock(copy);
    forget_windows();
}

void __wrap_MapLayersLoad(void)
{
    __real_MapLayersLoad();
    forget_windows();
}

void __wrap_MapTreasuresPlane(void)
{
    __real_MapTreasuresPlane();
    forget_windows();
}

static bool s_bg1_front = false;

bool gba_field_bg1_front(void)
{
    return s_bg1_front;
}

static inline u16 cell_to_gba_se(const Cell *c)
{
    return (u16)((c->tile & 0x03FFu) |
                 ((u16)(c->hflip & 1u) << 10) |
                 ((u16)(c->vflip & 1u) << 11) |
                 ((u16)(c->palette & 0x0Fu) << 12));
}

static void build_layer_64x64(u16 *out, u32 l_start, u32 lw, u32 lh, const MapTile *tset, u32 mt_count)
{
    memset(out, 0, 4096u * sizeof(u16));
    u32 mt_w = lw < 32u ? lw : 32u;
    u32 mt_h = lh < 32u ? lh : 32u;
    for (u32 my = 0; my < mt_h; my++) {
        for (u32 mx = 0; mx < mt_w; mx++) {
            u16 mt = layout_tiles[l_start + my * lw + mx] & 0x01FFu;
            if (mt >= mt_count) { continue; }
            const MapTile *tile = &tset[mt];
            u16 se[4] = {
                cell_to_gba_se(&tile->cells[0]),
                cell_to_gba_se(&tile->cells[1]),
                cell_to_gba_se(&tile->cells[2]),
                cell_to_gba_se(&tile->cells[3]),
            };
            for (u32 dy = 0; dy < 2u; dy++) {
                u32 ty = my * 2u + dy;
                u32 sb_y = ty >> 5;
                u32 ly = ty & 31u;
                for (u32 dx = 0; dx < 2u; dx++) {
                    u32 tx = mx * 2u + dx;
                    u32 sb_x = tx >> 5;
                    u32 lx = tx & 31u;
                    u32 sb = sb_y * 2u + sb_x;
                    out[sb * 1024u + ly * 32u + lx] = se[dy * 2u + dx];
                }
            }
        }
    }
}

bool gba_field_load_place(u16 place_id, GbaLoadedPlace *out)
{
    forget_windows();
    memset(s_stream_tags, 0xff, sizeof(s_stream_tags));
    s_stream_place = 0xFFFFu;
    if (place_id >= PLACES || place_records == NULL || place_layouts == NULL) {
        return false;
    }
    const PlaceRecord *rec = &place_records[place_id];
    if (rec->layout >= PLACE_LAYOUTS || rec->tile_set == PLACE_HAS_NONE) {
        return false;
    }
    const PlaceLayout *lay = &place_layouts[rec->layout];

    memset(out, 0, sizeof(*out));
    out->place_id = place_id;
    out->music_id = (rec->song == 0xFFu) ? 0xFFu : (u8)(rec->song & 0x7Fu);

    u32 lw = lay->sizes[0].columns;
    u32 lh = lay->sizes[0].rows;
    if (lw == 0u || lh == 0u) {
        return false;
    }
    out->mt_w = (u8)(lw < 32u ? lw : 32u);
    out->mt_h = (u8)(lh < 32u ? lh : 32u);
    out->width_px  = (u16)(lw * 16u);
    out->height_px = (u16)(lh * 16u);

    /* Convert 6 ground sheets (128 tiles each) directly to GBA 4bpp VRAM (16-bit writes) at FIRST = 0x100. */
    dma3_fill(&tile_mem[0][0], 0u, 32768u);
    const u8 *sheet_ids = ground_sheet_sets[rec->tile_set];
    for (u32 s = 0; s < 6u; s++) {
        u8 sid = sheet_ids[s];
        if (sid == PLACE_HAS_NONE || sid >= ground_sheets.count) {
            continue;
        }
        Bytes sh = block(&ground_sheets, sid);
        u32 n_tiles = sh.size / 64u;
        if (n_tiles > 128u) { n_tiles = 128u; }
        for (u32 t = 0; t < n_tiles; t++) {
            const u8 *src = sh.at + t * 64u;
            u16 *dst = (u16 *)&tile_mem[0][0x100u + s * 128u + t];
            for (u32 i = 0; i < 64u; i += 4u) {
                u16 p0 = (u16)((src[i + 0] & 0x0Fu) | ((src[i + 1] & 0x0Fu) << 4));
                u16 p1 = (u16)((src[i + 2] & 0x0Fu) | ((src[i + 3] & 0x0Fu) << 4));
                dst[i >> 2] = (u16)(p0 | (p1 << 8));
            }
        }
    }

    /* Build BG1 and BG2 64x64 GBA tilemaps straight into VRAM (16-bit writes). */
    Bytes tset_b = block(&place_tile_sets, rec->tile_set);
    const MapTile *tset = (const MapTile *)tset_b.at;
    u32 mt_count = tset_b.size / sizeof(MapTile);
    build_layer_64x64((u16 *)se_mem[28], lay->tiles[0], lw, lh, tset, mt_count);
    u32 lw2 = lay->sizes[1].columns ? lay->sizes[1].columns : lw;
    u32 lh2 = lay->sizes[1].rows    ? lay->sizes[1].rows    : lh;
    build_layer_64x64((u16 *)se_mem[24], lay->tiles[1], lw2, lh2, tset, mt_count);

    /* Match SNES Mode 1 layer priority on GBA (which lacks per-tile priority):
     * put BG1 (L2) in front of BG0 (L1) when L2 wins more overlapping cells. */
    u32 l2_over_l1 = 0u, l1_over_l2 = 0u;
    u32 cw = lw < lw2 ? lw : lw2;
    u32 ch = lh < lh2 ? lh : lh2;
    for (u32 y = 0; y < ch; y++) {
        for (u32 x = 0; x < cw; x++) {
            u16 mt0 = layout_tiles[lay->tiles[0] + y * lw + x] & 0x01FFu;
            u16 mt1 = layout_tiles[lay->tiles[1] + y * lw2 + x] & 0x01FFu;
            if (mt0 == 0u || mt1 == 0u || mt0 >= mt_count || mt1 >= mt_count) { continue; }
            u8 p0 = tset[mt0].cells[0].priority;
            u8 p1 = tset[mt1].cells[0].priority;
            if (p1 > p0) { l2_over_l1++; }
            else if (p0 > p1) { l1_over_l2++; }
        }
    }
    s_bg1_front = (l2_over_l1 > l1_over_l2);

    /* Palette banks 1..7 (colours 1..15 in each bank). */
    if (rec->colours != PLACE_HAS_NONE) {
        for (u32 p = 0; p < PLACE_PALETTES; p++) {
            for (u32 c = 0; c < PLACE_PALETTE_COLOURS; c++) {
                out->palette[(p + 1u) * 16u + (c + 1u)] = place_colours[rec->colours][p][c];
            }
        }
    }

    /* Collision mask (0 = walkable, 1 = blocked). */
    memset(out->collision, 1, sizeof(out->collision));
    for (u32 my = 0; my < out->mt_h; my++) {
        for (u32 mx = 0; mx < out->mt_w; mx++) {
            u16 gk = layout_ground[lay->ground + my * lw + mx];
            const MapGround *mg = &ground_kinds[gk];
            bool walk = (mg->levels[0].height != HEIGHT_CLOSED) || (mg->levels[1].height != HEIGHT_CLOSED);
            out->collision[my * 32u + mx] = walk ? 0u : 1u;
        }
    }

    /* Copy real exits and chests straight from ct_gamedata.bin! */
    Bytes ex_b = block(&place_exits, place_id);
    u32 ex_n = ex_b.size / sizeof(PlaceExit);
    if (ex_n > GBA_FIELD_MAX_EXITS) { ex_n = GBA_FIELD_MAX_EXITS; }
    if (ex_n > 0u) {
        memcpy(out->exits, ex_b.at, ex_n * sizeof(PlaceExit));
    }
    out->exit_count = (u8)ex_n;

    Bytes ch_b = block(&place_chests, place_id);
    u32 ch_n = ch_b.size / sizeof(PlaceChest);
    if (ch_n > GBA_FIELD_MAX_CHESTS) { ch_n = GBA_FIELD_MAX_CHESTS; }
    if (ch_n > 0u) {
        memcpy(out->chests, ch_b.at, ch_n * sizeof(PlaceChest));
    }
    out->chest_count = (u8)ch_n;

    return true;
}

void gba_field_stream_layers(u16 place_id, s16 camera_x, s16 camera_y)
{
    if (place_id >= PLACES) { return; }
    /* The initial 512x512 sheet already covers small maps within view.
     * Always stream maps larger than 512x512 (or once their edge is crossed). */
    bool fits_512 = field_map.layers[0].columns <= 32u && field_map.layers[0].rows <= 32u &&
                    field_map.layers[1].columns <= 32u && field_map.layers[1].rows <= 32u;
    if (fits_512 && camera_x <= 512 - GBA_SCREEN_WIDTH && camera_y <= 512 - GBA_SCREEN_HEIGHT &&
        s_stream_place != place_id) { return; }
    s_stream_place = place_id;
    const PlaceRecord *record = &place_records[place_id];
    if (record->tile_set == PLACE_HAS_NONE) { return; }
    Bytes bytes = block(&place_tile_sets, record->tile_set);
    const MapTile *tiles = (const MapTile *)(const void *)bytes.at;
    for (u32 layer = 0; layer < 2u; layer++) {
        const MapLayer *native = &field_map.layers[layer];
        if (!native->columns || !native->rows) { continue; }
        s32 sx = camera_x + MapLayerX(native) - MapLayerX(&field_map.layers[0]);
        s32 sy = camera_y + MapLayerY(native) - MapLayerY(&field_map.layers[0]);
        gba_video_set_scroll(layer, (s16)sx, (s16)sy);
        StreamWindow now = stream_window(sx, sy);
        StreamWindow old = s_window[layer];
        if (now.left == old.left && now.top == old.top &&
            now.right == old.right && now.bottom == old.bottom) { continue; }
        s_window[layer] = now;
        for (int row = now.top; row < now.bottom; ++row) {
            int begin = now.left, end = now.right;
            stream_strip(old, row, &begin, &end);
            if (begin >= end) { continue; }
            u32 y = (u32)row;
            u32 my = y & native->row_mask;
            if (my >= native->rows) { my %= native->rows; }
            u16 *tags = s_stream_tags[layer][y & 15u];
            u32 base = (layer == 0u ? 28u : 24u) + ((y >> 3) & 2u);
            for (int column = begin; column < end; ++column) {
                u32 x = (u32)column;
                u32 mx = x & native->column_mask;
                if (mx >= native->columns) { mx %= native->columns; }
                u32 tile = field_map.tiles[layer][my][mx] & 0x1FFu;
                u16 tag = (u16)(tile | ((y & 16u) << 5));
                if (tags[x & 31u] == tag || (tile + 1u) * sizeof(MapTile) > bytes.size) {
                    continue;
                }
                tags[x & 31u] = tag;
                const Cell *cells = tiles[tile].cells;
                u16 *out = &se_mem[base + ((x >> 4) & 1u)][(y & 15u) * 64u + (x & 15u) * 2u];
                out[0] = cell_to_gba_se(&cells[0]);
                out[1] = cell_to_gba_se(&cells[1]);
                out[32] = cell_to_gba_se(&cells[2]);
                out[33] = cell_to_gba_se(&cells[3]);
            }
        }
    }
}
