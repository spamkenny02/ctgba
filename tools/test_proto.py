"""Follow a Guardian slot 1 save to Robo using the joypad and cold reloads."""
import argparse
from pathlib import Path

import headless_test as ht
from gba_probe import GbaProbe
from test_arris import after_guardian
from test_marle_return import play
from test_sram_roundtrip import fw, get_sram, set_sram


def attack(p):
    assert fw(p, p.snapshot()) == "BattleGfxFrameWork"
    for _ in range(400):
        for token in ("a25", "100"):
            play(p, token)
            if fw(p, p.snapshot()) == "FieldFrameWork":
                return
    raise AssertionError("Battle did not end")


def route(p, sequence):
    keys = dict(u=ht.BTN_UP, d=ht.BTN_DOWN, l=ht.BTN_LEFT, r=ht.BTN_RIGHT,
                a=ht.BTN_A, b=ht.BTN_B, L=ht.BTN_L, R=ht.BTN_R, s=ht.BTN_START)
    for token in sequence.split():
        if token == "fight":
            attack(p)
        elif token.startswith("!"):
            chord = token[1:].rstrip("0123456789")
            p.gba.keys.update(keys[k] for k in chord)
            p.gba.run(int(token[1 + len(chord):]))
            p.gba.keys.clear()
        elif token.startswith("@"):
            p.gba.screenshot(token[1:] + ".png")
        else:
            play(p, token)


def check(p, label, engine, story, place=None):
    raw = p.snapshot()
    state = fw(p, raw), p.read_u8(p.syms["game"] + 1248, raw), p.read_u16(p.syms["s_last_place"], raw)
    print(label, state, flush=True)
    p.gba.screenshot(f"proto_{label}.png")
    assert state[:2] == (engine + "FrameWork", story), state
    if place is not None:
        assert state[2] == place, state
    return raw


def team(p, raw):
    game = p.syms["game"]
    assert p.read_bytes(game + 1037, 3, raw) == bytes([0, 3, 2])
    assert p.read_u8(game + 1080, raw) & 0x10  # Robo joined
    assert p.read_bytes(game + 1081 + 3 * 6, 6, raw) == bytes.fromhex("b1 c8 bb c8 00 00")


def arris(p):
    after_guardian(p)
    route(p, "A10 A30 d225 400 A1 d390 380 d510 430 a12 !db88 a12 !db95 200 a12 !db40 !ldb5 !lb140 "
             "!dlb5 !db114 !rdb5 !rb201 !drb5 !db120 !ldb9 !lb68 !dlb4 !db97 !ldb7 !lb186 !dlb6 !db35 "
             "d120 400 u180 400 !ub26 !rub5 !rb143 !urb5 !ub104 !rub6 !rb6 !rba4 800 @proto_rat A6 150 "
             "L312 D695 L72 d165 400 D615 R615 u65 !LRa24 420 D607 R664 u50 !LR20 !LRa24 420 "
             "@proto_console D609 r160 u120 400")
    check(p, "bridge", "Field", 53, 0xd7)
    route(p, "!ub195 250 fight 250 !ub190 d322 l210 !ub365 100 !urb40 !ub270 120 l70 !ub280 120 r160 "
             "!ub220 120 l120 u170 r210 90 D119 r220 100 d86 r182 u280 320 fight 240 L368 d230 r230 "
             "u220 fight 250 r190 u260 d242 r185 !ub245 180 r105 u300 l120 u220 400 d55 l106 u210 460 "
             "u130 !rb190 150 L212 u190 r220 u195 r120 u255 l185 140 d140 !lb185 !ub238 d56 !lb145 "
             "!ub235 100 !rb220 u175 380 D105 !rb140 u200 380 d47 r125 u220 400")
    check(p, "computer", "Field", 53, 0xda)
    route(p, "u210 A14 450 720 A6 430 A6 650 @lavos 1300 1400 A36 450")
    check(p, "recording", "Field", 54, 0xda)
    route(p, "d150 450 d130 l170 u120 d80 r215 d160 l170 U100 !lb210 d90 !lb170 !db250 R72 !db230 "
             "!rb220 !db170 !lb210 d180 160 !LR1400 620 d114 l130 d170 450 d170 l190 d220 U115 r160 "
             "!db170 l80 !db170 l185 140 U366 l170 400 !ub177 350 !LR1350 680 !LR1600 400 !ub164 350 "
             "!LR1730 520 l160 U133 l170 !db122 r145 !db170 l140 !db140 r114 d175 l130 d175 l120 d155 "
             "!rb95 430 d100 420 !LR1600 440 !db184 360 d44 !lb152 d260 360 R640 d195 r180 u170 430 "
             "u150 l340 480 A18 A22 350 u120 l200")
    check(p, "doan", "Field", 55, 0xd6)
    route(p, "d15 l110 u165 l170 R681 u24 a20 400 A15 r70 u50 !rb212 d225 !lb177 !db210 U289 l280 d290 "
             "l180 d315 370 l220 d145 r340 d280 270 L576 d210 r210 u175 D375 r245 d340 430")
    check(p, "outside", "World", 55)


