"""Build native 4bpp title samples from the user's verified cartridge.

Every region shares x'=(5*x+200)/7, y'=5*y/7. Sample output pixel
centres before flooring the source coordinate; all 49 subpixel phases
repeat after seven native dots. No generated graphics belong in Git.
"""
import struct
import sys
from pathlib import Path

BASE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(BASE.parent / "ct/tools"))
from convert.cartridge import Cartridge
from convert.scene_program import Program, dots
from convert import scene_title as st

# Native bounds, GBA tile, width/height, palette, native list, OBJ shape/size.
REGIONS = (
    (-32, -32,   0, 64, 64, 0,  0, 0, 3),
    (-32, -32,  64, 64, 32, 0,  1, 1, 3),
    (-32, -32,  96, 64, 64, 3,  2, 0, 3),
    (-32, -32, 160, 64, 32, 4,  3, 1, 3),
    (-32, -32, 192, 32,  8, 4,  4, 1, 1),
    (  0,   0, 196, 64, 32, 5,  5, 1, 3),
    ( 64,   0, 228, 64, 32, 5,  5, 1, 3),
    (-32, -32, 260, 16, 32, 0,  6, 2, 2),
    (-31, -32, 268, 16, 32, 1,  7, 2, 2),
    (-32, -32, 276, 32, 32, 1,  8, 0, 2),
    (-31, -32, 292, 16, 32, 1,  9, 2, 2),
    (-32, -32, 300, 32, 32, 1, 10, 0, 2),
)


def tile_dot(data, tile, x, y):
    return data[tile * 64 + y * 8 + x]


