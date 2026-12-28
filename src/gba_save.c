/*
 * gba_save.c: Real GBA SRAM save/load (byte-by-byte, 0x0E000000, 8-bit bus).
 * Never uses 16/32-bit accesses on SRAM (hardware requires 8-bit reads/writes).
 */
#include "gba_save.h"

#define SAVE_MAGIC   0x42475443u  /* "CTGB" little-endian */
#define SAVE_VERSION 2u

static u16 calc_checksum(const GbaSaveData *d)
{
    const u8 *bytes = (const u8 *)d;
    u16 sum = 0x5A3Cu;
    for (u32 i = 0; i < sizeof(GbaSaveData); i++) {
        if (i >= 6u && i < 8u) {
            continue; /* skip checksum field itself */
        }
        sum = (u16)(sum + bytes[i] + (i & 7u));
    }
    return sum;
}

void gba_save_init_new(GbaSaveData *out)
{
    out->magic      = SAVE_MAGIC;
    out->version    = SAVE_VERSION;
    out->checksum   = 0;
    out->place_slot = 0;
    out->era_slot   = 0;
    out->song_id    = 1;
    out->level      = 1;
    out->story_flags = 0;
    out->tonics     = 2;
    out->pad        = 0;
    out->px         = 200;
    out->py         = 200;
    out->hp         = 70;
    out->hp_max     = 70;
    out->mp         = 8;
    out->mp_max     = 8;
    out->xp         = 0;
    out->gold       = 200;
    out->checksum   = calc_checksum(out);
}

void gba_save_write(const GbaSaveData *data)
{
    GbaSaveData copy = *data;
    copy.magic    = SAVE_MAGIC;
    copy.version  = SAVE_VERSION;
    copy.checksum = calc_checksum(&copy);

    const u8 *src = (const u8 *)&copy;
    volatile u8 *dst = GBA_SRAM_BASE;
    for (u32 i = 0; i < sizeof(GbaSaveData); i++) {
        dst[i] = src[i];
    }
}

bool gba_save_load(GbaSaveData *out)
{
    GbaSaveData tmp;
    u8 *dst = (u8 *)&tmp;
    volatile const u8 *src = GBA_SRAM_BASE;
    for (u32 i = 0; i < sizeof(GbaSaveData); i++) {
        dst[i] = src[i];
    }
    if (tmp.magic != SAVE_MAGIC || tmp.version != SAVE_VERSION) {
        return false;
    }
    if (tmp.checksum != calc_checksum(&tmp)) {
        return false;
    }
    *out = tmp;
    return true;
}

bool gba_save_exists(void)
{
    GbaSaveData tmp;
    return gba_save_load(&tmp);
}
