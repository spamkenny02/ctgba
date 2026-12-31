"""End-to-end SRAM CTS2 save -> cold restart -> CONTINUE test (no state edits).

Starts a natural new game, finishes Mom/Lucca naming in Crono's House, opens
MENU_MAIN, saves to slot 1 (game1.sav at SRAM+0x100), verifies the CTS2 magic,
restarts a fresh emulator instance with the same SRAM bytes, chooses CONTINUER
on the Title screen, and confirms the World map framework is restored.
"""
import ctypes
import struct

from gba_probe import GbaProbe
import headless_test as ht

RETRO_MEMORY_SAVE_RAM = 0
GAME1_OFF = 0x0100


def get_sram(gba):
    size = gba.lib.retro_get_memory_size(RETRO_MEMORY_SAVE_RAM)
    ptr = gba.lib.retro_get_memory_data(RETRO_MEMORY_SAVE_RAM)
    if not ptr or size <= 0:
        return bytearray()
    return bytearray(ctypes.string_at(ptr, size))


def set_sram(gba, data):
    size = gba.lib.retro_get_memory_size(RETRO_MEMORY_SAVE_RAM)
    ptr = gba.lib.retro_get_memory_data(RETRO_MEMORY_SAVE_RAM)
    assert ptr and size >= len(data), f"SRAM size mismatch: {size} < {len(data)}"
    ctypes.memmove(ptr, bytes(data), len(data))


def fw(p, raw):
    pointer = p.read_u32(p.syms["s_cur_framework"], raw)
    if not pointer:
        return "NULL"
    run = struct.unpack_from("<I", p.gba.rom_data, pointer - 0x08000000)[0] & ~1
    return p.addr_to_sym.get(run, hex(run))


def reach_free_house(p):
    p.gba.run(160)
    p.gba.tap(ht.BTN_A, hold=6, wait=20)
    p.gba.run(500)
    for _ in range(40):
        if fw(p, p.snapshot()) == "MenuFrameWork":
            break
        p.gba.tap(ht.BTN_A, hold=12, wait=45)
    else:
        raise AssertionError("Naming menu not reached")
    p.gba.run(240)
    p.gba.tap(ht.BTN_A, hold=30, wait=30)
    p.gba.tap(ht.BTN_START, hold=30, wait=180)
    for _ in range(80):
        raw = p.snapshot()
        if (fw(p, raw) == "FieldFrameWork" and
                p.read_u8(p.syms["field_party"] + 20, raw) and
                p.read_u8(p.syms["dialogue"], raw) == 0):
            return raw
        if fw(p, raw) == "MenuFrameWork":
            p.gba.tap(ht.BTN_A, hold=30, wait=30)
            p.gba.tap(ht.BTN_START, hold=30, wait=120)
        elif p.read_u8(p.syms["dialogue"], raw):
            p.gba.tap(ht.BTN_A, hold=30, wait=90)
        else:
            p.gba.run(30)
    raise AssertionError("Field control not restored after naming")


def check_starting_inventory(p, raw):
    # ARM Game offsets from system/game.h. This route never spends money.
    game = p.syms["game"]
    assert p.read_u32(game + 1132, raw) == 400, "Wrong starting purse"
    story = game + 1248
    assert p.read_u16(story + 0x1CD, raw) == 0x100, "Wrong shop multiplier"
    assert p.read_u8(story + 0x1DF, raw) == 0x80, "Crono should stay in the party"


