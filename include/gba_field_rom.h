/* gba_field_rom.h: Runtime loader for ALL 512 Chrono Trigger maps directly
 * from the zero-copy ct_gamedata.bin ROM pack (native/ct field_places_tables).
 */
#ifndef CT_GBA_FIELD_ROM_H
#define CT_GBA_FIELD_ROM_H

#include "gba_platform.h"
#include "data/field_places_tables.h"

#define GBA_FIELD_MAX_EXITS  16u
#define GBA_FIELD_MAX_CHESTS  8u

typedef struct GbaLoadedPlace {
    u16 place_id;
    u8  music_id;
    u8  exit_count;
    u8  chest_count;
    u16 width_px;
    u16 height_px;
    u8  mt_w, mt_h;         /* metatiles (16x16), clamped to 32x32 */
    PlaceExit  exits[GBA_FIELD_MAX_EXITS];
    PlaceChest chests[GBA_FIELD_MAX_CHESTS];
    u8  collision[32u * 32u]; /* 0 = walkable, 1 = blocked */
    u16 palette[240];
} GbaLoadedPlace;

/* Loads any of the 512 Chrono Trigger places directly into GBA VRAM (BG0/BG1). */
bool gba_field_load_place(u16 place_id, GbaLoadedPlace *out);
/* Stream the visible native Field state through the hardware 64x64 tile ring. */
void gba_field_stream_layers(u16 place_id, s16 camera_x, s16 camera_y);
/* True when the loaded place has more SNES L2-over-L1 priority cells than L1-over-L2. */
bool gba_field_bg1_front(void);

#endif /* CT_GBA_FIELD_ROM_H */
