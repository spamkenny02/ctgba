/* Keep the native table allocator and row layout in this translation unit.
 * Only replace the per-line backup used by the battle effect scripts. */
#include "gba_battle_lines.h"
#include <string.h>
#define window_rows_note native_window_rows_note
#include "btlgfx/btlgfx_screen_state.c"
#undef window_rows_note

void window_rows_note(void)
{
    LineTables *all = tables();
    unsigned first = line_index(battle_first_line());
    unsigned last = line_index(battle_last_line());
    /* Out-of-range rows alias the nearest edge. Copy each edge only once. */
    if (last < first) { return; }
    for (unsigned w = 0; w < 2; ++w) {
        memcpy(&all->before[w][first], &all->rows[w][first],
               (last - first + 1u) * sizeof(WindowRow));
    }
}
