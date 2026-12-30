"""From the 1000 AD fair save to Guardia prison, with standard joypad input."""
import argparse
from pathlib import Path
import struct

from gba_probe import GbaProbe
import headless_test as ht
from test_marle_return import play
from test_sram_roundtrip import fw, set_sram


def replay(p, save, escape=False):
    data = save.read_bytes()
    assert data[256:260] == b"CTS2", "Expected the slot 1 save outside the fair"
    g = p.gba
    g.sample_endpoints_only = True
    set_sram(g, data)
    story = p.syms["game"] + 1248
    place = p.syms["s_last_place"]
    party = p.syms["field_party"]

    def check(label, engine, location, chapter):
        r = p.snapshot()
        g.screenshot(f"trial_{label}.png")
        got = fw(p, r), p.read_u16(place, r), p.read_u8(story, r)
        print(label, got, flush=True)
        assert got == (engine, location, chapter), label

    play(p, "160 d10 30 a10 600")
    check("fair", "WorldFrameWork", 0xffff, 39)
    for direction, steps in zip("dldldlulu", (2, 2, 4, 2, 5, 10, 4, 5, 5)):
        for _ in range(steps):
            play(p, direction + "4 24")
    play(p, "a24 520")
    check("forest", "FieldFrameWork", 0x13, 39)
    play(p, "u440 r490 u640 r115 u125 l328 u200 L150 u340 260")
    check("hetake", "BattleGfxFrameWork", 0x13, 39)
    play(p, "A130")
    check("clearing", "FieldFrameWork", 0x13, 39)
    play(p, "r110 u210 d54 r300 u250 l86 u320 300")
    check("world", "WorldFrameWork", 0x13, 39)
    for _ in range(6):
        play(p, "u4 24")
    play(p, "a25 600")
    check("arrest", "FieldFrameWork", 0x15, 39)

    # The castle and flashbacks use wide maps. The courtroom is only
    # 256x512. During loading, the old scroll must not expose new tiles.
    seen = set()
    masked = 0
    for tap in range(320):
        g.tap(ht.BTN_A, hold=25, wait=100)
        r = p.snapshot()
        if fw(p, r) != "FieldFrameWork":
            continue
        here = p.read_u16(place, r)
        x, y = struct.unpack_from("<HH", r, 0x410)
        dark = struct.unpack_from("<H", r, 0x454)[0]
        if (p.read_bytes(p.syms["field_map"], 2, r) == bytes([16, 32])
                and here in (0x15, 0x1b7) and x > 16):
            assert dark == 16 and not any(g.last_rgb), ("exposed map upload", tap, x, y, dark)
            masked += 1
        if dark == 0 and here not in seen:
            seen.add(here)
            g.screenshot(f"trial_map_{here:03x}.png")
            print(tap, hex(here), p.read_u8(story, r), flush=True)
        if here == 0x47 and dark == 0 and p.read_u8(party + 20, r):
            break
    assert {0x1b, 0x1b7, 0x1d, 0x47} <= seen, seen
    assert masked > 0, "No courtroom upload sampled"
    check("cell", "FieldFrameWork", 0x47, 45)
    assert p.read_u8(party + 20), "Control not restored in prison"
    print(f"[PASS] Trial and prison, {masked} masked upload samples")

    if escape:
        # Wait for Lucca instead of provoking the guards at the cell door.
        play(p, f"A{398 - (tap + 1)}")
        check("rescue", "FieldFrameWork", 0x1e, 46)
        play(p, "d52 l130 d170 350 r58 d120 400 d72 l130 A2 r116 d410 l1150 350")
        # Sample the guard before faster battles can finish between checks.
        for taps in range(91):
            if fw(p, p.snapshot()) == "BattleGfxFrameWork":
                play(p, "250")
                break
            play(p, "A1")
        check("guard", "BattleGfxFrameWork", 0x48, 46)
        # With the menu above the fight, Crono's feet used to be at y=175.
        raw = p.snapshot()
        rows = [raw[i] for i in range(0xc00, 0x1000, 8)
                if not raw[i + 1] & 2 and raw[i + 5] >> 4 == 5]
        assert rows and max(rows) + 16 <= 160, rows
        play(p, f"A{91 - taps} R512 u410 l650 200 l25 A3 d58 l260 340 A4 d35 l310 350 "
                "u40 l230 350 l1540 400 l206 u240 r395 370")
        check("shields", "BattleGfxFrameWork", 0x48, 46)
        play(p, "A320 u170 r470 370 r260 u300 l290 400")
        check("office", "FieldFrameWork", 0x1d, 46)
        print("[PASS] Lucca rescue, prison guard, Blue Shields and supervisor's office")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("save", type=Path)
    parser.add_argument("--escape", action="store_true", help="Continue to the prison office")
    args = parser.parse_args()
    probe = GbaProbe()
    try:
        replay(probe, args.save, args.escape)
    finally:
        probe.close()
