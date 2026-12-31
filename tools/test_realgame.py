"""Automated headless regression test for build/ct_gba_realgame.gba."""
import hashlib
import ctypes
import struct
import re
import subprocess
import sys
from pathlib import Path

BASE = Path(__file__).resolve().parent.parent
ROM = BASE / "build" / "ct_gba_realgame.gba"
ELF = BASE / "build" / "ct_gba_realgame.elf"
OUT = BASE / "build" / "tests"
from gba_tools import tool
NM = tool("arm-none-eabi-nm")

sys.path.insert(0, str(BASE / "tools"))
import headless_test as ht
from gba_probe import GbaProbe


def check_scene_bindings(gba) -> None:
    syms, _ = GbaProbe._load_symbols(ELF)
    # Use the verified savestate layout. Libretro memory id 2 is not a
    # reliable view of the CPU's IWRAM in this core.
    gba.lib.retro_serialize_size.restype = ctypes.c_size_t
    gba.lib.retro_serialize.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
    gba.lib.retro_serialize.restype = ctypes.c_bool
    size = gba.lib.retro_serialize_size()
    state = ctypes.create_string_buffer(size)
    assert gba.lib.retro_serialize(state, size)
    names = ("scene_scripts", "scene_script_starts", "scene_sines",
             "scene_letter_widths", "scene_letter_tiles", "scene_digits")
    for name in names:
        address = syms[name]
        assert 0x03000000 <= address <= 0x03007FFC
        pointer = struct.unpack_from("<I", state, GbaProbe.IWRAM_BASE + address - 0x03000000)[0]
        assert 0x08000000 <= pointer < 0x08000000 + ROM.stat().st_size, f"Unbound {name}: {pointer:#x}"
    print("[PASS] All six scene_core tables bound to ROM")
    address = syms["side_set_of_place"]
    pointer = struct.unpack_from("<I", state, GbaProbe.IWRAM_BASE + address - 0x03000000)[0]
    offset = pointer - 0x08000000
    assert 0 <= offset <= len(gba.rom_data) - 1024, "Field side table not fully in ROM"
    sides = struct.unpack_from("<512H", gba.rom_data, offset)
    assert all(side == 0xFFFF for side in sides), "Invalid widescreen side index for a Field place"
    print("[PASS] All 512 Field places use the native 16-bit no-side sentinel")


def check_header(rom_path: Path) -> None:
    data = rom_path.read_bytes()
    assert len(data) <= 32 * 1024 * 1024, f"ROM > 32 MB: {len(data)}"
    assert data[0xB2] == 0x96, f"Bad fixed byte 0xB2: 0x{data[0xB2]:02X}"
    chk = (-(sum(data[0xA0:0xBD]) + 0x19)) & 0xFF
    assert data[0xBD] == chk, f"Bad header checksum: 0x{data[0xBD]:02X} != 0x{chk:02X}"
    print(f"[PASS] Header & size: {len(data):,} B ({len(data)/1024/1024:.2f} MB / 32.00 MB), 0xB2=0x96, 0xBD=0x{chk:02X}")


