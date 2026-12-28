/* gba_data_pack.h: Zero-copy GBA ROM data pack lookup matching native/ct data.h. */
#ifndef CT_GBA_DATA_PACK_H
#define CT_GBA_DATA_PACK_H

#include "system/types.h"

typedef struct GbaDataEntry {
    const char *name;
    u8  is_blocks;
    u32 count;
    u32 elem_size;
    u32 data_off;
    u32 starts_off;
} GbaDataEntry;

extern const u8 _bin_ct_gamedata[];
extern const u32 gba_datapack_size;
extern const u32 gba_datapack_entry_count;
extern const GbaDataEntry gba_datapack_entries[];

#endif /* CT_GBA_DATA_PACK_H */
