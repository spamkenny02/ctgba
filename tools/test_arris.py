"""Replay Lab 16 or the Guardian from a real slot 1 save with joypad input."""
import argparse
from pathlib import Path
import struct

from gba_probe import GbaProbe
import headless_test as ht
from test_marle_return import play
from test_sram_roundtrip import fw, set_sram
from test_yakra import health


def check(p, label, engine, place, story):
    raw = p.snapshot()
    state = fw(p, raw), p.read_u16(p.syms["s_last_place"], raw), p.read_u8(p.syms["game"] + 1248, raw)
    print(label, state, flush=True)
    p.gba.screenshot(f"arris_{label}.png")
    assert state == (engine, place, story), state


def encounter(p, label, place):
    check(p, label, "BattleGfxFrameWork", place, 51)
    for _ in range(400):
        play(p, "a25")
        if fw(p, p.snapshot()) == "FieldFrameWork":
            break
        play(p, "100")
        if fw(p, p.snapshot()) == "FieldFrameWork":
            break
    else:
        raise AssertionError(f"Stalled at {label}")


def lab(p):
    play(p, "u180 30 r90 u140 40 r40 u135 40 a20 500")
    check(p, "lab16", "FieldFrameWork", 0xd4, 51)
    play(p, "u180 l120 u360 r120 u315 r275 u110 r240 d95 r320 u430 u660 L391 u76 l285 d275 l340 500")
    encounter(p, "octopods", 0xd4)
    play(p, "450 u220 l86 u405 d70 r1060 420 d75 r242 d480 U787 r398 u320")
    encounter(p, "mutant1", 0xd5)
    play(p, "410 u95 r160 u280 u180 470")
    encounter(p, "mutant2", 0xd5)
    play(p, "410 u220 580")
    check(p, "lab_exit", "WorldFrameWork", 0xd5, 51)
    play(p, "u56 r300 d112 r88 d180 l110 32 l5 26 l5 26 u106 45 a18 450 "
            "l40 32 u66 42 a20 500 r8 36 u60 40")
    check(p, "outside", "WorldFrameWork", 0xd5, 51)
    play(p, "a20 500")
    check(p, "arrival", "FieldFrameWork", 0xd6, 51)


def approach(p):
    play(p, "a20 500")
    check(p, "entrance", "FieldFrameWork", 0xd6, 51)
    play(p, "u490 310 d36 l155 d180 l200 u195 r200 u180 D295 R728 u220 390 "
            "r430 u260 310 D272 r164 u326 280 d16 l345 350 A17")
    check(p, "doan", "FieldFrameWork", 0xd6, 52)
    play(p, "l425 u38 l450 d50 l295 u24 A3 R681 u24 a20 400")
    check(p, "enertron", "FieldFrameWork", 0xd6, 52)
    play(p, "A15 d98 r220 U135 r100 d188 r145 d185 240 U205 r58 d210 420 A20 d180 450")
    check(p, "below", "FieldFrameWork", 0xd8, 53)
    play(p, "d155 l410 R626 u320 l180 u155 440 D615 l225 u195 450")
    check(p, "rafters", "FieldFrameWork", 0xdd, 53)
    play(p, "U695 R312 U519 R408 U327 L312 u380 D327 L72 U135 R312 u280 530 u550 A7 850")
    check(p, "guardian", "BattleGfxFrameWork", 0xdb, 53)
    raw = p.snapshot()
    hp = health(p, raw)
    assert hp[:4] == [148, 140, 120, 1200] and hp[7:9] == [200, 200], hp
    # The low panel used to cover all three members. Include the active marker.
    for bank in (5, 6, 7, 8):
        parts = [(x & 511, y & 255) for y, x, tile, _ in struct.iter_unpack("<4H", raw[0xc00:0x1000])
                 if not y & 512 and tile >> 12 == bank]
        assert len(parts) == 4 and all(x <= 224 and y <= 96 for x, y in parts), (bank, parts)


def guardian(p):
    gold = p.syms["game"] + 1132
    before = p.read_u32(gold)
    previous = None
    limit = 0
    for step in range(3200):
        raw = p.snapshot()
        hp = health(p, raw)
        if fw(p, raw) == "FieldFrameWork":
            assert any(hp[:3]) and not any(hp[3:]), hp
            break
        assert fw(p, raw) == "BattleGfxFrameWork", hp
        bits = any(hp[7:9])
        if bits != previous:
            print(step, "bits", bits, hp, flush=True)
            previous = bits
        # Do not queue another attack as the satellites are about to return.
        if bits:
            limit = 645 if hp[3] == 1200 else max(0, hp[3] - 480)
        targets = p.read_bytes(p.syms["battle_targets"], 22, raw)
        key = ht.BTN_A
        if not bits and 0 < hp[3] <= limit:
            key = ht.BTN_B
        elif targets[0]:
            goal = next((i for i in (7, 8, 3) if hp[i] and i in targets[9:21]), None)
            if goal == 3 and bits:
                key = ht.BTN_B
            elif goal is not None and targets[21] != goal:
                key = ht.BTN_RIGHT
        p.gba.tap(key, hold=12, wait=28)
    else:
        raise AssertionError(f"Guardian timeout: {hp}")
    p.gba.run(350)
    reward = p.read_u32(gold) - before
    print("Guardian defeated", hp, reward, flush=True)
    p.gba.screenshot("arris_victory.png")
    assert reward == 1000, reward
    assert p.read_u8(p.syms["field_party"] + 20), "No field control after Guardian"


def after_guardian(p):
    # Return from the save point through the boss room to the food store.
    check(p, "restored", "FieldFrameWork", 0xd6, 53)
    play(p, "120 d108 r170 u160 D135 R732 D205 R780 d240 470 d155 l410 "
            "R626 u320 l180 u155 440 D615 l225 u195 450")
    check(p, "return_beams", "FieldFrameWork", 0xdd, 53)
    play(p, "U695 R312 U519 R408 U327 L72 U135 R312 u280 530")
    check(p, "empty_arena", "FieldFrameWork", 0xdb, 53)
    play(p, "u550 500")
    check(p, "store", "FieldFrameWork", 0x158, 53)


def replay(p, save, from_bangor, after):
    data = save.read_bytes()
    assert data[256:260] == b"CTS2"
    p.gba.sample_endpoints_only = True
    set_sram(p.gba, data)
    play(p, "160 d10 30 a10 600")
    if after:
        return after_guardian(p)
    check(p, "continue", "WorldFrameWork", 0xffff, 51)
    assert p.read_bytes(p.syms["world_map"], 2) == bytes([2, 1])
    if from_bangor:
        lab(p)
    else:
        approach(p)
        guardian(p)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("save", type=Path)
    route = parser.add_mutually_exclusive_group()
    route.add_argument("--after", action="store_true", help="Check that Guardian stays defeated after reload")
    route.add_argument("--lab", action="store_true", help="Travel from Bangor to Arris instead")
    args = parser.parse_args()
    probe = GbaProbe()
    try:
        replay(probe, args.save, args.lab, args.after)
        print("[PASS] Arris Dome route")
    finally:
        probe.close()
