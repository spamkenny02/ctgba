"""convert_gba_field.py: Extract a real Chrono Trigger (USA) field place (Place 1)
into GBA-native 4bpp tiles, 64x64 16-bit screen-block maps (BG1 & BG2), and BGR15 palette.
Output goes to build/field/ for zero-copy ROM XIP (.incbin).
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CT_CONVERT_ROOT = os.path.normpath(os.path.join(HERE, '..', '..', 'ct', 'tools'))
sys.path.insert(0, CT_CONVERT_ROOT)

from convert.cartridge import Cartridge
from convert import field_places as fp

PLACE_ID = 1  # Place 1: music=30, tile_set=2, pal=2, layout=60 (64x64 metatiles)
OUT_DIR = os.path.normpath(os.path.join(HERE, '..', 'build', 'field'))


def dots_to_gba_4bpp(dots_bytes):
    out = bytearray(len(dots_bytes) // 2)
    for i in range(0, len(dots_bytes), 2):
        out[i // 2] = (dots_bytes[i] & 0x0F) | ((dots_bytes[i + 1] & 0x0F) << 4)
    return bytes(out)


def cell_to_gba_se(cell_bytes, tile_base=0):
    tile, pal, prio, hflip, vflip = struct.unpack('<H4B', cell_bytes)
    t = (tile + tile_base) & 0x03FF
    return t | (hflip << 10) | (vflip << 11) | ((pal & 0x0F) << 12)


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    rom = Cartridge('us')

    class Pack:
        def __init__(self):
            self.d = {}
        def records(self, n, f, r):
            self.d[n] = (r, f)
        def numbers(self, n, k, v):
            self.d[n] = v
        def raw(self, n, b, a=1):
            self.d[n] = bytes(b)
        def blocks(self, n, bs):
            self.d[n] = bs

    p = Pack()
    fp.build(rom, p)

    rec = p.d['place_records'][0][PLACE_ID]
    music_id, tile_set_id, _over_id, pal_id, layout_id = rec[0], rec[1], rec[2], rec[3], rec[4]
    lay = p.d['place_layouts'][0][layout_id]
    l1_start, l2_start = lay[0], lay[1]
    l1_w, l1_h = lay[4], lay[5]
    l2_w, l2_h = lay[6], lay[7]

    # Exact layout from native/ct/src/field/tile_graphics_load.c:
    #   tiles 0x000..0x0FF: blank (reserved)
    #   tiles 0x100..0x3FF: 6 sheets x 128 tiles (768 tiles) -> exact 1024 tiles = 32 KB!
    chosen = p.d['ground_sheet_sets'][tile_set_id * 8:tile_set_id * 8 + 6]
    ground_sheets = p.d['ground_sheets']
    tile_dots = bytearray(0x100 * 64)
    for n, sheet in enumerate(chosen):
        room = 0x7C if n == 5 else 0x80
        if sheet == 0xFF or sheet >= len(ground_sheets):
            tile_dots += bytes(0x80 * 64)
        else:
            raw = ground_sheets[sheet][:room * 64]
            padded = (raw + bytes(0x80 * 64))[:0x80 * 64]
            tile_dots += padded
    tiles_4bpp = dots_to_gba_4bpp(tile_dots[:1024 * 64])  # 32 KB

    # Build 64x64 8x8 tile maps (4 GBA 32x32 screen blocks, 8 KB each) from top-left 32x32 metatiles.
    tile_defs = p.d['place_tile_sets'][tile_set_id]  # 512 * 4 * 6 bytes
    layout_tiles = p.d['layout_tiles']

    def build_gba_64x64(l_start, lw, lh):
        # GBA 64x64 regular map = four 32x32 screen blocks: TL, TR, BL, BR
        out = [0] * (64 * 64)
        mt_w = min(lw, 32)
        mt_h = min(lh, 32)
        for my in range(mt_h):
            for mx in range(mt_w):
                mt = layout_tiles[l_start + my * lw + mx] & 0x01FF
                base = mt * 4 * 6
                ul = cell_to_gba_se(tile_defs[base + 0:base + 6])
                ur = cell_to_gba_se(tile_defs[base + 6:base + 12])
                ll = cell_to_gba_se(tile_defs[base + 12:base + 18])
                lr = cell_to_gba_se(tile_defs[base + 18:base + 24])
                for dy, left, right in ((0, ul, ur), (1, ll, lr)):
                    ty = my * 2 + dy
                    sb_y = ty >> 5
                    ly = ty & 31
                    for dx, val in ((0, left), (1, right)):
                        tx = mx * 2 + dx
                        sb_x = tx >> 5
                        lx = tx & 31
                        sb = sb_y * 2 + sb_x
                        out[sb * 1024 + ly * 32 + lx] = val
        return struct.pack(f'<{len(out)}H', *out)

    bg1_map = build_gba_64x64(l1_start, l1_w, l1_h)
    bg2_map = build_gba_64x64(l2_start, l2_w, l2_h)

    # Palette: 7 palettes (1..7) x 15 colours each = 210 bytes (105 u16 BGR15 words).
    pal_raw = p.d['place_colours'][pal_id * 210:(pal_id + 1) * 210]
    pal_words = [0] * 256
    idx = 0
    for pal_num in range(1, 8):
        for c in range(1, 16):
            lo, hi = pal_raw[idx], pal_raw[idx + 1]
            idx += 2
            pal_words[pal_num * 16 + c] = lo | (hi << 8)
    pal_bin = struct.pack('<256H', *pal_words)

    # Collision map: 32x32 metatiles (1 = blocked, 0 = walkable) from ground_kinds byte 0 (shape).
    ground_first = lay[3]
    layout_ground = p.d['layout_ground']
    ground_kinds = p.d['ground_kinds']
    col_bytes = bytearray(32 * 32)
    for my in range(min(l1_h, 32)):
        for mx in range(min(l1_w, 32)):
            kind_id = layout_ground[ground_first + my * l1_w + mx]
            # Byte 0 = shape (0=open, non-zero=solid/wall/stairs); byte 6 = blocked edge flags.
            koff = kind_id * 12
            shape = ground_kinds[koff]
            col_bytes[my * 32 + mx] = 1 if shape in (1, 2, 3, 4, 5, 6, 7) else 0

    with open(os.path.join(OUT_DIR, 'field_tiles.bin'), 'wb') as f:
        f.write(tiles_4bpp)
    with open(os.path.join(OUT_DIR, 'field_bg1.bin'), 'wb') as f:
        f.write(bg1_map)
    with open(os.path.join(OUT_DIR, 'field_bg2.bin'), 'wb') as f:
        f.write(bg2_map)
    with open(os.path.join(OUT_DIR, 'field_pal.bin'), 'wb') as f:
        f.write(pal_bin)
    with open(os.path.join(OUT_DIR, 'field_col.bin'), 'wb') as f:
        f.write(col_bytes)
    with open(os.path.join(OUT_DIR, 'field_meta.h'), 'w', encoding='utf-8') as f:
        f.write(f'#define GBA_FIELD_PLACE_ID {PLACE_ID}u\n')
        f.write(f'#define GBA_FIELD_MUSIC_ID {music_id}u\n')
        f.write(f'#define GBA_FIELD_TILES_BYTES {len(tiles_4bpp)}u\n')

    print(f'Extracted Place {PLACE_ID} (music={music_id}, tile_set={tile_set_id}, pal={pal_id}, layout={layout_id}):')
    print(f'  tiles (4bpp): {len(tiles_4bpp)} B ({len(tiles_4bpp) // 32} tiles)')
    print(f'  bg1 map:      {len(bg1_map)} B (64x64)')
    print(f'  bg2 map:      {len(bg2_map)} B (64x64)')
    print(f'  palette:      {len(pal_bin)} B (256 BGR15)')
    print(f'  collision:    {len(col_bytes)} B ({sum(col_bytes)} blocked metatiles)')


if __name__ == '__main__':
    main()
