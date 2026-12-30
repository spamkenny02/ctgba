"""convert_gba_party.py: Extract Crono (0), Marle (1), and Lucca (2) real 32x64
4bpp overworld/battle sprites + BGR15 palettes from Chrono Trigger (USA).sfc.
Outputs build/party/{char_N_tiles.bin, char_N_pal.bin} and src/party_rom.S.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CT_CONVERT_ROOT = os.path.normpath(os.path.join(HERE, '..', '..', 'ct', 'tools'))
sys.path.insert(0, CT_CONVERT_ROOT)

from convert.cartridge import Cartridge
from convert.pictures import tiles as snes_tiles_to_dots
from convert.field_figures import sprite_words, SPRITES, TILE, FLIPPED

OUT_DIR = os.path.normpath(os.path.join(HERE, '..', 'build', 'party'))
CANVAS_W, CANVAS_H = 32, 64


def dots_to_gba_4bpp(dots_bytes):
    out = bytearray(len(dots_bytes) // 2)
    for i in range(0, len(dots_bytes), 2):
        out[i // 2] = (dots_bytes[i] & 0x0F) | ((dots_bytes[i + 1] & 0x0F) << 4)
    return bytes(out)


def render_pose(tile_dots, pose_place, size, rom):
    sprites = SPRITES[size]
    words = rom.u16(pose_place, sprites * 4)
    apart = rom.s8(pose_place + sprites * 8, sprites * 2)
    canvas = bytearray(CANVAS_W * CANVAS_H)
    for s in range(sprites):
        ox = apart[s * 2] + 16
        oy = apart[s * 2 + 1] + 48
        quad = sprite_words(size, s)
        for q_idx, (dx, dy) in enumerate(((0, 0), (8, 0), (0, 8), (8, 8))):
            w = words[quad[q_idx]]
            t_idx = w & TILE
            hflip = bool(w & FLIPPED)
            t_off = t_idx * 64
            if t_off + 64 > len(tile_dots):
                continue
            for py in range(8):
                cy = oy + dy + py
                if not (0 <= cy < CANVAS_H):
                    continue
                for px in range(8):
                    cx = ox + dx + px
                    if not (0 <= cx < CANVAS_W):
                        continue
                    sx = (7 - px) if hflip else px
                    c = tile_dots[t_off + py * 8 + sx] & 0x0F
                    if c != 0:
                        canvas[cy * CANVAS_W + cx] = c
    dots_out = bytearray()
    for ty in range(8):
        for tx in range(4):
            for py in range(8):
                row_off = (ty * 8 + py) * CANVAS_W + tx * 8
                dots_out += canvas[row_off:row_off + 8]
    return dots_to_gba_4bpp(dots_out)


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    rom = Cartridge('us')
    tile_places = rom.u24(0xE42000, 256)
    pose_places = rom.u24(0xE42300, 256)
    starts = sorted(set(tile_places[:248] + pose_places[:231]))

    s_lines = [
        '/* party_rom.S: Embed Crono, Marle, and Lucca 32x64 sprites + palettes (.rodata). */',
        '    .section .rodata',
    ]

    for cid, name in ((0, 'crono'), (1, 'marle'), (2, 'lucca')):
        c_tile, c_pose_set, c_pal, _c_anim, c_flags = rom.u8(0xE4F000 + cid * 5, 5)
        size = c_flags & 3
        t_place = tile_places[c_tile]
        t_end = min([s for s in starts if s > t_place] + [(t_place & 0xFF0000) + 0x10000])
        raw_tiles = rom.bytes(t_place, min(t_end - t_place, (TILE + 1) * 32) & ~31)
        tile_dots = snes_tiles_to_dots(raw_tiles, 4)

        pose_base = pose_places[c_pose_set]
        stride = SPRITES[size] * 10
        frames_4bpp = bytearray()
        for p_idx in (0, 1, 3, 4, 6, 7):
            frames_4bpp += render_pose(tile_dots, pose_base + p_idx * stride, size, rom)

        pal_raw = rom.bytes(0xE40000 + c_pal * 24, 24)
        pal_words = [0] + list(struct.unpack('<12H', pal_raw)) + [0, 0, 0]
        pal_bin = struct.pack('<16H', *pal_words)

        with open(os.path.join(OUT_DIR, f'{name}_tiles.bin'), 'wb') as f:
            f.write(frames_4bpp)
        with open(os.path.join(OUT_DIR, f'{name}_pal.bin'), 'wb') as f:
            f.write(pal_bin)

        s_lines += [
            '    .align 4',
            f'    .global _bin_{name}_tiles',
            f'_bin_{name}_tiles:',
            f'    .incbin "build/party/{name}_tiles.bin"',
            '    .align 4',
            f'    .global _bin_{name}_pal',
            f'_bin_{name}_pal:',
            f'    .incbin "build/party/{name}_pal.bin"',
        ]
        print(f'Extracted {name:6s} (tile={c_tile}, pose={c_pose_set}, pal={c_pal}): {len(frames_4bpp)} B')

    with open(os.path.normpath(os.path.join(HERE, '..', 'src', 'party_rom.S')), 'w', encoding='utf-8', newline='\r\n') as f:
        f.write('\n'.join(s_lines) + '\n')


if __name__ == '__main__':
    main()
