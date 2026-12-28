/*
 * gba_data_pack.c: Zero-copy implementation of native/ct/src/data/data.h
 * reading straight from the GBA ROM cartridge (0x08xxxxxx). Zero RAM copy!
 */
#include "data/data.h"
#include "data/field_sides_tables.h"
#include "gba_data_pack.h"
#include <string.h>

static u32 s_hint;
/* The native index is u16, including for places 256..511. Keep the
 * narrow-screen sentinel table in ROM instead of spending IWRAM on it. */
static const u16 s_no_sides[PLACES] = {
    [0 ... PLACES - 1] = PLACE_HAS_NO_SIDES
};

static const GbaDataEntry *find_entry(const char *name)
{
    for (u32 step = 0; step < gba_datapack_entry_count; step++) {
        u32 i = s_hint + step;
        if (i >= gba_datapack_entry_count) {
            i -= gba_datapack_entry_count;
        }
        if (strcmp(gba_datapack_entries[i].name, name) == 0) {
            s_hint = i + 1u;
            if (s_hint >= gba_datapack_entry_count) {
                s_hint = 0u;
            }
            return &gba_datapack_entries[i];
        }
    }
    return NULL;
}

void data_load(bool in_japanese)
{
    (void)in_japanese;
    /* Bind the 32 packed modules directly to GBA ROM pointers. */
    data_bind_field_places();
    data_bind_field_scripts();
    data_bind_field_figures();
    data_bind_field_numbers();
    data_bind_field_moving();
    data_bind_field_screen();
    data_bind_world_map();
    data_bind_world_figures();
    data_bind_world_script();
    data_bind_world_dial();
    data_bind_menu_lists();
    data_bind_menu_pictures();
    data_bind_menu_screens();
    data_bind_text();
    data_bind_items();
    data_bind_battle_enemies();
    data_bind_battle_attacks();
    data_bind_battle_party();
    data_bind_btlgfx_actions();
    data_bind_btlgfx_effects();
    data_bind_btlgfx_figures();
    data_bind_btlgfx_scene();
    data_bind_btlgfx_windows();
    data_bind_scene_core();
    data_bind_scene_craft();
    data_bind_scene_flight();
    data_bind_scene_future();
    data_bind_scene_race();
    data_bind_scene_staff();
    data_bind_scene_title();
    data_bind_scene_turning();
    data_bind_scene_whirl();

    /* No widescreen side borders on the 240x160 display. */
    side_set_of_place = s_no_sides;
}

void data_language(bool in_japanese)
{
    (void)in_japanese;
}

u32 data_size(void)
{
    return gba_datapack_size;
}

const u8 *data_at(u32 place)
{
    return _bin_ct_gamedata + place;
}

bool data_holds(const u8 *at, u32 *place)
{
    if (at >= _bin_ct_gamedata && at <= _bin_ct_gamedata + gba_datapack_size) {
        if (place != NULL) {
            *place = (u32)(at - _bin_ct_gamedata);
        }
        return true;
    }
    return false;
}

u32 data_print(void)
{
    return 0x43544742u ^ gba_datapack_size;
}

const void *data_section(const char *name, size_t size, u32 count, u32 *found)
{
    const GbaDataEntry *e = find_entry(name);
    if (e == NULL || e->is_blocks != 0u) {
        return NULL;
    }
    if (e->elem_size != size) {
        return NULL;
    }
    if (count != 0u && e->count != count) {
        return NULL;
    }
    if (found != NULL) {
        *found = e->count;
    }
    return _bin_ct_gamedata + e->data_off;
}

BlockSet data_blocks(const char *name, u32 count)
{
    BlockSet out = { NULL, NULL, 0u };
    /* GBA is 240x160 (narrower than SNES 256px): skip widescreen 256x32
     * world_long_layer_3_maps so WorldLoadLongLayer3() never overflows
     * gba_picture.c's 384-byte s_scratch_cells[64] buffer by 48 KB. */
    if (name != NULL && strcmp(name, "world_long_layer_3_maps") == 0) {
        return out;
    }
    const GbaDataEntry *e = find_entry(name);
    if (e == NULL || e->is_blocks == 0u) {
        return out;
    }
    if (count != 0u && e->count != count) {
        return out;
    }
    out.starts = (const u32 *)(_bin_ct_gamedata + e->starts_off);
    out.bytes  = _bin_ct_gamedata + e->data_off;
    out.count  = e->count;
    return out;
}

const void *data_section_of(bool japanese, const char *name, size_t size, u32 count)
{
    (void)japanese;
    return data_section(name, size, count, NULL);
}
