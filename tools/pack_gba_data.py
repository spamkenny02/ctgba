"""pack_gba_data.py: Pack real Chrono Trigger (USA) game data sections into a
zero-copy GBA ROM binary blob (build/datapack/ct_gamedata.bin) plus a compact
C lookup table (src/gba_data_index.c) implementing native/ct/src/data/data.h.

Everything stays in GBA ROM (0x08xxxxxx) with 4-byte alignment — ZERO RAM copy!
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CT_CONVERT_ROOT = os.path.normpath(os.path.join(HERE, '..', '..', 'ct', 'tools'))
sys.path.insert(0, CT_CONVERT_ROOT)

from convert.cartridge import Cartridge
from convert import (
    field_places,
    field_scripts,
    field_figures,
    field_numbers,
    field_moving,
    field_screen,
    world_map,
    world_figures,
    world_script,
    world_dial,
    menu_lists,
    menu_pictures,
    menu_screens,
    text,
    items,
    battle_enemies,
    battle_attacks,
    battle_party,
    btlgfx_actions,
    btlgfx_effects,
    btlgfx_figures,
    btlgfx_scene,
    btlgfx_windows,
    scene_craft,
    scene_core,
    scene_flight,
    scene_future,
    scene_planes,
    scene_program,
    scene_quilt,
    scene_race,
    scene_race_land,
    scene_staff,
    scene_title,
    scene_turning,
    scene_whirl,
)

NUM_FMTS = {'u8': 'B', 's8': 'b', 'u16': 'H', 's16': 'h', 'u32': 'I', 's32': 'i'}

MODULES = [
    field_places,
    field_scripts,
    field_figures,
    field_numbers,
    field_moving,
    field_screen,
    world_map,
    world_figures,
    world_script,
    world_dial,
    menu_lists,
    menu_pictures,
    menu_screens,
    text,
    items,
    battle_enemies,
    battle_attacks,
    battle_party,
    btlgfx_actions,
    btlgfx_effects,
    btlgfx_figures,
    btlgfx_scene,
    btlgfx_windows,
    scene_craft,
    scene_core,
    scene_flight,
    scene_future,
    scene_planes,
    scene_program,
    scene_quilt,
    scene_race,
    scene_race_land,
    scene_staff,
    scene_title,
    scene_turning,
    scene_whirl,
]

OUT_BIN_DIR = os.path.normpath(os.path.join(HERE, '..', 'build', 'datapack'))
OUT_SRC_DIR = os.path.normpath(os.path.join(HERE, '..', 'src'))


class GbaPack:
    def __init__(self):
        self.blob = bytearray()
        # list of (name, is_blocks, count, elem_size, offset_bytes, starts_offset)
        self.entries = []

    def _align4(self):
        pad = (-len(self.blob)) & 3
        if pad:
            self.blob.extend(b'\x00' * pad)

    def _put(self, data):
        self._align4()
        off = len(self.blob)
        self.blob.extend(data)
        return off

    def records(self, name, fmt, rows):
        rows = list(rows)
        sz = struct.calcsize('<' + fmt)
        buf = bytearray()
        for r in rows:
            buf.extend(struct.pack('<' + fmt, *r))
        off = self._put(buf)
        self.entries.append((name, 0, len(rows), sz, off, 0))

    def numbers(self, name, kind, values):
        values = list(values)
        fc = NUM_FMTS[kind]
        sz = struct.calcsize('<' + fc)
        buf = struct.pack(f'<{len(values)}{fc}', *values) if values else b''
        off = self._put(buf)
        self.entries.append((name, 0, len(values), sz, off, 0))

    def raw(self, name, data, elem_size=1):
        b = bytes(data)
        count = len(b) // elem_size if elem_size > 0 else len(b)
        off = self._put(b)
        self.entries.append((name, 0, count, elem_size, off, 0))

    def blocks(self, name, items_list):
        starts = []
        data = bytearray()
        for item in items_list:
            starts.append(len(data))
            data.extend(item)
        starts.append(len(data))
        starts_buf = struct.pack(f'<{len(starts)}I', *starts)
        starts_off = self._put(starts_buf)
        bytes_off = self._put(data)
        self.entries.append((name, 1, len(items_list), 1, bytes_off, starts_off))

    def text(self, name, s):
        b = s.encode('utf-8') + b'\x00'
        off = self._put(b)
        self.entries.append((name, 0, len(b), 1, off, 0))


def main():
    os.makedirs(OUT_BIN_DIR, exist_ok=True)
    os.makedirs(OUT_SRC_DIR, exist_ok=True)

    rom = Cartridge('us')
    pack = GbaPack()
    for mod in MODULES:
        if not hasattr(mod, 'build'):
            continue
        mod.build(rom, pack)
        print(f'  packed {mod.__name__}')

    bin_path = os.path.join(OUT_BIN_DIR, 'ct_gamedata.bin')
    with open(bin_path, 'wb') as f:
        f.write(pack.blob)

    # Emit C lookup table referencing _bin_ct_gamedata in .rodata (ROM!)
    lines = [
        '/* Generated locally by tools/pack_gba_data.py from user Chrono Trigger (USA).sfc. */',
        '#include "gba_data_pack.h"',
        '',
        f'const u32 gba_datapack_size = {len(pack.blob)}u;',
        f'const u32 gba_datapack_entry_count = {len(pack.entries)}u;',
        '',
        f'const GbaDataEntry gba_datapack_entries[{len(pack.entries)}] = {{',
    ]
    for name, is_blk, count, esz, off, soff in pack.entries:
        lines.append(f'    {{ "{name}", {is_blk}u, {count}u, {esz}u, {off}u, {soff}u }},')
    lines.append('};')
    lines.append('')

    with open(os.path.join(OUT_SRC_DIR, 'gba_data_index.c'), 'w', newline='\n') as f:
        f.write('\n'.join(lines))

    # Emit tiny .S file including the binary straight into .rodata
    asm_path = os.path.join(OUT_SRC_DIR, 'gba_datapack_rom.S')
    with open(asm_path, 'w', newline='\r\n') as f:
        f.write(
            '/* Generated by tools/pack_gba_data.py: embeds real CT data into GBA ROM .rodata */\n'
            '    .section .rodata, "a", %progbits\n'
            '    .balign 4\n'
            '    .global _bin_ct_gamedata\n'
            '_bin_ct_gamedata:\n'
            '    .incbin "build/datapack/ct_gamedata.bin"\n'
        )

    print(f'Wrote {bin_path}: {len(pack.blob):,} bytes ({len(pack.blob)/1024/1024:.2f} MB), {len(pack.entries)} sections')


if __name__ == '__main__':
    main()
