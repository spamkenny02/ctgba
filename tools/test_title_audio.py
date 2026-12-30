"""Verify the cold-boot title cue and detect sustained silence, without exporting PCM."""
import argparse
import hashlib
import json
from pathlib import Path

import headless_test as ht

BASE = Path(__file__).resolve().parent.parent
WINDOW = 10
FIRST_WINDOW_END = 220
LAST_FRAME = 950


def measure(rom, core):
    previous_core = ht.DLL_PATH
    ht.DLL_PATH = str(core)
    try:
        player = ht.HeadlessGBA(str(rom))
    finally:
        ht.DLL_PATH = previous_core
    first_signal = None
    windows = []
    try:
        for frame in range(1, FIRST_WINDOW_END - WINDOW + 1):
            player.audio_sq = player.audio_n = 0
            player.run(1)
            if first_signal is None and player.audio_sq:
                first_signal = frame
        for end in range(FIRST_WINDOW_END, LAST_FRAME + 1, WINDOW):
            player.audio_sq = player.audio_n = 0
            player.run(WINDOW)
            windows.append({"end_frame": end, "samples": player.audio_n,
                            "rms": player.audio_rms()})
    finally:
        player.close()
    return {"first_signal": first_signal, "windows": windows}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gba-rom", type=Path, default=BASE / "build/ct_gba_realgame.gba")
    parser.add_argument("--snes-rom", type=Path,
                        default=BASE / "../../references/Chrono Trigger (USA).sfc")
    parser.add_argument("--snes-core", type=Path, default=BASE / "build/emu/snes9x_libretro.dll")
    args = parser.parse_args()
    snes = measure(args.snes_rom, args.snes_core)
    gba = measure(args.gba_rom, ht.DLL_PATH)
    report = {"gba_rom_sha256": hashlib.sha256(args.gba_rom.read_bytes()).hexdigest(),
              "window_frames": WINDOW, "snes": snes, "gba": gba}
    out = BASE / "build/tests/title_audio.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(report, indent=2), encoding="utf-8")
    assert snes["first_signal"] is not None, "No reference title cue"
    assert gba["first_signal"] == snes["first_signal"], (
        f"First title audio frame: GBA {gba['first_signal']}, SNES {snes['first_signal']}")
    for label, result in (("SNES", snes), ("GBA", gba)):
        silent = [row["end_frame"] for row in result["windows"]
                  if not row["samples"] or not row["rms"]]
        assert not silent, f"{label} silent or missing windows ending at {silent}"
    print(f"[PASS] Title audio starts at f{gba['first_signal']} in both cores; "
          f"{len(gba['windows'])} consecutive windows contain signal")


if __name__ == "__main__":
    main()
