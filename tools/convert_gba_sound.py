"""convert_gba_sound.py: Extract Chrono Trigger (USA) soundtrack tables from the
user's ROM into raw binary blobs under build/sound/ for zero-copy ROM XIP (.incbin).
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CT_CONVERT_ROOT = os.path.normpath(os.path.join(HERE, '..', '..', 'ct', 'tools'))
sys.path.insert(0, CT_CONVERT_ROOT)

from convert.cartridge import Cartridge
from convert import sound as s

OUT_DIR = os.path.normpath(os.path.join(HERE, '..', 'build', 'sound'))


class BinPack:
    def __init__(self, out_dir):
        self.out_dir = out_dir
        os.makedirs(out_dir, exist_ok=True)
        self.counts = {}

    def _write(self, name, data, count):
        path = os.path.join(self.out_dir, f'{name}.bin')
        with open(path, 'wb') as f:
            f.write(data)
        self.counts[name] = (count, len(data))

    def records(self, name, fmt, rows):
        data = b''.join(struct.pack('<' + fmt, *r) for r in rows)
        self._write(name, data, len(rows))

    def numbers(self, name, kind, vals):
        code = {'u16': 'H', 's16': 'h', 'u8': 'B', 's8': 'b'}[kind]
        data = struct.pack(f'<{len(vals)}{code}', *vals)
        self._write(name, data, len(vals))

    def raw(self, name, data, align=1):
        self._write(name, bytes(data), len(data))


def main():
    rom = Cartridge('us')
    pack = BinPack(OUT_DIR)
    s.build(rom, pack)

    # Write a tiny header with the song count so gba_sound_tables.c stays exact.
    hdr_path = os.path.join(OUT_DIR, 'sound_counts.h')
    with open(hdr_path, 'w', encoding='utf-8') as f:
        f.write(f'#define GBA_SOUND_SONG_COUNT {pack.counts["sound_songs"][0]}u\n')

    total = sum(sz for _, sz in pack.counts.values())
    print(f'Extracted {len(pack.counts)} sound tables ({total:,} B) to {OUT_DIR}:')
    for name, (cnt, sz) in pack.counts.items():
        print(f'  {name:22s}: {cnt:7d} items  {sz:8d} B')


if __name__ == '__main__':
    main()
