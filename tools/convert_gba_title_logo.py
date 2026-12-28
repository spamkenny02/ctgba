"""convert_gba_title_logo.py: Extract the real Chrono Trigger SNES title screen
sprites (SPRITES=0x48), exact UPPER_HALF / LOWER_HALF (+0x40) / LINE parts,
and the 5 animated letter groups (H, R, O, N, O) with exact SNES slide goals
and speeds from native/ct/src/scene/title_screen.c.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CT_CONVERT_ROOT = os.path.normpath(os.path.join(HERE, '..', '..', 'ct', 'tools'))
sys.path.insert(0, CT_CONVERT_ROOT)

from convert.cartridge import Cartridge
from convert.scene_program import Program, dots, words, whole

SPRITES, COLOURS = 0x48, 0x51
UPPER_HALF, LOWER_HALF, LINE = 0x603F, 0x60BC, 0x61B4
GROUPS, GROUP_SPEEDS = 0x5D5D, 0x5D67


def dots_to_gba_4bpp(d):
    out = bytearray(len(d) // 2)
    for i in range(0, len(d), 2):
        out[i // 2] = (d[i] & 0x0F) | ((d[i + 1] & 0x0F) << 4)
    return bytes(out)


def fmt_u8(data, cols=16):
    return '\n'.join('    ' + ', '.join(f'0x{b:02X}' for b in data[i:i + cols]) + ','
                     for i in range(0, len(data), cols))


def main():
    rom = Cartridge('us')
    prog = Program(rom)

    spr_gba = dots_to_gba_4bpp(dots(prog.piece(SPRITES), 4))
    pal_words = list(words(whole(prog.piece(COLOURS), 2)))
    # SNES CGRAM sprite palettes are indices 128..255 (128 colors).
    obj_pal = pal_words[128:256]
    while len(obj_pal) < 128:
        obj_pal.append(0)

    def pack_parts(raw_list, dy=0):
        out = []
        for p in raw_list:
            x, y, tile, pal, _prio, hflip, vflip, _large, _ = p
            out.append((x, y + dy, tile, (pal & 7) | ((hflip & 1) << 4) | ((vflip & 1) << 5)))
        return out

    upper = pack_parts(prog.parts(UPPER_HALF, 's8', 's8'), 0)
    lower = pack_parts(prog.parts(LOWER_HALF, 's8', 's8'), 64)  # exact +0x40 from title_screen.c!
    emblem = upper + lower
    line = pack_parts(prog.parts(LINE, 's8', 's8'), 0)

    group_ptrs = prog.u16(GROUPS, 5)
    group_speeds = list(prog.u16(GROUP_SPEEDS, 5))
    groups = [pack_parts(prog.parts(prog.own(gp), 's8', 's8'), 0) for gp in group_ptrs]
    group_starts = []
    group_counts = []
    group_flat = []
    for g in groups:
        group_starts.append(len(group_flat))
        group_counts.append(len(g))
        group_flat.extend(g)

    out_dir = os.path.normpath(os.path.join(HERE, '..', 'src'))

    def fmt_parts(lst):
        return '\n'.join(f'    {{ {x:4d}, {y:4d}, {t:3d}u, 0x{f:02X}u }},' for x, y, t, f in lst)

    hdr = f"""/* Generated locally by tools/convert_gba_title_logo.py from Chrono Trigger (USA).sfc. */
#ifndef CT_GBA_TITLE_LOGO_H
#define CT_GBA_TITLE_LOGO_H

#include "gba_platform.h"

#define TITLE_MUSIC_ID          0x30u   /* Real Chrono Trigger title theme (48) */
#define TITLE_LOGO_TILES_BYTES  {len(spr_gba)}u
#define TITLE_LOGO_PAL_COUNT    {len(obj_pal)}u
#define TITLE_EMBLEM_COUNT      {len(emblem)}u
#define TITLE_LINE_COUNT        {len(line)}u
#define TITLE_GROUP_COUNT       5u
#define TITLE_GROUP_FLAT_COUNT  {len(group_flat)}u

typedef struct TitleLogoPart {{
    s8 x, y;
    u8 tile, flags; /* flags: pal(0..2) | hflip(4) | vflip(5) */
}} TitleLogoPart;

extern const u8  title_logo_tiles_4bpp[{len(spr_gba)}];
extern const u16 title_logo_pal_bgr15[{len(obj_pal)}];
extern const TitleLogoPart title_emblem_parts[{len(emblem)}];
extern const TitleLogoPart title_line_parts[{len(line)}];
extern const TitleLogoPart title_group_parts[{len(group_flat)}];
extern const u8  title_group_starts[5];
extern const u8  title_group_counts[5];
extern const u16 gba_title_group_speeds[5];

#endif
"""
    pal_lines = '\n'.join('    ' + ', '.join(f'0x{v:04X}' for v in obj_pal[i:i + 8]) + ','
                          for i in range(0, len(obj_pal), 8))
    src = f"""/* Generated locally by tools/convert_gba_title_logo.py from Chrono Trigger (USA).sfc. */
#include "title_logo.h"

__attribute__((aligned(4)))
const u8 title_logo_tiles_4bpp[{len(spr_gba)}] = {{
{fmt_u8(spr_gba)}
}};

__attribute__((aligned(4)))
const u16 title_logo_pal_bgr15[{len(obj_pal)}] = {{
{pal_lines}
}};

const TitleLogoPart title_emblem_parts[{len(emblem)}] = {{
{fmt_parts(emblem)}
}};

const TitleLogoPart title_line_parts[{len(line)}] = {{
{fmt_parts(line)}
}};

const TitleLogoPart title_group_parts[{len(group_flat)}] = {{
{fmt_parts(group_flat)}
}};

const u8 title_group_starts[5] = {{ {', '.join(str(x) for x in group_starts)} }};
const u8 title_group_counts[5] = {{ {', '.join(str(x) for x in group_counts)} }};
const u16 gba_title_group_speeds[5] = {{ {', '.join(str(x) for x in group_speeds)} }};
"""
    open(os.path.join(out_dir, 'title_logo.h'), 'w').write(hdr)
    open(os.path.join(out_dir, 'title_logo.c'), 'w').write(src)
    print(f'Wrote title_logo.c/.h: {len(spr_gba)} B tiles, emblem={len(emblem)}, line={len(line)}, groups={group_counts}, speeds={group_speeds}')


if __name__ == '__main__':
    main()
