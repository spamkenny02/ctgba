"""Natural new-game input path to Leene Square, without memory/state edits.

ARM offsets were measured from the native headers. The test enters one letter
in Lucca's naming menu. It does not write SRAM or force a place/battle request.
"""
import argparse
import struct
from gba_probe import GbaProbe
import headless_test as ht


def framework(p, raw):
    pointer = p.read_u32(p.syms["s_cur_framework"], raw)
    if not pointer:
        return "NULL"
    run = struct.unpack_from("<I", p.gba.rom_data, pointer - 0x08000000)[0] & ~1
    return p.addr_to_sym.get(run, hex(run))


def main(north_gate=False, canyon=False):
    p = GbaProbe()
    try:
        p.gba.run(160)
        p.gba.tap(ht.BTN_A, hold=6, wait=20)
        p.gba.run(500)
        for _ in range(40):
            if framework(p, p.snapshot()) == "MenuFrameWork":
                break
            p.gba.tap(ht.BTN_A, hold=12, wait=45)
        else:
            raise AssertionError("Naming menu not reached")
        # The framework is installed before the naming screen's opening fade
        # finishes. Wait for its keyboard to accept confirmation.
        p.gba.run(240)
        p.gba.tap(ht.BTN_A, hold=30, wait=30)
        p.gba.tap(ht.BTN_START, hold=30, wait=180)
        for _ in range(80):
            raw = p.snapshot()
            if (framework(p, raw) == "FieldFrameWork" and
                    p.read_u8(p.syms["field_party"] + 20, raw) and
                    p.read_u8(p.syms["dialogue"], raw) == 0):
                break
            if framework(p, raw) == "MenuFrameWork":
                p.gba.tap(ht.BTN_A, hold=30, wait=30)
                p.gba.tap(ht.BTN_START, hold=30, wait=120)
            elif p.read_u8(p.syms["dialogue"], raw):
                p.gba.tap(ht.BTN_A, hold=30, wait=90)
            else:
                p.gba.run(30)
        else:
            p.gba.screenshot("leene_progress_naming_failure.png")
            print("Naming failure", framework(p, raw), "dialogue",
                  p.read_u8(p.syms["dialogue"], raw), flush=True)
            raise AssertionError("Field control not restored after naming")
        p.gba.keys.add(ht.BTN_DOWN)
        for _ in range(100):
            p.gba.run(12)
            if framework(p, p.snapshot()) == "WorldFrameWork":
                break
        p.gba.keys.discard(ht.BTN_DOWN)
        p.gba.run(120)
        assert framework(p, p.snapshot()) == "WorldFrameWork"
        # Walk around Truce's buildings to the marked entrance, not merely
        # the centre of its 16-pixel exit square.
        route = [ht.BTN_UP, ht.BTN_LEFT, ht.BTN_LEFT, ht.BTN_UP,
                 ht.BTN_LEFT, ht.BTN_LEFT, ht.BTN_UP, ht.BTN_UP,
                 ht.BTN_UP, ht.BTN_UP, ht.BTN_RIGHT, ht.BTN_RIGHT, ht.BTN_UP]
        for button in route:
            p.gba.tap(button, hold=4, wait=24)
        p.gba.tap(ht.BTN_A, hold=30, wait=480)
        raw = p.snapshot()
        assert framework(p, raw) == "FieldFrameWork"
        assert p.read_u16(p.syms["s_last_place"], raw) == 5
        # Verify the leader is in the viewport using the hardware scroll ring.
        leader = p.read_u8(p.syms["field_party"], raw)
        assert leader < 64
        obj = p.syms["field_objects"] + 96 * leader
        x = p.read_u16(obj + 14, raw) >> 4
        y = p.read_u16(obj + 16, raw) >> 4
        sx, sy = struct.unpack_from("<HH", raw, 0x410)
        assert (x - sx) & 511 < 240, "Leader outside horizontal viewport"
        assert (y - sy) & 511 < 160, "Leader outside vertical viewport"
        p.gba.screenshot("leene_progress_natural.png")
        print(f"[PASS] New game -> naming -> House exit -> World -> Place 5, leader ({x}, {y}) visible")
        if north_gate or canyon:
            # Around the fountain and the tent, then up the stairs into 0x1B7.
            # Places above 255 previously read past the narrow-screen side
            # table and got stuck drawing invalid desktop border data.
            for button, frames in ((ht.BTN_UP, 1200), (ht.BTN_LEFT, 270),
                                   (ht.BTN_UP, 600), (ht.BTN_RIGHT, 270),
                                   (ht.BTN_UP, 1400)):
                p.gba.tap(button, hold=frames, wait=20)
            raw = p.snapshot()
            assert framework(p, raw) == "FieldFrameWork"
            assert p.read_u16(p.syms["s_last_place"], raw) == 0x1B7
            assert p.read_u8(p.syms["field_party"] + 20, raw)
            leader = p.read_u8(p.syms["field_party"], raw)
            obj = p.syms["field_objects"] + 96 * leader
            y = p.read_u16(obj + 16, raw) >> 4
            assert y < 300, f"Leader still blocked at the northern stairs: y={y}"
            p.gba.screenshot("leene_progress_north_gate.png")
            print(f"[PASS] Natural stairs transition -> Place 0x1B7, leader past former blockage (y={y})")
        if canyon:
            check_canyon(p)
    finally:
        p.close()



