/* gba_save.h: Real GBA SRAM persistence (0x0E000000, 8-bit bus). */
#ifndef CT_GBA_SAVE_H
#define CT_GBA_SAVE_H

#include "gba_platform.h"

/* Chapter 1 story progression flags (persisted in SRAM). */
#define STORY_WOKE_BY_MOM   (1u << 0)
#define STORY_CHEST_HOUSE   (1u << 1)
#define STORY_MET_MARLE     (1u << 2)
#define STORY_MET_LUCCA     (1u << 3)
#define STORY_PORTAL_600    (1u << 4)
#define STORY_BOSS_DONE     (1u << 5)

typedef struct GbaSaveData {
    u32 magic;          /* "CTGB" */
    u16 version;
    u16 checksum;
    u8  place_slot;
    u8  era_slot;
    u8  song_id;
    u8  level;
    u8  story_flags;
    u8  tonics;
    u16 pad;
    s16 px, py;
    s16 hp, hp_max;
    s16 mp, mp_max;
    u32 xp;
    u32 gold;
} GbaSaveData;

bool gba_save_exists(void);
bool gba_save_load(GbaSaveData *out);
void gba_save_write(const GbaSaveData *data);
void gba_save_init_new(GbaSaveData *out);

#endif /* CT_GBA_SAVE_H */
