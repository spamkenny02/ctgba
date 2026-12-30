"""Benchmark uninstrumented GBA ROMs with matching ELF files in mGBA."""
import argparse
from collections import Counter
import hashlib
import struct
from pathlib import Path

from gba_probe import GbaProbe
import headless_test as ht
from test_sram_roundtrip import fw, reach_free_house


def check_cached_tiles(p, raw):
    """Independently repack each cached 16x16 sprite, including flipped tiles."""
    if "s_sprite_cache" not in p.syms:
        return 0
    cache = p.read_bytes(p.syms["s_sprite_cache"], 128 * 8, raw)
    rom = p.gba.rom_data
    checked = 0
    for slot, (figure, part) in enumerate(struct.iter_unpack("<II", cache)):
        if not figure:
            continue
        indices = struct.unpack_from("<4H", rom, part - 0x08000000 + 2)
        for i, index in enumerate(indices):
            source = figure - 0x08000000 + (index & 0x7ff) * 64
            dest = p.VRAM_BASE + 65536 + slot * 128 + i * 32
            pixels = rom[source:source + 64]
            if index & 0x4000:
                pixels = b"".join(pixels[j:j + 8][::-1] for j in range(0, 64, 8))
            packed = bytes((a & 15) | ((b & 15) << 4)
                           for a, b in zip(pixels[::2], pixels[1::2]))
            assert packed == raw[dest:dest + 32], (slot, i, index)
            checked += 1
    return checked


def measure(path, walk, square=False, delay=0):
    p = GbaProbe(path.with_suffix(".gba"), path.with_suffix(".elf"))
    try:
        g = p.gba
        g.sample_endpoints_only = True
        if walk:
            reach_free_house(p)
            if square:
                from test_leene_progress import enter_square
                enter_square(p)
            if delay:
                g.run(delay)
            g.keys.add(ht.BTN_UP if square else ht.BTN_DOWN)
        else:
            g.run(210)
            for _ in range(2):
                g.tap(ht.BTN_A, hold=6, wait=20)
            g.run(1500 + delay)

        # FieldFrameWork toggles this once per update. Each update waits
        # for at least one VBlank, so sampling at every VBlank catches all.
        addr = p.syms["tiles_rest"]
        raw = p.snapshot()
        previous = p.read_u8(addr, raw)
        ticks = 45 if walk else 300
        start = None
        intervals = []
        count = 0
        checked = 0
        trace = hashlib.sha256()
        scroll = hashlib.sha256()
        rgb = hashlib.sha256()
        bg = hashlib.sha256()
        sprites = hashlib.sha256()
        last = None
        for frame in range(1, (ticks + 10) * 20):
            before_tick = raw
            g.run(1)
            raw = p.snapshot()
            current = p.read_u8(addr, raw)
            if current == previous:
                continue
            previous = current
            assert fw(p, raw) == "FieldFrameWork"
            assert p.read_u16(p.syms["s_last_place"], raw) == (5 if square else 1)
            leader = p.read_u8(p.syms["field_party"], raw)
            xy = p.read_bytes(p.syms["field_objects"] + 96 * leader + 14, 4, raw)
            if start is None:
                # Synchronize to the first actual step, excluding input latency.
                if not walk or (last is not None and last != xy):
                    start = previous_frame = frame
                last = xy
                continue
            if walk:
                assert xy != last, "Walking stopped early"
            last = xy
            # The toggle precedes OBJ uploads. At the next VBlank the CPU
            # may still be packing a sprite. Check the completed prior list.
            checked += check_cached_tiles(p, before_tick)
            trace.update(xy)
            scroll.update(before_tick[0x410:0x418])
            rgb.update(g.last_rgb)
            bg.update(before_tick[p.VRAM_BASE + 24 * 2048:p.VRAM_BASE + 65536])
            sprites.update(before_tick[p.VRAM_BASE + 65536:p.VRAM_BASE + 98304])
            intervals.append(frame - previous_frame)
            previous_frame = frame
            count += 1
            if count == ticks:
                break
        assert count == ticks
        elapsed = frame - start
        name = "square" if square else ("walk" if walk else "idle")
        print(f"{path.name} {name}: {ticks} ticks / {elapsed} VBlank, "
              f"{ticks * 16777216 / 280896 / elapsed:.2f} Hz, "
              f"path {trace.hexdigest()[:12]}, scroll {scroll.hexdigest()[:12]}, RGB {rgb.hexdigest()[:12]}", flush=True)
        print(f"BG {bg.hexdigest()[:12]} OBJ {sprites.hexdigest()[:12]}")
        if "s_sprite_cache" in p.syms:
            assert checked > 0
            print(f"{checked} cached tiles verified")
        print(f"VBlank intervals: {dict(sorted(Counter(intervals).items()))}")
        g.screenshot(f"bench_{name}_{path.name}.png")
        return intervals, (trace.hexdigest(), scroll.hexdigest(), bg.hexdigest())
    finally:
        p.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="ROM and ELF path without extension")
    parser.add_argument("--square", action="store_true", help="Walk north at Leene Square only")
    parser.add_argument("--delay", type=int, default=0, help="Extra VBlanks before sampling or walking")
    parser.add_argument("--series", action="store_true", help="Five matched starts per scene")
    args = parser.parse_args()
    if args.series:
        if args.square or args.delay:
            parser.error("--series covers all scenarios and delays")
        from statistics import median
        for scene, walk, square in (("idle", False, False), ("walk", True, False), ("square", True, True)):
            durations = []
            paths = set()
            # Later starts can put the moving NPC directly in the exit path.
            delays = (0, 1, 2, 5, 10) if scene == "walk" else (0, 5, 10, 15, 20)
            for delay in delays:
                print(f"Delay {delay}", flush=True)
                samples, path = measure(args.build, walk, square, delay)
                durations.extend(samples)
                paths.add(path)
            total = sum(durations)
            size = len(durations)
            p95 = sorted(durations)[(95 * size - 1) // 100]
            print(f"SUMMARY {scene} {size} ticks / {total} VBlank "
                  f"{size * 16777216 / 280896 / total:.3f} Hz "
                  f"median={median(durations)} p95={p95} paths={len(paths)}", flush=True)
    elif args.square:
        measure(args.build, True, square=True, delay=args.delay)
    else:
        for moving in (False, True):
            measure(args.build, moving, delay=args.delay)
