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


def main(north_gate=False):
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
        if north_gate:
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
    finally:
        p.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--north-gate", action="store_true", help="Continue naturally through the northern stairs")
    main(parser.parse_args().north_gate)
