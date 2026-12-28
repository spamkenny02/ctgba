/*
 * gba_map_load_guard.h: Included only when compiling native/ct/src/world/map_load.c
 * for GBA (zero edits to native/ct/).
 *
 * GBA is 240x160 (narrower than SNES 256px), so widescreen world_long_layer_3_map
 * (48 KB) and world_wide_clouds_map (72 KB) are never used.  Without this guard,
 * WorldLoadLongLayer3() and load_wide_clouds() memcpy 48-72 KB into gba_picture.c's
 * 384-byte s_scratch_cells[64] buffer, corrupting EWRAM.
 *
 * All legitimate memcpy() calls in map_load.c (exits <= 640 B, colours <= 512 B)
 * are well under 1024 bytes.
 */
#ifndef GBA_MAP_LOAD_GUARD_H
#define GBA_MAP_LOAD_GUARD_H

#include <stddef.h>
#include <string.h>

static inline void *gba_map_load_memcpy(void *dst, const void *src, size_t n)
{
    if (n > 1024u) {
        return dst;
    }
    return memcpy(dst, src, n);
}

#define memcpy(dst, src, n) gba_map_load_memcpy((dst), (src), (n))

#endif /* GBA_MAP_LOAD_GUARD_H */
