"""Verify a supplied Future diagnostic reaches the native title by button.

The diagnostic must enter SCENE_FUTURE after boot and retain real_main's
system_restart handler. An optional savestate must match that exact ROM/ELF.
This checks a forced scene transition, not the chapter's natural event.
"""
import argparse
import ctypes
import struct
from pathlib import Path

from gba_probe import GbaProbe
import headless_test as ht


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path)
    parser.add_argument("elf", type=Path)
    parser.add_argument("--state", type=Path)
    args = parser.parse_args()
    p = GbaProbe(args.rom, args.elf)
    try:
        if args.state:
            state = args.state.read_bytes()
            buf = ctypes.create_string_buffer(state)
            p.gba.lib.retro_unserialize.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
            p.gba.lib.retro_unserialize.restype = ctypes.c_bool
            assert p.gba.lib.retro_unserialize(buf, len(state))
            # The core restores emulated video memory, not the Python callback
            # framebuffer. Render one frame before inspecting a screenshot.
            p.gba.run(1)
        else:
            p.gba.run(2400)
        raw = p.snapshot()
        assert p.read_u8(p.syms["scene_number"], raw) & 31 == 7
        assert p.read_u8(p.syms["scene_light"], raw) == 15
        p.gba.screenshot("future_live_ready.png")
        for _ in range(6):
            # Early confirmations can precede RUN_FUTURE_WAIT_FOR_BUTTON.
            p.gba.tap(ht.BTN_A, hold=30, wait=500)
            raw = p.snapshot()
            dispcnt = struct.unpack_from("<H", raw, 0x400)[0]
            if dispcnt & 7 == 1:
                assert p.read_u8(p.syms["scene_light"], raw) == 0
                assert p.read_u8(p.syms["gba_restart_requested"], raw) == 0
                p.gba.run(160)
                p.gba.screenshot("future_live_title_return.png")
                print("[PASS] Diagnostic Future -> button -> fade -> system restart -> Mode 1 title")
                break
        else:
            raise AssertionError("Future did not restart into the title within the fixture timeout")
    finally:
        p.close()


if __name__ == "__main__":
    main()
