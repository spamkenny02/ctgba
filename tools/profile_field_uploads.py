"""Sample the house scene at frame boundaries. Deltas are not write counts."""
from bisect import bisect_right
from collections import Counter

from gba_probe import GbaProbe
from headless_test import BTN_A


def main():
    probe = GbaProbe()
    try:
        g = probe.gba
        g.sample_endpoints_only = True
        g.run(210)
        for _ in range(2):
            g.tap(BTN_A, hold=6, wait=20)
        g.run(900)
        regions = {
            "BG blocks 24-31": slice(probe.VRAM_BASE + 24 * 2048, probe.VRAM_BASE + 65536),
            "OBJ tiles": slice(probe.VRAM_BASE + 65536, probe.VRAM_BASE + 98304),
            "OAM": slice(3072, 4096),
        }
        symbols = sorted(probe.addr_to_sym)
        hits, changes = Counter(), Counter()
        g.run(1)
        previous = probe.snapshot()
        for _ in range(600):
            g.run(1)
            raw = probe.snapshot()
            if probe.read_u16(probe.syms["s_last_place"], raw) != 1:
                raise RuntimeError("Expected Crono's house")
            pc = int.from_bytes(raw[probe.REG_PC_OFF:probe.REG_PC_OFF + 4], "little")
            index = bisect_right(symbols, pc) - 1
            hits[probe.addr_to_sym[symbols[index]] if index >= 0 else "unknown"] += 1
            for name, region in regions.items():
                changes[name] += raw[region] != previous[region]
            previous = raw
        for name in regions:
            print(f"{name}: {changes[name]}/600 frames changed")
        print("Nearest preceding PC symbols (phase-biased samples, not CPU time)")
        for name, count in hits.most_common(10):
            print(f"{count:3d}  {name}")
    finally:
        probe.close()


if __name__ == "__main__":
    main()
