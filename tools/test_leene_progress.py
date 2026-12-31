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


def walk_to(p, button, target):
    """Release on a world coordinate instead of a fixed display frame."""
    horizontal = button in (ht.BTN_LEFT, ht.BTN_RIGHT)
    xy = None
    p.gba.keys.add(button)
    try:
        for _ in range(5000):
            p.gba.run(1)
            raw = p.snapshot()
            if framework(p, raw) != "FieldFrameWork":
                continue
            leader = p.read_u8(p.syms["field_party"], raw)
            if leader >= 64:
                continue
            obj = p.syms["field_objects"] + 96 * leader
            xy = p.read_u16(obj + (14 if horizontal else 16), raw) >> 4
            if xy == target:
                return
        raise AssertionError(f"Missed {target}, last coordinate {xy}")
    finally:
        p.gba.keys.discard(button)


def enter_square(p):
    """Walk from the house to Leene Square after naming."""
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
    return raw


def naming_taps(p, label, taps, hold, wait, settle=0):
    """Preserve the route's A taps while sampling the first menu upload."""
    g = p.gba
    entered = None
    visible = None
    half = p.syms["s_half"]
    previous = p.read_u8(half)
    period = hold + wait
    limit = taps * period
    for frame in range(limit + settle):
        if frame < limit and frame % period < hold:
            g.keys.add(ht.BTN_A)
        else:
            g.keys.discard(ht.BTN_A)
        g.run(1)
        raw = p.snapshot()
        current = p.read_u8(half, raw)
        if entered is None and framework(p, raw) == "MenuFrameWork":
            entered = frame
            if settle:
                limit = (frame // period + 1) * period
        if entered is not None and frame - entered < 180:
            age = frame - entered
            assert current != previous, (label, "audio page stalled", age)
            darkness = struct.unpack_from("<H", raw, 0x454)[0]
            if age == 27:
                g.screenshot(f"naming_{label}_upload.png")
            if age > 0 and visible is None:
                if darkness == 16:
                    assert not any(g.last_rgb), (label, "visible during upload", age)
                elif any(g.last_rgb):
                    visible = age
                    assert age > 27, (label, "premature reveal", age)
            if age == 179:
                assert visible is not None and any(g.last_rgb) and darkness == 0, (label, visible, darkness)
                g.screenshot(f"naming_{label}_ready.png")
                print(f"[PASS] {label} fade visible at +{visible}, 180 audio page changes")
        previous = current
        if frame + 1 == limit + settle:
            break
    assert entered is not None and frame - entered >= 179, (label, "naming transition missing")


def main(north_gate=False, canyon=False):
    p = GbaProbe()
    p.gba.sample_endpoints_only = canyon  # The audio page check uses RAM, without collecting samples.
    try:
        p.gba.run(160)
        p.gba.tap(ht.BTN_A, hold=6, wait=20)
        p.gba.run(500)
        naming_taps(p, "Lucca", 40, 12, 45, settle=240)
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
        raw = enter_square(p)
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
            for button, target in ((ht.BTN_UP, 567), (ht.BTN_LEFT, 359),
                                   (ht.BTN_UP, 500), (ht.BTN_RIGHT, 385),
                                   (ht.BTN_UP, 297)):
                walk_to(p, button, target)
                p.gba.run(20)
            raw = p.snapshot()
            assert framework(p, raw) == "FieldFrameWork"
            assert p.read_u16(p.syms["s_last_place"], raw) == 0x1B7
            assert p.read_u8(p.syms["field_party"] + 20, raw)
            leader = p.read_u8(p.syms["field_party"], raw)
            obj = p.syms["field_objects"] + 96 * leader
            y = p.read_u16(obj + 16, raw) >> 4
            # Allow for variable load time, keeping the same progress threshold.
            for _ in range(10):
                if y < 300:
                    break
                p.gba.tap(ht.BTN_UP, hold=6, wait=0)
                y = p.read_u16(obj + 16, p.snapshot()) >> 4
            assert y < 300, f"Leader still blocked at the northern stairs: y={y}"
            p.gba.screenshot("leene_progress_north_gate.png")
            print(f"[PASS] Natural stairs transition -> Place 0x1B7, leader past former blockage (y={y})")
        if canyon:
            check_canyon(p)
    finally:
        p.close()



def check_canyon(p):
    """Natural inputs only. Uppercase directions stop at the specified pixel."""
    buttons = dict(u=ht.BTN_UP, d=ht.BTN_DOWN, l=ht.BTN_LEFT, r=ht.BTN_RIGHT,
                   a=ht.BTN_A, s=ht.BTN_START)

    def play(sequence):
        # Lowercase = hold for N hardware frames, bare number = wait.
        # Uppercase A repeats a dialogue tap (25 down, 100 up) N times.
        for token in sequence.split():
            if token == "next":
                for _ in range(120):
                    if p.read_u8(p.syms["field_party"] + 20):
                        break
                    p.gba.tap(ht.BTN_A, hold=25, wait=100)
                else:
                    raise AssertionError("Dialogue did not finish")
            elif token.isdigit():
                p.gba.run(int(token))
            elif token[0] in "UDLR":
                walk_to(p, buttons[token[0].lower()], int(token[1:]))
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
    play("U216 100 l50 370 A34 R429 R441 U173 a30 390 "
         "R489 U164 a25 410 L432 D213 a25 500")
    naming_taps(p, "Marle", 42, 25, 100)
    check("naming", 0x1B7, "MenuFrameWork")
    play("s35 250 A12 L373 "
         "D456 L375 D484 a25 490 L343 D509 D517 a30 600")
    raw = check("fountain", 5)
    assert p.read_u8(p.syms["dialogue"], raw), "Missed the girl at the fountain"
    # Talk to the girl and wait at the candy stand.
    play("next U487 R391 U293 a25 180 U254 R443 U111 "
         "a30 610 D155 L396 U68 570 u570 740 a30 5900 A18 u1190 "
         "600 D148 L397 U191 500")
    check("exhibit", 8)
    play("U131 A17 L82 u210 a35 350 A25 D138 L47 a25 300 A8 "
         "D138 R71 u530 1820 A21")
    check("right_pod", 8)
    play("A22 D153 L107 d175 a35 460 R125 a35 400 d38 a35 460 A249 L72 u310 100 A4")
    check("pendant", 8)
    # Sample during the flight instead of assuming a fixed number of taps.
    for step in range(800):
        play("a25" if step % 5 == 0 else "25")
        if framework(p, p.snapshot()) == "show_flight":
            break
    else:
        raise AssertionError("Pendant did not trigger FieldTunnel")

    iris = False
    full = None
    changed = False
    for _ in range(900):
        p.gba.run(8)
        raw = p.snapshot()
        current = framework(p, raw)
        assert current != "SceneFrameWork", "Unexpected Scene warp"
        if current == "FieldFrameWork":
            break
        if current != "show_flight":
            continue
        display = struct.unpack_from("<H", raw, 0x400)[0]
        rgb = p.gba.last_rgb
        if display == 0x2501 and not iris and any(rgb) and not any(rgb[:720]):
            p.gba.screenshot("canyon_iris.png")
            iris = True
        if display == 0x0501 and any(rgb[:720]):
            if full is None:
                full = bytes(rgb)
                p.gba.screenshot("canyon_tunnel.png")
            elif rgb != full:
                changed = True
    assert iris and changed, (iris, changed)
    for _ in range(200):
        p.gba.run(8)
        if any(p.gba.last_rgb):
            break
    check("arrival", 0x71)
    # One normal tap into the drop. The native priorities are still zero,
    # but all three visible objects must already draw above the grass.
    play("A1")
    raw = check("landing", 0x71)
    leader = p.read_u8(p.syms["field_party"], raw)
    obj = p.syms["field_objects"] + 96 * leader
    assert p.read_u8(obj + 43, raw) == p.read_u8(obj + 44, raw) == 0
    # mGBA OAM starts at 0xC00. Four leader parts, eight per gate half.
    attrs = [struct.unpack_from("<H", raw, 0xC04 + i * 8)[0] for i in range(20)]
    assert {a >> 12 for a in attrs} == {0, 1, 2}
    assert all((a >> 10) & 3 == 1 for a in attrs), attrs
    for _ in range(130):
        raw = p.snapshot()
        if framework(p, raw) == "BattleGfxFrameWork":
            break
        play("A1")
    for _ in range(500):
        p.gba.run(10)
        raw = p.snapshot()
        if struct.unpack_from("<4H", raw, p.VRAM_BASE + 22 * 2048 + 68) == (
                0xE0A0, 0xE0CD, 0xE0CD, 0xE0E8):
            p.gba.run(30)
            break
    raw = check("commands", 0x71, "BattleGfxFrameWork")
    # BG2/SBB22, row 1. Confirm the command is visible before checking the
    # full tail reserved for English enemy names.
    row = struct.unpack_from("<12H", raw, p.VRAM_BASE + 22 * 2048 + 64)
    assert row[2:6] == (0xE0A0, 0xE0CD, 0xE0CD, 0xE0E8), row
    assert row[7:12] == (0xE0FF,) * 5, row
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
