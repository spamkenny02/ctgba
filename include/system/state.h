/*
 * system/state.h (GBA override): Replaces native/ct/src/system/state.h when
 * compiling native/ct sources for Game Boy Advance.
 * Shadows the desktop header via -Iinclude before -I../ct/src.
 */
#ifndef CT_STATE_H
#define CT_STATE_H

#include "gba_platform.h"

#define STATE_RUNS_AHEAD 0

/* No 64-bit pointer serialization or run-ahead ELF sections on GBA. */
#define STATE_LINK(variable)            _Static_assert(1, "no state link on GBA")
#define STATE_LINKS(array, member)      _Static_assert(1, "no state link on GBA")

static inline void state_start(void)
{
    gba_state_init();
}

static inline void state_room(void *pointer, size_t bytes)
{
    void **slot = (void **)pointer;
    *slot = gba_state_alloc(bytes);
}

static inline void state_update_ends(void) {}

#endif /* CT_STATE_H */