def sampled(image, width, height, phase_x, phase_y):
    left = (phase_x * 5 + 203) // 7
    top = (phase_y * 5 + 3) // 7
    out = bytearray(width * height // 2)
    for y in range((5 * (phase_y + height) + 3) // 7 - top):
        source_y = (14 * (top + y) + 7) // 10 - phase_y
        for x in range((5 * (phase_x + width) + 203) // 7 - left):
            source_x = (14 * (left + x) + 7 - 400) // 10 - phase_x
            assert 0 <= source_x < width and 0 <= source_y < height
            dot = image[source_y * width + source_x]
            at = ((y // 8) * (width // 8) + x // 8) * 32 + (y & 7) * 4 + (x & 7) // 2
            out[at] |= dot << ((x & 1) * 4)
    return out


def main():
    program = Program(Cartridge("us"))
    art = bytes(dots(program.piece(st.SPRITES), 4))
    picture = bytes(dots(program.piece(st.PICTURE), 4))
    parts = [program.parts(address, "s8", "s8") for address in
             (st.UPPER_HALF, st.LOWER_HALF, st.LINE, st.FOOT, st.FOOT_REST)]
    parts.append(program.parts(st.LATE_LINE, large=True))
    parts.extend(program.parts(program.own(address), "s8", "s8") for address in
                 program.u16(st.GROUPS, st.GROUP_COUNT))
    blob = bytearray()
    offsets = []
    for left, top, tile, width, height, palette, number, shape, size in REGIONS:
        image = bytearray(width * height)
        for x0, y0, source_tile, bank, priority, hflip, vflip, large, _ in parts[number]:
            side = 16 if large else 8
            assert bank == palette
            for y in range(side):
                for x in range(side):
                    dx, dy = x0 - left + x, y0 - top + y
                    if not (0 <= dx < width and 0 <= dy < height):
                        continue
                    sx, sy = side - 1 - x if hflip else x, side - 1 - y if vflip else y
                    dot = tile_dot(art, source_tile + (sy // 8) * 16 + sx // 8, sx & 7, sy & 7)
                    # The first native OAM entry wins at overlaps.
                    if dot and not image[dy * width + dx]:
                        image[dy * width + dx] = dot
        offsets.append(len(blob))
        for phase_y in range(7):
            for phase_x in range(7):
                blob.extend(sampled(image, width, height, phase_x, phase_y))
    word_offset = len(blob)
    word = struct.unpack("<128H", program.piece(st.WORD))
    # Mode 2 offset-column edges include BG1's fine horizontal scroll, so
    # each strip starts at a native source tile. Output sampling still has
    # all 49 phases. Identical transparent/padding samples share ROM data.
    samples = [bytes(128)]
    sample_ids = {samples[0]: 0}
    word_indices = []
    for source_x in range(0, 256, 8):
        image = bytearray(8 * 32)
        for y in range(32):
            for x in range(8):
                source = (source_x + x) & 255
                cell = word[(y // 8) * 32 + source // 8]
                sy = 7 - (y & 7) if cell & 0x8000 else y & 7
                sx = 7 - (source & 7) if cell & 0x4000 else source & 7
                assert (cell >> 10) & 7 == 2 or not (cell & 1023)
                image[y * 8 + x] = tile_dot(picture, cell & 1023, sx, sy)
        for phase_y in range(7):
            for phase_x in range(7):
                data = bytes(sampled(image, 8, 32, phase_x, phase_y))
                if data not in sample_ids:
                    sample_ids[data] = len(samples)
                    samples.append(data)
                word_indices.append(sample_ids[data])
    assert len(samples) <= 65536
    blob.extend(b"".join(samples))
    index_offset = len(blob)
    blob.extend(struct.pack(f"<{len(word_indices)}H", *word_indices))

    # The unrotated SNES regular BG samples visible scanlines 1..224.
    # Pre-sample its fixed position too, then use an identity GBA affine BG.
    pendulum = struct.unpack("<1024H", program.piece(st.PENDULUM))
    flat_tiles = [bytes(64)]
    flat_ids = {flat_tiles[0]: 0}
    flat_map = bytearray(1024)
    for tile_y in range(20):
        for tile_x in range(30):
            data = bytearray(64)
            for y in range(8):
                for x in range(8):
                    sx = (14 * (tile_x * 8 + x) + 7 - 400) // 10
                    sy = (14 * (tile_y * 8 + y) + 7) // 10
                    if not 0 <= sx < 256:
                        continue
                    sx, sy = (sx - 192) & 255, (sy + 1) & 255
                    cell = pendulum[(sy // 8) * 32 + sx // 8]
                    px = 7 - (sx & 7) if cell & 0x4000 else sx & 7
                    py = 7 - (sy & 7) if cell & 0x8000 else sy & 7
                    dot = tile_dot(picture, cell & 1023, px, py)
                    data[y * 8 + x] = dot + ((cell >> 10) & 7) * 16 if dot else 0
            data = bytes(data)
            if data not in flat_ids:
                flat_ids[data] = len(flat_tiles)
                flat_tiles.append(data)
            flat_map[tile_y * 32 + tile_x] = flat_ids[data]
    assert len(flat_tiles) <= 256, "Flat title BG exceeds one 8bpp character block"
    flat_offset = len(blob)
    blob.extend(b"".join(flat_tiles))
    map_offset = len(blob)
    blob.extend(flat_map)
    out = BASE / "build/title_sampled"
    out.mkdir(parents=True, exist_ok=True)
    (out / "title_sampled.bin").write_bytes(blob)
    header = ["/* Generated from the user's verified ROM; never commit. */",
              "static const TitleRegion regions[] = {"]
    for left, top, tile, width, height, palette, number, shape, size in REGIONS:
        header.append(f"    {{{left},{top},{tile},{width},{height},{palette},{number},{shape << 14},{size << 14}}},")
    header.extend([
        "};",
        "static const u32 title_sample_offsets[] = {" + ",".join(map(str, offsets)) + "};",
        f"enum {{ TITLE_WORD_SAMPLES_OFFSET = {word_offset},",
        f"       TITLE_WORD_INDEX_OFFSET = {index_offset},",
        f"       TITLE_FLAT_TILES_OFFSET = {flat_offset}, TITLE_FLAT_TILES_BYTES = {len(flat_tiles) * 64},",
        f"       TITLE_FLAT_MAP_OFFSET = {map_offset} }};",
        "extern const u8 gba_title_samples[];",
    ])
    (out / "title_sampled.h").write_text("\n".join(header) + "\n", encoding="utf-8")
    print(f"Title samples: {len(blob):,} ROM bytes, 49 phases, {len(samples)} word samples, {len(flat_tiles)} flat BG tiles")


if __name__ == "__main__":
    main()