def main():
    p = GbaProbe()
    try:
        raw = reach_free_house(p)
        check_starting_inventory(p, raw)
        start_place = p.read_u16(p.syms["s_last_place"], raw)
        assert start_place == 1, f"Expected Place 1, got {start_place}"
        # Exit house to World 1000 AD where SAVE is naturally enabled
        p.gba.keys.add(ht.BTN_DOWN)
        for _ in range(160):
            p.gba.run(12)
            if fw(p, p.snapshot()) == "WorldFrameWork":
                break
        p.gba.keys.discard(ht.BTN_DOWN)
        p.gba.run(120)
        assert fw(p, p.snapshot()) == "WorldFrameWork", "Did not reach World 1000 AD"
        # Open MENU_MAIN via L+R chord (mapped to SNES BUTTON_X)
        for _ in range(10):
            p.gba.keys.update((ht.BTN_L, ht.BTN_R))
            p.gba.run(16)
            p.gba.keys.clear()
            p.gba.run(120)
            if fw(p, p.snapshot()) == "MenuFrameWork":
                break
        assert fw(p, p.snapshot()) == "MenuFrameWork", f"Could not open MENU_MAIN, got {fw(p, p.snapshot())}"
        # The framework pointer changes before the panel has finished loading.
        for _ in range(60):
            p.gba.run(12)
            if p.read_u8(p.syms["menu_step"], p.snapshot()) == 1:
                break
        else:
            raise AssertionError("Main menu did not finish loading")
        p.gba.run(700)
        p.gba.screenshot("sram_01_menu_main.png")
        assert p.read_u8(p.syms["menu_screen"], p.snapshot()) == 0, "Unexpected submenu before input"
        # Native menu enums: CHOICE_SAVING = 5, SCREEN_SAVING = 6.
        for _ in range(12):
            raw = p.snapshot()
            choice = p.read_u8(p.syms["main_choice"], raw)
            if choice == 5:
                break
            p.gba.tap(ht.BTN_RIGHT, hold=36, wait=135)
        else:
            raise AssertionError(f"Could not select Save, main_choice={choice}")
        p.gba.tap(ht.BTN_A, hold=48, wait=300)
        screen = p.read_u8(p.syms["menu_screen"], p.snapshot())
        assert screen == 6, f"Could not open Save, menu_screen={screen}"
        p.gba.screenshot("sram_02_save_screen.png")
        # Confirm slot 1 (and overwrite if prompted)
        p.gba.tap(ht.BTN_A, hold=48, wait=300)
        p.gba.tap(ht.BTN_A, hold=48, wait=450)
        sram = get_sram(p.gba)
        magic = bytes(sram[GAME1_OFF:GAME1_OFF + 4])
        if magic != b"CTS2":
            p.gba.screenshot("sram_02b_after_save_try.png")
            raise AssertionError(f"Expected CTS2 at SRAM+0x{GAME1_OFF:x}, got {magic!r}")
        payload_len, stored_crc = struct.unpack_from("<II", sram, GAME1_OFF + 4)
        import zlib
        actual_crc = zlib.crc32(bytes(sram[GAME1_OFF + 12:GAME1_OFF + 12 + payload_len])) & 0xFFFFFFFF
        assert actual_crc == stored_crc, f"CRC mismatch: {actual_crc:#x} != {stored_crc:#x}"
        print(f"[PASS] Saved game1.sav: magic=CTS2, payload={payload_len} B, crc32=0x{stored_crc:08X}")
    finally:
        p.close()

    # Cold restart with the saved SRAM bytes
    p2 = GbaProbe()
    try:
        set_sram(p2.gba, sram)
        p2.gba.run(160)
        # Select CONTINUER (DOWN then A)
        p2.gba.tap(ht.BTN_DOWN, hold=10, wait=30)
        p2.gba.screenshot("sram_03_title_continue.png")
        p2.gba.tap(ht.BTN_A, hold=10, wait=180)
        # Verify the transition stays black (no wrong Field palette flash) until WorldFrameWork starts.
        saw_world = False
        for _ in range(12):
            raw = p2.snapshot()
            cur = fw(p2, raw)
            if cur in ("WorldFrameWork", "FieldFrameWork"):
                saw_world = True
                break
            p2.gba.tap(ht.BTN_A, hold=12, wait=120)
            if fw(p2, p2.snapshot()) == "NULL":
                assert sum(p2.gba.last_rgb) == 0, "Unexpected palette flash during World load transition"
        assert saw_world, "Save load did not enter WorldFrameWork or FieldFrameWork"
        # Wait for World fade-in & palette upload to finish before screenshot
        p2.gba.run(300)
        raw = p2.snapshot()
        check_starting_inventory(p2, raw)
        restored_fw = fw(p2, raw)
        p2.gba.screenshot("sram_04_restored_world.png")
        assert restored_fw in ("WorldFrameWork", "FieldFrameWork"), f"Unexpected fw {restored_fw}"
        print(f"[PASS] Cold restart -> CONTINUE restored {restored_fw} (clean black transition)")
    finally:
        p2.close()

    # Cold restart with 1-bit corrupted CTS2 payload -> must be rejected at title
    bad_sram = bytearray(sram)
    bad_sram[GAME1_OFF + 12 + 100] ^= 0x01
    p3 = GbaProbe()
    try:
        set_sram(p3.gba, bad_sram)
        p3.gba.run(160)
        p3.gba.tap(ht.BTN_DOWN, hold=10, wait=30)
        p3.gba.tap(ht.BTN_A, hold=10, wait=300)
        cur_fw = fw(p3, p3.snapshot())
        assert cur_fw == "FieldFrameWork", f"Corrupt CTS2 should start a new game, got {cur_fw}"
        print("[PASS] 1-bit corrupted CTS2 rejected -> Title started new game (FieldFrameWork)")
    finally:
        p3.close()


if __name__ == "__main__":
    main()
