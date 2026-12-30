"""Return through Guardia and Truce Canyon with in-game saves and joypad inputs."""
import argparse
from pathlib import Path

from gba_probe import GbaProbe
from test_leene_progress import walk_to
import headless_test as ht
from test_sram_roundtrip import fw, set_sram


def play(p, sequence):
    keys = dict(u=ht.BTN_UP, d=ht.BTN_DOWN, l=ht.BTN_LEFT, r=ht.BTN_RIGHT,
                a=ht.BTN_A, b=ht.BTN_B)
    for token in sequence.split():
        if token.isdigit():
            p.gba.run(int(token))
        elif token[0] in "UDLR":
            walk_to(p, keys[token[0].lower()], int(token[1:]))
        elif token.startswith("A"):
            for _ in range(int(token[1:])):
                p.gba.tap(ht.BTN_A, hold=25, wait=100)
        else:
            p.gba.tap(keys[token[0]], hold=int(token[1:]), wait=0)


def field(p, label, place):
    raw = p.snapshot()
    p.gba.screenshot("return_" + label + ".png")
    assert fw(p, raw) == "FieldFrameWork", label
    assert p.read_u16(p.syms["s_last_place"], raw) == place, label
    return raw


def castle(p):
    # Turn at the east corridor, then climb all four staircases.
    play(p, "u120 a25 480 U520 R648 u1300 300 r120 520 u100 r110 480 "
            "u95 r110 480 u100 r110 460")
    # Approach the reunion trigger from below the bed.
    play(p, "d250 L840 d340 L680 u200 U794 L649 u80 800")
    raw = field(p, "reunion", 0x7A)
    # mGBA OAM. Marle occupies the third palette behind Lucca and Crono.
    rows = [raw[i] for i in range(0xC00, 0x1000, 8)
            if not raw[i + 1] & 2 and raw[i + 5] >> 4 == 2 and raw[i] < 80]
    assert len(rows) >= 2, f"Marle outside the upper half: {rows}"
    play(p, "A110 d210")
    raw = field(p, "party", 0x7A)
    assert p.read_u8(p.syms["game"] + 1248, raw) == 33
    assert p.read_bytes(p.syms["field_party"], 3, raw) == bytes([1, 3, 2])
    print("[PASS] Marle visible and reunited in Guardia")


def canyon(p):
    play(p, "u74 a30 590")
    field(p, "canyon", 0x70)
    play(p, "u710 L192 u850")
    assert fw(p, p.snapshot()) == "BattleGfxFrameWork"
    play(p, "A95")
    field(p, "ladder", 0x70)
    play(p, "L134 u570 r160 u280 1250")
    assert fw(p, p.snapshot()) == "BattleGfxFrameWork"
    for _ in range(400):
        play(p, "a25")
        if fw(p, p.snapshot()) == "FieldFrameWork":
            break
        play(p, "100")
        if fw(p, p.snapshot()) == "FieldFrameWork":
            break
    field(p, "bridge", 0x70)
    play(p, "A4 u300 r440 D78 r400 D218 r360 480")
    field(p, "gate", 0x71)
    flight = False
    for _ in range(220):
        play(p, "A1")
        raw = p.snapshot()
        current = fw(p, raw)
        if current == "show_flight" and not flight and sum(p.gba.last_rgb) > 0:
            flight = True
            p.gba.screenshot("return_flight.png")
        if flight and current == "FieldFrameWork" and p.read_u16(p.syms["s_last_place"], raw) == 8:
            break
    assert flight, "Return tunnel not displayed"
    play(p, "500 A18 560")
    raw = field(p, "telepod", 8)
    assert p.read_u8(p.syms["game"] + 1248, raw) == 36
    play(p, "A47")
    raw = field(p, "escort", 8)
    assert p.read_u8(p.syms["game"] + 1248, raw) == 39
    assert p.read_bytes(p.syms["field_party"], 3, raw) == bytes([3, 4, 255])
    print("[PASS] Return to the fair with Marle")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("save", type=Path)
    parser.add_argument("--canyon", action="store_true", help="start from savcanyonback.sav")
    args = parser.parse_args()
    p = GbaProbe()
    try:
        p.gba.sample_endpoints_only = True
        data = args.save.read_bytes()
        assert data[256:260] == b"CTS2"
        set_sram(p.gba, data)
        play(p, "160 d10 30 a10 600")
        assert fw(p, p.snapshot()) == "WorldFrameWork"
        if args.canyon:
            canyon(p)
        else:
            castle(p)
    finally:
        p.close()


if __name__ == "__main__":
    main()
