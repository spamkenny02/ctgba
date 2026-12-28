"""convert_gba_enemies.py: Extract real enemy battle sprites (size=0, 32x64 4bpp)
and BGR15 palettes from Chrono Trigger (USA).sfc via field_figures.py.
Also renders build/enemies/enemies_preview.png for visual verification.
"""
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
CT_CONVERT_ROOT = os.path.normpath(os.path.join(HERE, '..', '..', 'ct', 'tools'))
sys.path.insert(0, CT_CONVERT_ROOT)

from convert.cartridge import Cartridge
from convert.pictures import tiles as snes_tiles_to_dots
from convert.field_figures import sprite_words, SPRITES, TILE, FLIPPED

OUT_DIR = os.path.normpath(os.path.join(HERE, '..', 'build', 'enemies'))
CANVAS_W, CANVAS_H = 32, 64
PICKED = [
    (0,  'enemy_a'),   # Nu / early enemy
    (1,  'enemy_b'),   # Blue Imp / Goblin
    (3,  'enemy_c'),   # Beetle / Guard
    (12, 'enemy_d'),   # Reptite / Naga / early foe
]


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

    s_lines = [
        '/* enemies_rom.S: Embed real Chrono Trigger enemy sprites + palettes (.rodata). */',
        '    .section .rodata',
    ]

    preview_items = []
    for eid, name in PICKED:
        look = rom.u8(0xE4F600 + eid * 10, 10)
        e_tile, e_pose, e_pal, _e_anim, e_flags = look[0], look[1], look[2], look[3], look[4]
        size = e_flags & 3

        raw_tiles = rom.unpack(tile_places[e_tile])
        raw_tiles += bytes(-len(raw_tiles) % 32)
        tile_dots = snes_tiles_to_dots(raw_tiles, 4)

        pose_base = pose_places[e_pose]
        stride = SPRITES[size] * 10
        frames = bytearray()
        for p_idx in (0, 1):
            frames += render_pose(tile_dots, pose_base + p_idx * stride, size, rom)

        pal_raw = rom.bytes(0xE40000 + e_pal * 24, 24)
        pal_words = [0] + list(struct.unpack('<12H', pal_raw)) + [0, 0, 0]
        pal_bin = struct.pack('<16H', *pal_words)

        with open(os.path.join(OUT_DIR, f'{name}_tiles.bin'), 'wb') as f:
            f.write(frames)
        with open(os.path.join(OUT_DIR, f'{name}_pal.bin'), 'wb') as f:
            f.write(pal_bin)

        s_lines += [
            '    .align 4',
            f'    .global _bin_{name}_tiles',
            f'_bin_{name}_tiles:',
            f'    .incbin "build/enemies/{name}_tiles.bin"',
            '    .align 4',
            f'    .global _bin_{name}_pal',
            f'_bin_{name}_pal:',
            f'    .incbin "build/enemies/{name}_pal.bin"',
        ]
        preview_items.append((name, bytes(frames), pal_words))
        print(f'Extracted {name} (enemy={eid}, tile={e_tile}, pose={e_pose}, pal={e_pal}, size={size}): {len(frames)} B')

    with open(os.path.normpath(os.path.join(HERE, '..', 'src', 'enemies_rom.S')), 'w', encoding='utf-8') as f:
        f.write('\n'.join(s_lines) + '\n')

    # Render PNG preview of all 4 enemies
    def ch(tag, d): return struct.pack('>I', len(d)) + tag + d + struct.pack('>I', zlib.crc32(tag + d) & 0xffffffff)
    def bgr15(c): return (((c & 31) * 255) // 31, (((c >> 5) & 31) * 255) // 31, (((c >> 10) & 31) * 255) // 31)
    W, H = 32 * len(preview_items), 64
    img = bytearray(W * H * 3)
    for idx, (_n, t4, pal) in enumerate(preview_items):
        for ty in range(8):
            for tx in range(4):
                off = (ty * 4 + tx) * 32
                for py in range(8):
                    for px in range(8):
                        b = t4[off + py * 4 + (px >> 1)]
                        d = (b >> 4) if (px & 1) else (b & 15)
                        r, g, bl = (32, 32, 48) if d == 0 else bgr15(pal[d])
                        p = ((ty * 8 + py) * W + idx * 32 + tx * 8 + px) * 3
                        img[p:p+3] = bytes((r, g, bl))
    raw = bytearray()
    for y in range(H):
        raw.append(0)
        raw += img[y * W * 3:(y + 1) * W * 3]
    png = b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(bytes(raw))) + ch(b'IEND', b'')
    with open(os.path.join(OUT_DIR, 'enemies_preview.png'), 'wb') as f:
        f.write(png)
    print('Wrote enemies_preview.png')


if __name__ == '__main__':
    main()
