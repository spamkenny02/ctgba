"""Replay the bridge boss from the prison office's slot 1 save, using the joypad."""
import argparse
from pathlib import Path
import struct

from gba_probe import GbaProbe
import headless_test as ht
from test_marle_return import play
from test_sram_roundtrip import fw, set_sram
from test_yakra import health


BODY, HEAD, GRINDER = 3, 9, 10


def check_formation(raw):
    # mGBA's OAM. The tank once used all 128 entries before either hero.
    parts = {1: [], 5: [], 6: []}
    for y, x, tile, _ in struct.iter_unpack("<4H", raw[0xc00:0x1000]):
        bank = tile >> 12
        if not y & 0x200 and bank in parts:
            parts[bank].append((x & 511, y & 255))
    assert [len(row) for row in parts.values()] == [32, 4, 4], parts
    for row in parts.values():
        assert all(x + 16 <= 240 and y + 16 <= 112 for x, y in row), row


def fight(p):
    g = p.gba
    menu = p.syms["battle_menu"]
    targets = p.syms["battle_targets"]
    stock = p.syms["battle_items"] + 3  # First item on this route is a Tonic.
    # The save contains eight Tonics and five Mid Tonics (slot 5).
    assert p.read_u8(stock - 3) == 0xbd and p.read_u8(stock + 17) == 0xbe
    last = p.read_u8(stock) + p.read_u8(stock + 20)
    next_heal = 0
    defeated = set()
    for step in range(3000):
        raw = p.snapshot()
        hp = health(p, raw)
        if fw(p, raw) == "FieldFrameWork":
            assert any(hp[:2]) and not any(hp[i] for i in (BODY, HEAD, GRINDER)), hp
            return
        assert fw(p, raw) == "BattleGfxFrameWork", hp
        for i in (HEAD, GRINDER, BODY):
            if hp[i] == 0 and i not in defeated:
                defeated.add(i)
                print("Defeated", i, hp, flush=True)
                g.screenshot(f"tank_defeat_{i}.png")
        tonics = p.read_u8(stock, raw)
        mid = p.read_u8(stock + 20, raw)
        left = tonics + mid
        if step % 200 == 0:
            print(step, hp[:2], hp[HEAD], hp[GRINDER], hp[BODY], left, flush=True)
        if left < last:
            next_heal = step + 32
        last = left
        m = p.read_bytes(menu, 28, raw)
        t = p.read_bytes(targets, 22, raw)
        low = min((i for i in (0, 1) if hp[i]), key=hp.__getitem__, default=None)
        key = ht.BTN_A
        if t[0]:
            # Cycle only through fighters in the current target list.
            who = t[21]
            goal = next((i for i in (HEAD, GRINDER, BODY) if hp[i] and i in t[9:21]), None)
            if ((who < 2 and low is not None and low != who) or
                    (who >= 3 and goal is not None and who != goal)):
                key = ht.BTN_RIGHT
        elif m[11] == 2:
            # Switch to stronger heals once the head is gone.
            wanted = 4 if mid and (not hp[HEAD] or not tonics) else 0
            item = m[26] + m[27]
            if item != wanted:
                key = ht.BTN_DOWN if item < wanted else ht.BTN_UP
        elif (m[8] and m[9] < 2 and m[11] == 0 and low is not None and
              left and step >= next_heal and hp[low] <= 72):
            command = m[16 + m[9]]
            if command != 2:
                key = ht.BTN_UP if command == 0 else ht.BTN_DOWN
        g.tap(key, hold=25, wait=100)
    raise AssertionError(f"Dragon Tank timeout: {hp}")


def replay(p, save):
    data = save.read_bytes()
    assert data[256:260] == b"CTS2"
    g = p.gba
    g.sample_endpoints_only = True
    set_sram(g, data)
    play(p, "160 d10 30 a10 600 80")
    game = p.syms["game"]
    place = p.syms["s_last_place"]
    assert fw(p, p.snapshot()) == "FieldFrameWork" and p.read_u16(place) == 0x1d
    assert p.read_u8(game + 1248) == 46
    gold = p.read_u32(game + 1132)
    play(p, "D204 L87 u440 l1070 310 A10 l550 A12")
    raw = p.snapshot()
    assert fw(p, raw) == "BattleGfxFrameWork" and p.read_u16(place, raw) == 0x1c
    hp = health(p, raw)
    assert [hp[i] for i in (BODY, HEAD, GRINDER)] == [266, 600, 208], hp
    check_formation(raw)
    g.screenshot("tank_start.png")
    fight(p)
    g.screenshot("tank_end.png")
    reward = p.read_u32(game + 1132) - gold
    assert reward == 500, reward
    assert p.read_u16(place) == 0x1c
    play(p, "A30")
    assert fw(p, p.snapshot()) == "FieldFrameWork" and p.read_u16(place) == 0x1c
    assert p.read_u8(p.syms["field_party"] + 20), "No control on the bridge"
    g.screenshot("tank_bridge.png")
    print("[PASS] Dragon Tank defeated, +500 G and bridge control restored")


def future(p):
    """Continue from the victorious bridge, without changing game memory."""
    g = p.gba

    def check(label, engine, place, story):
        raw = p.snapshot()
        got = fw(p, raw), p.read_u16(p.syms["s_last_place"], raw), p.read_u8(p.syms["game"] + 1248, raw)
        assert got == (engine, place, story), (label, got)
        g.screenshot(f"escape_{label}.png")
        print(label, got, flush=True)

    # Enter the tower and take the left stairs on all three landings.
    play(p, "l650 350 l90 380 l90 380 l90 380 d430 380")
    check("alarm", "FieldFrameWork", 0x15, 46)
    play(p, "A8 d330 320 d150 r600 270 A8 r180 d180 450 A42 A16")
    check("forest", "FieldFrameWork", 0x13, 48)
    play(p, "A8 r580 d37 r410 340 A40")
    check("gate", "FieldFrameWork", 0x14, 51)
    play(p, "r56 a20 650 A5")
    check("flight", "show_flight", 0xd0, 51)
    play(p, "1600 A4 700 A3 470 d520 340 A2")
    check("bangor", "FieldFrameWork", 0xd0, 51)
    # A further A press at this point would send the party back through the Gate.
    raw = p.snapshot()
    party = p.syms["field_party"]
    assert p.read_u8(party + 20, raw)
    members = p.read_bytes(party, 3, raw)
    assert all(i < 64 for i in members)
    assert [p.read_u8(p.syms["field_objects"] + 96*i + 2, raw) for i in members] == [0, 2, 1]
    play(p, "d680 460")
    check("2300", "WorldFrameWork", 0xd0, 51)
    assert p.read_bytes(p.syms["world_map"], 2) == bytes([2, 1])
    print("[PASS] Guardia escape, Bangor Dome and 2300 AD world map")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("save", type=Path)
    parser.add_argument("--future", action="store_true", help="Escape to 2300 AD after victory")
    args = parser.parse_args()
    probe = GbaProbe()
    try:
        replay(probe, args.save)
        if args.future:
            future(probe)
    finally:
        probe.close()
