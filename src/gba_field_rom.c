/*
 * gba_field_rom.c: Zero-copy runtime loader for ALL 512 real Chrono Trigger maps
 * directly from ct_gamedata.bin in GBA ROM (0x08xxxxxx) into GBA VRAM.
 * Uses the exact FIRST = 0x100 sheet layout from native/ct tile_graphics_load.c.
 */
#include "gba_field_rom.h"
#include <string.h>
#include <tonc.h>

static inline u16 cell_to_gba_se(const Cell *c)
{
    return (u16)((c->tile & 0x03FFu) |
                 ((u16)(c->hflip & 1u) << 10) |
                 ((u16)(c->vflip & 1u) << 11) |
                 ((u16)(c->palette & 0x0Fu) << 12));
}

static void build_layer_64x64(u16 *out, u32 l_start, u32 lw, u32 lh, const MapTile *tset)
{
    memset(out, 0, 4096u * sizeof(u16));
    u32 mt_w = lw < 32u ? lw : 32u;
    u32 mt_h = lh < 32u ? lh : 32u;
    for (u32 my = 0; my < mt_h; my++) {
        for (u32 mx = 0; mx < mt_w; mx++) {
            u16 mt = layout_tiles[l_start + my * lw + mx] & 0x01FFu;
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
    out->width_px  = (u16)(out->mt_w * 16u);
    out->height_px = (u16)(out->mt_h * 16u);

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
    build_layer_64x64((u16 *)se_mem[28], lay->tiles[0], lw, lh, tset);
    u32 lw2 = lay->sizes[1].columns ? lay->sizes[1].columns : lw;
    u32 lh2 = lay->sizes[1].rows    ? lay->sizes[1].rows    : lh;
    build_layer_64x64((u16 *)se_mem[24], lay->tiles[1], lw2, lh2, tset);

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
