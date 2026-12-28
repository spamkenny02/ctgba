"""Automated headless regression test for build/ct_gba_realgame.gba."""
import hashlib
import re
import subprocess
import sys
from pathlib import Path

BASE = Path(__file__).resolve().parent.parent
ROM = BASE / "build" / "ct_gba_realgame.gba"
ELF = BASE / "build" / "ct_gba_realgame.elf"
OUT = BASE / "build" / "tests"
NM = Path(r"D:\devkitPro\devkitARM\bin\arm-none-eabi-nm.exe")

sys.path.insert(0, str(BASE / "tools"))
import headless_test as ht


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

    gba = ht.HeadlessGBA(str(ROM))
    try:
        # 1. Fast boot to Mode 1 title screen (with all 420 datapack sections bound)
        gba.run(160)
        title_rms = gba.audio_rms()
        p_title = OUT / "reg_01_title.png"
        gba.screenshot(str(p_title))
        assert title_rms > 100.0, f"Title audio too quiet: {title_rms}"
        print(f"[PASS] Title Mode 1 ready at f=160, RMS={title_rms:.1f}")

        # 2. Transition A -> real FieldRunPlace()
        gba.tap(8, hold=6, wait=20)
        gba.run(500)
        game_rms = gba.audio_rms()
        p_house = OUT / "reg_02_house.png"
        gba.screenshot(str(p_house))
        assert game_rms > 1500.0, f"Game audio too quiet: {game_rms}"
        h1 = hashlib.md5(p_house.read_bytes()).hexdigest()[:10]
        print(f"[PASS] Real FieldRunPlace active, RMS={game_rms:.1f}, hash={h1}")

        # 3. Advance real MOM dialogue with A
        for _ in range(6):
            gba.tap(8, hold=6, wait=45)
        p_page2 = OUT / "reg_03_page2.png"
        gba.screenshot(str(p_page2))
        h2 = hashlib.md5(p_page2.read_bytes()).hexdigest()[:10]
        assert h2 != h1, "Dialogue did not advance after pressing A!"
        print(f"[PASS] Dialogue advanced via A ({h1} -> {h2})")
    finally:
        gba.close()
    print("[ALL PASS] ct_gba_realgame.gba regression suite OK")


if __name__ == "__main__":
    main()