def lab(p):
    route(p, "d120 r149 50 u360 70 l60 36 u355 35 r65 u125 35 a20 430 l32 48 u65 40 a20 430 u360 350 "
             "A10 r65 !ub260 !rb285 480 A12 380 A15 240 !ub160 !rb305 420 !ub125 !rb310 400 l55 u45 a20 "
             "550")
    check(p, "johnny", "Scene", 55, 0xdf)
    route(p, "1200 @proto_start 1980 1710 852 u96 !ub314 @proto_win")
    assert p.read_u8(p.syms["scene_result"]) == 1, "Race lost"
    route(p, "720 a45 980")
    check(p, "victory", "Field", 55, 0xe1)
    route(p, "A8 d260 100 r110 d140 450 d100 r255 d212 70 r235 d220 40 r240 d260 40 l32 48 d290 40 r80 "
             "48 d180 45 l110 u90 40 a18 420 d130 l90 34 u76 36 a18 420 l56 45 u80 45 a18 420 l12 45 "
             "u65 45")
    check(p, "entrance", "World", 55)


def proto(p):
    route(p, "a18 420 u140 l210 350 fight 280 l150 u215 340 R862 u215 400 u128 360 D585 r205 !ub235 "
             "l210 500 fight 300 d82 r210 !ub235 l210 500 D596 r205 u36 r160 !ub185 l121 440 u110 a18 "
             "420 A18 340 1250 A10 400 A6 380 A6 290 A6 270 a19 450")
    check(p, "name", "Menu", 55, 0xe2)
    route(p, "!s16 420 A15 450 A19 360 A3 400 A10 510")
    raw = check(p, "joined", "Field", 60, 0xe2)
    team(p, raw)
    assert p.read_bytes(p.syms["field_party"], 3, raw) == bytes([1, 4, 3])
    route(p, "d32 r166 d275 u30 l180 d210 U698 r190 d140 450")
    check(p, "factory", "World", 60)


def enter_factory_from_proto(p):
    # ARM offsets of game.travel.walkers[0].x and .y. Poll the actual
    # position so that audio IRQ cost does not determine where we turn.
    x = p.syms["game"] + 1198
    y = x + 2
    for button, axis, target in (
        (ht.BTN_DOWN, y, 432), (ht.BTN_RIGHT, x, 952),
        (ht.BTN_UP, y, 360), (ht.BTN_LEFT, x, 904),
        (ht.BTN_UP, y, 296), (ht.BTN_RIGHT, x, 928),
        (ht.BTN_UP, y, 288), (ht.BTN_LEFT, x, 920),
    ):
        increasing = button in (ht.BTN_DOWN, ht.BTN_RIGHT)
        p.gba.keys.add(button)
        try:
            for _ in range(500):
                p.gba.run(4)
                value = p.read_u16(axis)
                if (increasing and value >= target) or (not increasing and value <= target):
                    break
            else:
                raise AssertionError(f"Factory route stopped at {value}, expected {target}")
        finally:
            p.gba.keys.discard(button)
        p.gba.run(60)
    p.gba.tap(ht.BTN_A, hold=80, wait=1500)


def replay(data, segment, enter_factory=False):
    assert data[256:260] == b"CTS2"
    p = GbaProbe()
    try:
        p.gba.sample_endpoints_only = True
        set_sram(p.gba, data)
        play(p, "160 d10 30 a10 600")
        if segment is None:
            team(p, check(p, "reload", "World", 60))
            if enter_factory:
                # Approach the marked half-tile from the east.
                enter_factory_from_proto(p)
                team(p, check(p, "factory_entry", "Field", 60, 0xe4))
                return
            route(p, "700 d100 100 !LR40 720")
            check(p, "team", "Menu", 60)
            return
        segment(p)
        # Save using the overworld menu. Only the emulator's SRAM is modified.
        route(p, "!LR16 210 " + "r16 75 " * 5 + "a12 180 a12 150 a12 240")
        return get_sram(p.gba)
    finally:
        p.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("save", type=Path)
    parser.add_argument("--start", choices=["arris", "lab", "proto", "reload"], default="arris")
    parser.add_argument("--enter-factory", action="store_true",
                        help="Walk to Factory Ruins after the final cold reload")
    args = parser.parse_args()
    data = args.save.read_bytes()
    segments = [arris, lab, proto, None]
    for segment in segments[["arris", "lab", "proto", "reload"].index(args.start):]:
        data = replay(data, segment, args.enter_factory)
    print("[PASS] Robo restored in the active party")