def check_canyon(p):
    """Fixed button timings for the Linux build. No writes or savestate loads."""
    buttons = dict(u=ht.BTN_UP, d=ht.BTN_DOWN, l=ht.BTN_LEFT, r=ht.BTN_RIGHT,
                   a=ht.BTN_A, s=ht.BTN_START)

    def play(sequence):
        # Lowercase = hold for N hardware frames, bare number = wait.
        # Uppercase A repeats a dialogue tap (25 down, 100 up) N times.
        for token in sequence.split():
            if token.isdigit():
                p.gba.run(int(token))
            elif token.startswith("A"):
                for _ in range(int(token[1:])):
                    p.gba.tap(ht.BTN_A, hold=25, wait=100)
            else:
                p.gba.tap(buttons[token[0]], hold=int(token[1:]), wait=0)

    def check(label, place, expected="FieldFrameWork"):
        raw = p.snapshot()
        current = framework(p, raw)
        actual = p.read_u16(p.syms["s_last_place"], raw)
        p.gba.screenshot(f"canyon_{label}.png")
        assert (actual, current) == (place, expected), (label, hex(actual), current)
        return raw

    # Bump, recover pendant, return it and name Marle.
    play("u460 100 r100 370 A32 r400 a25 180 r310 u290 a30 160 u120 a35 180 "
         "d430 l330 a35 400 d30 a35 380 A33")
    check("naming", 0x1B7, "MenuFrameWork")
    play("s35 250 A11 l170 d1050 d740 l260 d180 a25 460")
    check("fountain", 5)
    # Talk to the girl and wait at the candy stand.
    play("A16 u175 r245 u1080 a25 160 u180 r250 u1500 u1580 250 a30 3000 "
         "3100 l250 u1050 A15 950 d115 l255 u1000 260 l110 u880 260")
    check("exhibit", 8)
    play("u320 A17 l285 u180 a35 350 A25 u180 280 d125 r165 u250 670 A29")
    check("right_pod", 8)
    play("d430 l325 d120 a35 300 r65 a35 400 A218 l135 u320 100")
    check("pendant", 8)
    for label, sequence in (("tunnel_start", "A91"), ("tunnel_end", "A26")):
        play(sequence)
        check(label, 0x71, "show_flight")
        assert not any(p.gba.last_rgb), f"Unexpected pixels in {label}"
    play("A8")
    check("landing", 0x71)
    play("A24 1960")
    raw = check("commands", 0x71, "BattleGfxFrameWork")
    # BG2/SBB22, row 1. Confirm the command is visible before checking the
    # last two cells previously occupied by the enemy name.
    row = struct.unpack_from("<9H", raw, p.VRAM_BASE + 22 * 2048 + 64)
    assert row[2:6] == (0xE0A0, 0xE0CD, 0xE0CD, 0xE0E8), row
    assert row[7:9] == (0xE0FF, 0xE0FF), row
    # Both rows of the message canvas used to overwrite font tiles in CBB2.
    # Follow the HP changes without depending on the exact damage rolled.
    digits = p.VRAM_BASE + 2 * 16384 + 0x73 * 32
    font = raw[digits:digits + 10 * 32]
    hp_addr = p.syms["fighters"] + 2
    hp = p.read_u16(hp_addr, raw)
    saw_damage = False
    for turn in range(260):
        p.gba.tap(ht.BTN_A, hold=25, wait=100)
        raw = p.snapshot()
        if framework(p, raw) == "FieldFrameWork":
            break
        assert framework(p, raw) == "BattleGfxFrameWork"
        assert raw[digits:digits + len(font)] == font, f"Digit tiles modified at tap {turn}"
        if turn == 0:
            p.gba.screenshot("canyon_target.png")
        current = p.read_u16(hp_addr, raw)
        if current < hp:
            saw_damage = True
            p.gba.screenshot(f"canyon_hp_{current}.png")
        hp = current
    else:
        raise AssertionError("First battle did not return to Field")
    assert saw_damage and hp > 0
    check("return", 0x71)
    print(f"[PASS] Natural tunnel and battle, clean Att., stable digits, Field return at {hp} HP")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--north-gate", action="store_true", help="Continue naturally through the northern stairs")
    parser.add_argument("--canyon", action="store_true", help="Continue to the first natural Blue Imp battle")
    args = parser.parse_args()
    main(args.north_gate, args.canyon)
