/*
 * gba_state.c: Lightweight static EWRAM arena replacing native/ct/src/system/state.c.
 * No 32 MB allocation, no run-ahead snapshots, no 64-bit pointer serialization.
 */
#include "gba_platform.h"
#include <string.h>

/* Reserved EWRAM arena for active state allocations (assets stream XIP from ROM). */
/* 24 KB arena: btlgfx_screen_state uses 15,232 B peak, leaving >9 KB headroom. */
#define GBA_ARENA_BYTES (24u * 1024u)

__attribute__((section(".ewram"), aligned(4)))
static u8 s_ewram_arena[GBA_ARENA_BYTES];
static size_t s_arena_used;

extern u8 __ewram_bss_start[];
extern u8 __ewram_bss_end[];

void gba_state_init(void)
{
    memset(s_ewram_arena, 0, sizeof(s_ewram_arena));
    memset(__ewram_bss_start, 0, (size_t)(__ewram_bss_end - __ewram_bss_start));
    s_arena_used = 0;
}

void *gba_state_alloc(size_t bytes)
{
    size_t aligned = (bytes + 3u) & ~3u;
    if (s_arena_used + aligned > GBA_ARENA_BYTES) {
        return NULL;
    }
    void *ptr = &s_ewram_arena[s_arena_used];
    s_arena_used += aligned;
    return ptr;
}

size_t gba_state_used(void)
{
    return s_arena_used;
}
