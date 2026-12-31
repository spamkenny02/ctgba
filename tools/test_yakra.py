"""Replay the Manoria boss from a local slot 1 save using joypad input only."""
import argparse
from pathlib import Path

import headless_test as ht
from gba_probe import GbaProbe
from test_sram_roundtrip import fw, set_sram


def health(p, raw):
    # ARM Fighter stride and current HP offset.
    return [p.read_u16(p.syms["fighters"] + 76 * i + 2, raw) for i in range(11)]


def replay(p, save):
    data = save.read_bytes()
    assert data[256:260] == b"CTS2", "Expected a CTS2 save in slot 1"
    gba = p.gba
    gba.sample_endpoints_only = True
    set_sram(gba, data)
    gba.run(160)
    gba.tap(ht.BTN_DOWN, hold=10, wait=30)
    gba.tap(ht.BTN_A, hold=10, wait=600)
    raw = p.snapshot()
    assert fw(p, raw) == "FieldFrameWork", "CONTINUER did not restore Field"
    assert p.read_u16(p.syms["s_last_place"], raw) == 0x84
    story = p.syms["game"] + 1248
    money = p.syms["game"] + 1132
    assert p.read_u8(story, raw) == 21
    before = p.read_u32(money, raw)
    gba.screenshot("yakra_save.png")
    gba.tap(ht.BTN_RIGHT, hold=390, wait=0)
    gba.tap(ht.BTN_UP, hold=2100, wait=0)
    assert p.read_u16(p.syms["s_last_place"]) == 0xC6
    gba.screenshot("yakra_leene.png")
    for _ in range(90):
        gba.tap(ht.BTN_A, hold=25, wait=100)
    raw = p.snapshot()
    assert fw(p, raw) == "BattleGfxFrameWork"
    assert health(p, raw)[3] == 920, health(p, raw)
    gba.screenshot("yakra_start.png")
    fight(p)
    raw = p.snapshot()
    assert p.read_u16(p.syms["s_last_place"], raw) == 0xC6
    gold = p.read_u32(money, raw) - before
    assert gold == 600, "Missing reward"
    print(f"[PASS] Yakra defeated, Field restored, +{gold} G")
    gba.screenshot("yakra_end.png")


def fight(p):
    gba = p.gba
    menu = p.syms["battle_menu"]
    targets = p.syms["battle_targets"]
    cooldown = 0
    blank = p.VRAM_BASE + 2 * 16384 + 255 * 32
    dissolve = False
    healed = False
    previous = health(p, p.snapshot())
    for step in range(1200):
        raw = p.snapshot()
        hp = health(p, raw)
        if any(hp[i] - previous[i] == 50 for i in range(3)) and not healed:
            print("Tonic +50", previous[:3], hp[:3])
            healed = True
        previous = hp
        if hp[3] == 0 and not dissolve and fw(p, raw) == "BattleGfxFrameWork":
            dissolve = True
            gba.screenshot("yakra_defeat.png")
        if dissolve and fw(p, raw) == "BattleGfxFrameWork":
            assert raw[blank:blank + 32] == bytes([0x11]) * 32, "Corrupted HUD blank"
        if step % 60 == 0:
            print(step, hp[:4], flush=True)
        if fw(p, raw) == "FieldFrameWork":
            assert hp[3] == 0 and any(hp[:3]), f"Party defeated: {hp}"
            assert healed, "No 50 HP Tonic observed"
            print("Field", hp[:4])
            return
        # A ready command window, no target selection in progress.
        active = p.read_u8(menu + 9, raw)
        low = min((i for i in range(3) if hp[i]), key=hp.__getitem__, default=None)
        if (low is not None and hp[low] <= 70 and hp[3] > 45 and step >= cooldown
                and active < 3 and p.read_u8(menu + 8, raw)
                and not p.read_u8(menu + 11, raw) and not p.read_u8(menu + 12, raw)):
            print("Tonic", active, low, hp[:4], flush=True)
            for _ in range(2):
                gba.tap(ht.BTN_DOWN, hold=20, wait=60)
            for _ in range(2):
                gba.tap(ht.BTN_A, hold=25, wait=140)
            for _ in range(3):
                if p.read_u8(targets + 21) == low:
                    break
                gba.tap(ht.BTN_RIGHT, hold=20, wait=90)
            cooldown = step + 14
        gba.tap(ht.BTN_A, hold=25, wait=100)
    raise AssertionError("Battle timeout")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("save", type=Path)
    args = parser.parse_args()
    probe = GbaProbe()
    try:
        replay(probe, args.save)
    finally:
        probe.close()
