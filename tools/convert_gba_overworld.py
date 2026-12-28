"""convert_gba_overworld.py: Extract the COMPLETE 1000 AD World Map (world 0)
at full resolution: 96x64 metatiles = 192x128 8x8 tiles = 1536x1024 pixels!
Both layers (BG0=castles/towns/forests/mountains, BG1=terrain/roads/ocean) are
exported flat row-major (192x128 u16) for fast wrap-around streaming into GBA
Mode 0 64x64 VRAM screen blocks. Zero dropped tiles, 100% complete world!
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CT_CONVERT_ROOT = os.path.normpath(os.path.join(HERE, '..', '..', 'ct', 'tools'))
sys.path.insert(0, CT_CONVERT_ROOT)

from convert.cartridge import Cartridge
from convert import pictures
from convert.world_map import RECORDS, WORLDS, RECORD_BYTES, TILES, COLOURS, BIG_TILES, MAPS, unpacked, words

OUT_DIR = os.path.normpath(os.path.join(HERE, '..', 'build', 'overworld'))
MAP_W, MAP_H = 96, 64
TILE_W, TILE_H = MAP_W * 2, MAP_H * 2  # 192 x 128 8x8 tiles = 1536 x 1024 px
LAYER_CELLS = MAP_W * MAP_H


def dots_to_gba_4bpp(dots_bytes):
    out = bytearray(len(dots_bytes) // 2)
    for i in range(0, len(dots_bytes), 2):
        out[i // 2] = (dots_bytes[i] & 0x0F) | ((dots_bytes[i + 1] & 0x0F) << 4)
    return bytes(out)


def build_flat_layer(layer, ow_map, big_raw):
    """Build full 192x128 row-major u16 tilemap for fast GBA VRAM streaming."""
    out = [0] * (TILE_W * TILE_H)
    for ty in range(TILE_H):
        my = ty >> 1
        sub_y = ty & 1
        row_base = ty * TILE_W
        for tx in range(TILE_W):
            mx = tx >> 1
            sub_x = tx & 1
            mt = ow_map[layer * LAYER_CELLS + my * MAP_W + mx]
            cell = big_raw[layer * 1024 + mt * 4 + sub_y * 2 + sub_x]
            t_idx = cell & 0x03FF
            pal = (cell >> 10) & 7
            hflip = (cell >> 14) & 1
            vflip = (cell >> 15) & 1
            out[row_base + tx] = t_idx | (hflip << 10) | (vflip << 11) | (pal << 12)
    return struct.pack(f'<{len(out)}H', *out)


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    rom = Cartridge('us')

    record = rom.u8(0xC60000 | rom.u16(RECORDS, WORLDS)[0], RECORD_BYTES)
    blocks = unpacked(rom, TILES)
    pal_raw = unpacked(rom, COLOURS)[record[10]]
    big_raw = words(unpacked(rom, BIG_TILES)[record[16]])
    ow_map = unpacked(rom, MAPS)[record[17]]

    tile_dots = b''.join(
        pictures.tiles(blocks[n], 4)[:8192].ljust(8192, b'\0') if n < len(blocks) else bytes(8192)
        for n in record[:7]
    )
    tiles_4bpp = dots_to_gba_4bpp(tile_dots.ljust(1024 * 64, b'\0')[:1024 * 64])

    bg0_map = build_flat_layer(0, ow_map, big_raw)
    bg1_map = build_flat_layer(1, ow_map, big_raw)

    pal_words = list(words(pal_raw))
    pal_words = (pal_words + [0] * 256)[:256]
    pal_words[0] = (2) | (10 << 5) | (22 << 10)  # ocean blue backdrop
    pal_bin = struct.pack('<256H', *pal_words)

    with open(os.path.join(OUT_DIR, 'ow_tiles.bin'), 'wb') as f:
        f.write(tiles_4bpp)
    with open(os.path.join(OUT_DIR, 'ow_bg0.bin'), 'wb') as f:
        f.write(bg0_map)
    with open(os.path.join(OUT_DIR, 'ow_bg1.bin'), 'wb') as f:
        f.write(bg1_map)
    with open(os.path.join(OUT_DIR, 'ow_pal.bin'), 'wb') as f:
        f.write(pal_bin)

    s_path = os.path.normpath(os.path.join(HERE, '..', 'src', 'overworld_rom.S'))
    with open(s_path, 'w', encoding='utf-8') as f:
        f.write(
            '/* overworld_rom.S: Embed COMPLETE 1536x1024 1000 AD overworld into ROM (.rodata). */\n'
            '    .section .rodata\n'
            '    .align 4\n'
            '    .global _bin_ow_tiles\n'
            '_bin_ow_tiles:\n'
            '    .incbin "build/overworld/ow_tiles.bin"\n\n'
            '    .align 4\n'
            '    .global _bin_ow_bg0\n'
            '_bin_ow_bg0:\n'
            '    .incbin "build/overworld/ow_bg0.bin"\n\n'
            '    .align 4\n'
            '    .global _bin_ow_bg1\n'
            '_bin_ow_bg1:\n'
            '    .incbin "build/overworld/ow_bg1.bin"\n\n'
            '    .align 4\n'
            '    .global _bin_ow_pal\n'
            '_bin_ow_pal:\n'
            '    .incbin "build/overworld/ow_pal.bin"\n'
        )

    print(f'Extracted COMPLETE 1536x1024 1000 AD Overworld (BG0+BG1, 4bpp):')
    print(f'  tiles: {len(tiles_4bpp)} B (1024 tiles)')
    print(f'  bg0:   {len(bg0_map)} B (192x128)')
    print(f'  bg1:   {len(bg1_map)} B (192x128)')
    print(f'  pal:   {len(pal_bin)} B (256 BGR15)')


if __name__ == '__main__':
    main()
