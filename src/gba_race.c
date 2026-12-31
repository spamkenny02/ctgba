/* The GBA reads the course directly from ROM. Keep the native scripts and
 * physics but omit the two 512x512 desktop planes and the wide panorama. */
#include "scene/scene_video.h"
#include "scene/race.h"
#include "data/scene_race_tables.h"
#include "gba_platform.h"
#include <tonc.h>

#define map_put(map, x, y, ...) ((void)sizeof((__VA_ARGS__)))
#define SceneMapPut(...) ((void)0)
#define tiles_write(set, first, data, count) do { \
    if ((set) == &scene_sprite_tiles) tiles_write(set, first, data, count); \
} while (0)
#include "scene/race_load.c"
#undef tiles_write
#undef SceneMapPut
#undef map_put

void SceneRaceShowScroll(void)
{
    race.rival_nearer = race.rival.side > race.player.side;
    RaceGaugeShow();
}

static void load_art(void)
{
    /* Ground, skyline and sky occupy one 8-bit character block pair.
     * Four city blocks cover two screens. */
    dma_cpy(tile_mem[0], race_land_tiles, 128 * 32, 3, DMA_CPY16);
    dma_cpy(&tile_mem[0][256], race_city_tiles, 128 * 32, 3, DMA_CPY16);
    for (unsigned i = 0; i < race_sky_tile_count && i < 256; ++i) {
        u16 *dst = (u16 *)&tile_mem[1][i * 2];
        const u8 *src = (const u8 *)&race_sky_tiles[i];
        for (unsigned j = 0; j < 32; ++j) {
            dst[j] = 0x6060 | src[2*j] | (src[2*j+1] << 8);
        }
    }
    /* Store all frames in 1D OBJ order above the native gauges. */
    for (unsigned n = 0; n < race_bike_tile_count; ++n) {
        unsigned tile = (n / 64) * 64 + (n % 16 / 4) * 16 + (n / 16 % 4) * 4 + n % 4;
        u16 *dst = (u16 *)&tile_mem[5][tile];
        const u8 *src = (const u8 *)&race_bike_tiles[n];
        for (unsigned j = 0; j < 16; ++j, src += 4) {
            dst[j] = src[0] | src[1] << 4 | src[2] << 8 | src[3] << 12;
        }
    }
}

static void bike(unsigned slot, const RaceBike *rider, unsigned frame, unsigned bank, int ahead)
{
    int x = 104 - (ahead > 99 ? 99 : ahead < -99 ? -99 : ahead);
    int y = 47 + (rider->side >> 8) * 9 / 16;
    oam_mem[slot].attr0 = (u16)y;
    oam_mem[slot].attr1 = ATTR1_SIZE_32 | x;
    oam_mem[slot].attr2 = (bank << 12) | (512 + frame * 16);
}

void gba_race_present(bool entering)
{
    if (entering) { load_art(); }
    REG_DISPCNT = DCNT_MODE0 | DCNT_BG0 | DCNT_OBJ | DCNT_OBJ_1D;
    REG_BG0CNT = BG_CBB(0) | BG_SBB(28) | BG_8BPP | BG_REG_32x32 | BG_PRIO(3);
    dma_cpy(pal_bg_mem, picture.colours, 256, 3, DMA_CPY16);
    unsigned distance = race.player.place / PLACE_PARTS;
    unsigned scroll = (0u - distance / 2) & 4095;
    gba_video_set_scroll(0, scroll & 7, 0);
    for (unsigned x = 0; x < 32; ++x) {
        unsigned city = (x - distance / 64) & 63;
        for (unsigned y = 0; y < 5; ++y) {
            se_mem[28][32*y+x] = 256 + race_sky[(y+2)*256 + city].tile;
        }
        for (unsigned y = 0; y < 2; ++y) {
            se_mem[28][32*(y+5)+x] = 128 + (city / 16)*32 + y*16 + city%16;
        }
        unsigned col = (x + scroll / 8 - 15) & 511;
        for (unsigned y = 7; y < 20; ++y) {
            se_mem[28][32*y+x] = race.line_lies && !col ? RACE_START_TILE :
                race_land[(y+17)*RACE_LAND_CELLS + col];
        }
    }
    int lead = race.step == RACE_RUNS ? (race.player.place - race.rival.place) / (2 * PLACE_PARTS) : race.kept_lead;
    bike(126 + race.rival_nearer, &race.player,
         race_player_pictures[(race.steers * 2 + race.phase) * 8], 0, lead);
    if (!race.rival_gone) {
        bike(127 - race.rival_nearer, &race.rival,
             race_rival_pictures[(race.phase ^ 1) * 8], 5, -lead);
    }
}
