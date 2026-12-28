"""convert_gba.py: Extract Chrono Trigger (USA) title screen assets into GBA-native
4bpp tiles, 16-bit tilemaps, and 15-bit BGR palettes in src/title_assets.c/.h.

No copyrighted data is committed in git; this runs locally against the user's ROM.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CT_CONVERT_ROOT = os.path.normpath(os.path.join(HERE, '..', '..', 'ct', 'tools'))
sys.path.insert(0, CT_CONVERT_ROOT)

from convert.cartridge import Cartridge
from convert.pictures import tiles as snes_tiles_to_dots
from convert.scene_program import Program

# Piece offsets in table 0xFE0000 (from native/ct/tools/convert/scene_title.py)
PICTURE, PENDULUM, WORD, COLOURS = 0x45, 0x4B, 0x4E, 0x51


def dots_to_gba_4bpp(dots_bytes):
    """Convert 1-byte-per-dot tiles (64 B/tile) into GBA 4bpp (32 B/tile, lo nibble left)."""
    if len(dots_bytes) % 64 != 0:
        raise ValueError(f'Tile bytes not multiple of 64: {len(dots_bytes)}')
    out = bytearray(len(dots_bytes) // 2)
    for i in range(0, len(dots_bytes), 2):
        lo = dots_bytes[i] & 0x0F
        hi = dots_bytes[i + 1] & 0x0F
        out[i // 2] = lo | (hi << 4)
    return bytes(out)


def snes_map_to_gba(raw_map):
    """Convert SNES 16-bit BG map entries to GBA 16-bit regular screen entries."""
    if len(raw_map) % 2 != 0:
        raise ValueError(f'Map bytes not even: {len(raw_map)}')
    words = struct.unpack(f'<{len(raw_map) // 2}H', raw_map)
    gba = []
    for w in words:
        tile = w & 0x03FF
        pal = (w >> 10) & 0x0007
        hflip = (w >> 14) & 0x0001
        vflip = (w >> 15) & 0x0001
        gba.append(tile | (hflip << 10) | (vflip << 11) | (pal << 12))
    return gba


def fmt_u8_array(data, cols=16):
    lines = []
    for i in range(0, len(data), cols):
        chunk = ', '.join(f'0x{b:02X}' for b in data[i:i + cols])
        lines.append(f'    {chunk},')
    return '\n'.join(lines)


def fmt_u16_array(vals, cols=12):
    lines = []
    for i in range(0, len(vals), cols):
        chunk = ', '.join(f'0x{v:04X}' for v in vals[i:i + cols])
        lines.append(f'    {chunk},')
    return '\n'.join(lines)


def main():
    rom = Cartridge('us')
    program = Program(rom)

    pic_dots = snes_tiles_to_dots(program.piece(PICTURE), 4)
    pic_gba = dots_to_gba_4bpp(pic_dots)

    word_map = snes_map_to_gba(program.piece(WORD))
    pend_map = snes_map_to_gba(program.piece(PENDULUM))

    raw_pal = program.piece(COLOURS)
    pal_words = list(struct.unpack(f'<{len(raw_pal) // 2}H', raw_pal))

    out_dir = os.path.normpath(os.path.join(HERE, '..', 'src'))
    os.makedirs(out_dir, exist_ok=True)

    header = f"""/* Generated locally by tools/convert_gba.py from user's Chrono Trigger (USA).sfc. */
#ifndef CT_GBA_TITLE_ASSETS_H
#define CT_GBA_TITLE_ASSETS_H

#include "gba_platform.h"

#define TITLE_TILES_BYTES    {len(pic_gba)}u
#define TITLE_WORD_CELLS     {len(word_map)}u
#define TITLE_PEND_CELLS     {len(pend_map)}u
#define TITLE_PAL_COUNT      {len(pal_words)}u

extern const u8  title_picture_tiles_4bpp[{len(pic_gba)}];
extern const u16 title_word_map[{len(word_map)}];
extern const u16 title_pendulum_map[{len(pend_map)}];
extern const u16 title_palette_bgr15[{len(pal_words)}];

#endif
"""

    source = f"""/* Generated locally by tools/convert_gba.py from user's Chrono Trigger (USA).sfc. */
#include "title_assets.h"

__attribute__((aligned(4)))
const u8 title_picture_tiles_4bpp[{len(pic_gba)}] = {{
{fmt_u8_array(pic_gba)}
}};

__attribute__((aligned(4)))
const u16 title_word_map[{len(word_map)}] = {{
{fmt_u16_array(word_map)}
}};

__attribute__((aligned(4)))
const u16 title_pendulum_map[{len(pend_map)}] = {{
{fmt_u16_array(pend_map)}
}};

__attribute__((aligned(4)))
const u16 title_palette_bgr15[{len(pal_words)}] = {{
{fmt_u16_array(pal_words)}
}};
"""

    with open(os.path.join(out_dir, 'title_assets.h'), 'w', encoding='utf-8') as f:
        f.write(header)
    with open(os.path.join(out_dir, 'title_assets.c'), 'w', encoding='utf-8') as f:
        f.write(source)

    print(f'Extracted title screen assets to {out_dir}:')
    print(f'  tiles (4bpp): {len(pic_gba)} B ({len(pic_gba) // 32} tiles)')
    print(f'  word map:     {len(word_map)} cells ({len(word_map) * 2} B)')
    print(f'  pendulum map: {len(pend_map)} cells ({len(pend_map) * 2} B)')
    print(f'  palette:      {len(pal_words)} colours ({len(pal_words) * 2} B)')


if __name__ == '__main__':
    main()
