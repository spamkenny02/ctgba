"""Exercise a supplied Truce Canyon diagnostic ROM and its matching ELF.

Fixture contract: initialized new game, Place 0x71, forced battle request with
one separated enemy in slot 3, diag_prepare_result set by the prepare wrapper.
This verifies the native battle/return path, not a natural chapter encounter.
No savestate edits or direct memory writes are used.
"""
import argparse
from pathlib import Path

from gba_probe import GbaProbe
import headless_test as ht


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path)
    parser.add_argument("elf", type=Path)
    args = parser.parse_args()
    p = GbaProbe(args.rom, args.elf)
    try:
        # ARM layout measured from sizeof(Fighter)/offsetof(Fighter, hp).
        fighter_stride, hp_offset = 76, 2
        enemy_hp = p.syms["fighters"] + 3 * fighter_stride + hp_offset
        p.gba.run(3200)
        raw = p.snapshot()
        assert p.framework_name(raw).startswith("battle_frame_work")
        assert p.read_u32(p.syms["diag_prepare_result"], raw) == 1
        assert p.read_u16(enemy_hp, raw) > 0
        p.gba.screenshot("battle_live_ready.png")
        p.gba.tap(ht.BTN_A, hold=60, wait=180)
        p.gba.tap(ht.BTN_A, hold=60, wait=900)
        raw = p.snapshot()
        assert p.read_u16(enemy_hp, raw) == 0, "Enemy survived the fixture attack"
        p.gba.screenshot("battle_live_enemy_defeated.png")
        for _ in range(8):
            p.gba.tap(ht.BTN_A, hold=60, wait=240)
            raw = p.snapshot()
            if p.framework_name(raw).startswith("field_frame_work"):
                # offsetof(FieldRequests, battle_done), independently read
                # alongside framework restoration, not inferred from a PNG.
                assert p.read_u8(p.syms["field_requests"], raw) == 0
                assert p.read_u8(p.syms["field_requests"] + 6, raw) == 1
                assert p.read_u16(p.syms["s_last_place"], raw) == 0x71
                p.gba.run(240)
                p.gba.screenshot("battle_live_field_return.png")
                print("[PASS] Diagnostic Field -> native Battle -> enemy HP 0 -> Field, Place 0x71")
                break
        else:
            raise AssertionError("Battle did not restore Field within the fixture timeout")
    finally:
        p.close()


if __name__ == "__main__":
    main()
