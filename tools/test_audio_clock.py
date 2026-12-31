"""Measure boot silence and buffer cadence in mGBA, without saving any audio."""
from gba_probe import GbaProbe
import headless_test as ht


def check_full_intro():
    # The unskipped title reaches eight voices after the short boot test.
    p = GbaProbe()
    try:
        p.gba.run(180)
        half = p.syms["s_half"]
        previous = p.read_u8(half)
        for frame in range(181, 2101):
            p.gba.run(1)
            current = p.read_u8(half)
            assert current != previous, f"Late title buffer at frame {frame}"
            previous = current
        print("[PASS] 1920 consecutive stereo buffers through the unskipped title")
    finally:
        p.close()


def main():
    check_full_intro()
    p = GbaProbe()
    try:
        g = p.gba
        half = p.syms["s_half"]
        g.run(60)
        assert g.audio_n and g.audio_rms() == 0, "Noise before the title theme"
        g.run(120)
        previous = p.read_u8(half)
        for frame in range(1080):
            # Skip, accept New Game, then leave Crono's dialogue open.
            g.keys = {ht.BTN_A} if 30 <= frame < 36 or 56 <= frame < 62 else set()
            g.run(1)
            raw = p.snapshot()
            current = p.read_u8(half, raw)
            assert current != previous, f"Missed stereo page at hardware frame {frame + 181}"
            previous = current
            if frame == 600:
                assert p.read_u16(p.syms["s_last_place"], raw) == 1
                g.audio_sq = g.audio_n = 0
        assert g.audio_rms() > 0, "No audio in the house"
        print(f"[PASS] Silent boot, 1080 consecutive page changes, house RMS {g.audio_rms():.1f}")
    finally:
        p.close()


if __name__ == "__main__":
    main()
