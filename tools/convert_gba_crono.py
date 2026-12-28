"""convert_gba_crono.py: Extract Crono's real overworld sprite (4bpp GBA OBJ tiles
and BGR15 palette) from Chrono Trigger (USA).sfc using native/ct/tools/convert/field_figures.py.
Uses a full 32x64 canvas (ATTR0_TALL | ATTR1_SIZE_64) because Crono's poses span y=-48..+16.
Outputs build/crono/crono_tiles.bin and build/crono/crono_pal.bin.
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

OUT_DIR = os.path.normpath(os.path.join(HERE, '..', 'build', 'crono'))
CANVAS_W = 32
CANVAS_H = 64


def dots_to_gba_4bpp(dots_bytes):
    out = bytearray(len(dots_bytes) // 2)
    for i in range(0, len(dots_bytes), 2):
        out[i // 2] = (dots_bytes[i] & 0x0F) | ((dots_bytes[i + 1] & 0x0F) << 4)
    return bytes(out)


def render_pose_to_gba_32x64(tile_dots, pose_place, size, rom):
    """Compose Crono pose sprites onto a 32x64 indexed canvas, then emit 32 GBA 4bpp tiles (1024 B)."""
    sprites = SPRITES[size]
    words = rom.u16(pose_place, sprites * 4)
    apart = rom.s8(pose_place + sprites * 8, sprites * 2)
    canvas = bytearray(CANVAS_W * CANVAS_H)

    # Shift anchor so x in [-16..+15] -> [0..31], y in [-48..+15] -> [0..63] (zero clipping!)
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

    # Convert 32x64 canvas into GBA 1D-mapped 4x8 grid of 8x8 tiles (1024 bytes)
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

    c_tile, c_pose_set, c_pal, _c_anim, c_flags = rom.u8(0xE4F000, 5)
    size = c_flags & 3

    tile_places = rom.u24(0xE42000, 256)
    pose_places = rom.u24(0xE42300, 256)
    starts = sorted(set(tile_places[:248] + pose_places[:231]))

    t_place = tile_places[c_tile]
    t_end = min([s for s in starts if s > t_place] + [(t_place & 0xFF0000) + 0x10000])
    raw_tiles = rom.bytes(t_place, min(t_end - t_place, (TILE + 1) * 32) & ~31)
    tile_dots = snes_tiles_to_dots(raw_tiles, 4)

    # 6 poses: down idle/walk, up idle/walk, side idle/walk
    pose_indices = [0, 1, 3, 4, 6, 7]
    pose_base = pose_places[c_pose_set]
    pose_stride = SPRITES[size] * 10
    frames_4bpp = bytearray()
    for p_idx in pose_indices:
        frames_4bpp += render_pose_to_gba_32x64(tile_dots, pose_base + p_idx * pose_stride, size, rom)

    # Exact offset from field_figures.py: 0xE40000, 24 bytes (12 BGR15 colours), FIGURE_FIRST = 1.
    pal_raw = rom.bytes(0xE40000 + c_pal * 24, 24)
    pal_words = [0] + list(struct.unpack('<12H', pal_raw)) + [0, 0, 0]
    pal_bin = struct.pack('<16H', *pal_words)

    with open(os.path.join(OUT_DIR, 'crono_tiles.bin'), 'wb') as f:
        f.write(frames_4bpp)
    with open(os.path.join(OUT_DIR, 'crono_pal.bin'), 'wb') as f:
        f.write(pal_bin)

    print(f'Extracted Crono (tile={c_tile}, pose_set={c_pose_set}, pal={c_pal}, size={size}):')
    print(f'  frames (4bpp 32x64 x 6): {len(frames_4bpp)} B ({len(frames_4bpp) // 32} tiles)')
    print(f'  palette (16 BGR15):      {len(pal_bin)} B')


if __name__ == '__main__':
    main()