def check_ram_bounds(elf_path: Path) -> None:
    if not NM.exists():
        print("[SKIP] arm-none-eabi-nm not found")
        return
    out = subprocess.check_output([str(NM), "-n", str(elf_path)], text=True)
    syms = {}
    for line in out.splitlines():
        m = re.match(r"^([0-9a-f]+)\s+[A-Za-z]\s+(\S+)$", line.strip())
        if m:
            syms[m.group(2)] = int(m.group(1), 16)
    sbss_end = syms["__sbss_end__"]
    bss_end = syms["__bss_end__"]
    data_end = syms["__data_end__"]
    sp_usr = syms["__sp_usr"]
    assert sbss_end <= 0x02040000, f"EWRAM overflow: 0x{sbss_end:08X} > 0x02040000"
    assert bss_end <= 0x03008000, f"IWRAM overflow: 0x{bss_end:08X} > 0x03008000"
    assert sp_usr - data_end >= 4096, f"IWRAM stack too small: {sp_usr - data_end:,} B (data_end=0x{data_end:08X}, sp_usr=0x{sp_usr:08X})"
    print(f"[PASS] EWRAM end=0x{sbss_end:08X} ({0x02040000 - sbss_end:,} B free), IWRAM data_end=0x{data_end:08X} (stack={sp_usr - data_end:,} B free)")


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    check_header(ROM)
    check_ram_bounds(ELF)

    probe = GbaProbe()
    gba = probe.gba
    try:
        # 1. Fast boot to Mode 1 title screen and inspect critical data bindings.
        gba.run(60)
        assert gba.audio_rms() < 1.0, "Audio output before the title mixer starts"
        gba.audio_sq = gba.audio_n = 0
        gba.run(150)
        check_scene_bindings(gba)
        title_rms = gba.audio_rms()
        p_title = OUT / "reg_01_title.png"
        gba.screenshot(str(p_title))
        assert title_rms > 1.0, f"No title audio after startup: {title_rms}"
        assert struct.unpack_from("<H", probe.snapshot(), 0x400)[0] & 7 == 1
        print(f"[PASS] Title Mode 1 intro active at f=210, RMS={title_rms:.1f}")

        # 2. A skips the intro to the menu; a separate press accepts New Game.
        gba.tap(8, hold=6, wait=20)
        assert probe.read_u8(probe.syms["s_title_intro"] + 122), "Intro skip did not open the menu promptly"
        gba.screenshot(str(OUT / "reg_01b_title_menu.png"))
        assert probe.read_u32(probe.syms["s_cur_framework"]) == 0, "Skip unexpectedly entered gameplay"
        # Measure New Game separately from the quiet opening pendulum.
        gba.audio_n = 0
        gba.audio_sq = 0.0
        gba.tap(8, hold=6, wait=20)
        gba.run(500)
        raw = probe.snapshot()
        framework = probe.read_u32(probe.syms["s_cur_framework"], raw)
        assert framework >= 0x08000000, "Field framework not installed"
        run = struct.unpack_from("<I", gba.rom_data, framework - 0x08000000)[0] & ~1
        assert probe.addr_to_sym.get(run) == "FieldFrameWork", "New Game did not enter FieldFrameWork"
        assert gba.audio_rms() > 0, "Audio stopped during the Field load"
        # The IRQ mixer keeps playing through map loading. Measure the house
        # while the first dialogue is visible, excluding the black transition.
        step = probe.syms["dialogue"]
        for elapsed in range(1200):
            if probe.read_u8(step) != 0:
                break
            gba.run(1)
        else:
            raise AssertionError("House dialogue did not start")
        gba.audio_n = gba.audio_sq = 0
        gba.run(500)
        game_rms = gba.audio_rms()
        assert game_rms > 1500.0, f"Game audio too quiet: {game_rms}"
        print(f"[PASS] Field dialogue after {elapsed + 500} frames, RMS={game_rms:.1f}")

        # Wait for the second page itself. Fixed taps can reach the naming
        # menu, whose transition also changes the screen hash.
        waiting = 4  # DIALOGUE_WAITS in field_frame.h
        for _ in range(600):
            if probe.read_u8(step) == waiting:
                break
            gba.run(1)
        else:
            raise AssertionError("MOM did not finish the first page")
        p_house = OUT / "reg_02_house.png"
        gba.screenshot(str(p_house))
        assert any(gba.last_rgb), "House is still black"
        h1 = hashlib.md5(p_house.read_bytes()).hexdigest()[:10]
        gba.tap(8, hold=6, wait=0)
        left_page = False
        for _ in range(600):
            gba.run(1)
            raw = probe.snapshot()
            state = probe.read_u8(step, raw)
            assert probe.read_u32(probe.syms["s_cur_framework"], raw) == framework
            assert state != 0, "MOM closed before the second page"
            if state != waiting:
                left_page = True
            elif left_page:
                gba.run(8)  # allow the final glyphs to reach VRAM
                break
        else:
            raise AssertionError("MOM did not reach the second page")
        p_page2 = OUT / "reg_03_page2.png"
        gba.screenshot(str(p_page2))
        h2 = hashlib.md5(p_page2.read_bytes()).hexdigest()[:10]
        assert h2 != h1, "Dialogue did not advance after pressing A!"
        print(f"[PASS] Dialogue advanced via A ({h1} -> {h2})")
    finally:
        probe.close()
    print("[ALL PASS] ct_gba_realgame.gba regression suite OK")


if __name__ == "__main__":
    main()
