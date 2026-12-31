"""Sample a field scene at frame boundaries. Deltas are not write counts."""
import argparse
from bisect import bisect_right
from collections import Counter

import struct
import subprocess

from gba_probe import ELF, NM, GbaProbe
from headless_test import BTN_A, BTN_UP


def function_at(elf):
    """Classify only samples inside sized code symbols, excluding gaps."""
    regions = {}
    for line in subprocess.check_output([str(NM), "-nS", str(elf)], text=True).splitlines():
        fields = line.split()
        if len(fields) == 4 and fields[2] in ("t", "T", "W", "w"):
            start, size, _, name = fields
            regions[int(start, 16)] = (int(size, 16), name)
    starts = sorted(regions)

    def lookup(address):
        if address < 0x4000:
            return f"BIOS 0x{address:04x}"
        index = bisect_right(starts, address) - 1
        if index >= 0:
            start = starts[index]
            size, name = regions[start]
            if address - start < size:
                return name
        return "outside sized code"

    return lookup


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--square", action="store_true", help="Sample 45 updates walking north at Leene Square")
    args = parser.parse_args()
    probe = GbaProbe()
    try:
        g = probe.gba
        g.sample_endpoints_only = True
        if args.square:
            from test_sram_roundtrip import reach_free_house
            from test_leene_progress import enter_square
            reach_free_house(probe)
            enter_square(probe)
            g.keys.add(BTN_UP)
        else:
            g.run(210)
            for _ in range(2):
                g.tap(BTN_A, hold=6, wait=20)
            g.run(900)
        regions = {
            "BG blocks 24-31": slice(probe.VRAM_BASE + 24 * 2048, probe.VRAM_BASE + 65536),
            "OBJ tiles": slice(probe.VRAM_BASE + 65536, probe.VRAM_BASE + 98304),
            "OAM": slice(3072, 4096),
        }
        lookup = function_at(ELF)
        hits, changes = Counter(), Counter()
        g.run(1)
        previous = probe.snapshot()
        ticks = 0
        marker = probe.syms["tiles_rest"]
        for frames in range(1, 601):
            g.run(1)
            raw = probe.snapshot()
            if probe.read_u16(probe.syms["s_last_place"], raw) != (5 if args.square else 1):
                raise RuntimeError("Unexpected field location")
            ticks += probe.read_u8(marker, raw) != probe.read_u8(marker, previous)
            pc = int.from_bytes(raw[probe.REG_PC_OFF:probe.REG_PC_OFF + 4], "little")
            name = lookup(pc)
            if name in ("memcpy", "memset", "__aeabi_memcpy"):
                lr, = struct.unpack_from("<I", raw, probe.REG_PC_OFF - 4)
                name += f" (LR in {lookup((lr & ~1) - 2)})"
            hits[name] += 1
            for name, region in regions.items():
                changes[name] += raw[region] != previous[region]
            previous = raw
            if args.square and ticks == 45:
                break
        if args.square and ticks != 45:
            raise RuntimeError("Square sample did not finish")
        print(f"{ticks} updates in {frames} VBlank")
        for name in regions:
            print(f"{name}: {changes[name]}/{frames} frames changed")
        print("PC regions (phase-biased samples, not CPU time)")
        for name, count in hits.most_common(10):
            print(f"{count:3d}  {name}")
    finally:
        probe.close()


if __name__ == "__main__":
    main()
