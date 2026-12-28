/* Generated locally by tools/convert_gba_title_logo.py from Chrono Trigger (USA).sfc. */
#ifndef CT_GBA_TITLE_LOGO_H
#define CT_GBA_TITLE_LOGO_H

#include "gba_platform.h"

#define TITLE_MUSIC_ID          0x30u   /* Real Chrono Trigger title theme (48) */
#define TITLE_LOGO_TILES_BYTES  5632u
#define TITLE_LOGO_PAL_COUNT    128u
#define TITLE_EMBLEM_COUNT      44u
#define TITLE_LINE_COUNT        9u
#define TITLE_GROUP_COUNT       5u
#define TITLE_GROUP_FLAT_COUNT  36u

typedef struct TitleLogoPart {
    s8 x, y;
    u8 tile, flags; /* flags: pal(0..2) | hflip(4) | vflip(5) */
} TitleLogoPart;

extern const u8  title_logo_tiles_4bpp[5632];
extern const u16 title_logo_pal_bgr15[128];
extern const TitleLogoPart title_emblem_parts[44];
extern const TitleLogoPart title_line_parts[9];
extern const TitleLogoPart title_group_parts[36];
extern const u8  title_group_starts[5];
extern const u8  title_group_counts[5];
extern const u16 gba_title_group_speeds[5];

#endif
