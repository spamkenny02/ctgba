"""Compare the GBA title with the user's SNES cartridge in two real cores.

No state writes, forced scene entries or fetched assets. References and the
comparison sheet stay in ignored build/tests. Requires Pillow and both local
libretro cores. SNES WRAM offsets are from the original title program:
groups $46, emblem $62/$64, swing $66, arc $68, width $6C, view $0A00.
TitleIntro ARM layout was checked against the compiled GBA structure.
"""
import argparse
import ctypes
import hashlib
import json
import struct
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter
import headless_test as ht
from gba_probe import GbaProbe, BASE

OUT = BASE / "build" / "tests"
POINTS = (180, 300, 540, 780, 840, 1080, 1200, 1440, 1560, 1800)
LAST_FRAME = 2100


def get_snes_reference(rom, core, animation=None):
    original_core = ht.DLL_PATH
    ht.DLL_PATH = str(core)
    try:
        snes = ht.HeadlessGBA(str(rom))
    finally:
        ht.DLL_PATH = original_core
    snes.lib.retro_get_memory_data.argtypes = [ctypes.c_uint]
    snes.lib.retro_get_memory_data.restype = ctypes.c_void_p
    snes.lib.retro_get_memory_size.argtypes = [ctypes.c_uint]
    snes.lib.retro_get_memory_size.restype = ctypes.c_size_t
    assert snes.lib.retro_get_memory_size(2) == 128 * 1024
    trace = {}
    try:
        pointer = snes.lib.retro_get_memory_data(2)
        for frame in range(1, LAST_FRAME + 1):
            snes.run(1)
            ram = ctypes.string_at(pointer, 0xA22)
            trace[frame] = {
                "size": struct.unpack_from("<h", ram, 0xA00)[0],
                "scroll": struct.unpack_from("<h", ram, 0xA02)[0],
                "swing": struct.unpack_from("<H", ram, 0x66)[0],
                "width": struct.unpack_from("<H", ram, 0x6C)[0],
                "arc": struct.unpack_from("<H", ram, 0x68)[0],
                "emblem": [ram[0x62], ram[0x64]],
                "groups": list(struct.unpack_from("<5H", ram, 0x46)),
            }
            if animation is not None and frame % 4 == 0:
                image = Image.frombytes("RGB", (snes.fb_w, snes.fb_h), bytes(snes.last_rgb))
                animation.append(fit_reference(image))
            if frame in POINTS:
                snes.screenshot(str(OUT / f"title_snes_f{frame:04d}.png"))
                print(f"[SNES] f{frame}: size={trace[frame]['size']}", flush=True)
    finally:
        snes.close()
    return trace


def read_intro(probe, raw):
    data = probe.read_bytes(probe.syms["s_title_intro"], 124, raw)
    return {
        "phase": struct.unpack_from("<H", data, 38)[0],
        "size": struct.unpack_from("<h", data)[0],
        "scroll": struct.unpack_from("<h", data, 2)[0],
        "swing": struct.unpack_from("<H", data, 40)[0],
        "width": struct.unpack_from("<H", data, 42)[0],
        "arc": struct.unpack_from("<H", data, 46)[0],
        "emblem": [struct.unpack_from("<H", data, 48)[0] & 255,
                   struct.unpack_from("<H", data, 50)[0] & 255],
        "groups": list(struct.unpack_from("<5H", data, 52)),
        "tasks": list(data[64:80]),
    }


def fit_reference(image):
    fitted = Image.new("RGB", (240, 160))
    fitted.paste(image.resize((183, 160), Image.Resampling.NEAREST), (28, 0))
    return fitted


def foreground(image):
    # Compare visible artwork, not the overwhelmingly black background.
    red, green, blue = image.split()
    return ImageChops.lighter(ImageChops.lighter(red, green), blue).point(lambda x: 255 if x > 12 else 0)


def silhouette_score(reference, candidate):
    expected, actual = foreground(reference), foreground(candidate)
    expected_wide = expected.filter(ImageFilter.MaxFilter(3))
    actual_wide = actual.filter(ImageFilter.MaxFilter(3))
    count = lambda im: sum(im.histogram()[1:])
    recall = count(ImageChops.multiply(expected, actual_wide)) / max(1, count(expected))
    precision = count(ImageChops.multiply(actual, expected_wide)) / max(1, count(actual))
    return 2 * precision * recall / max(0.0001, precision + recall)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--snes-rom", type=Path, default=BASE / "../../references/Chrono Trigger (USA).sfc")
    parser.add_argument("--snes-core", type=Path, default=BASE / "build/emu/snes9x_libretro.dll")
    parser.add_argument("--gif", action="store_true", help="Export a silent side-by-side animation")
    args = parser.parse_args()
    assert args.snes_rom.is_file() and args.snes_core.is_file(), "Supply the user's ROM and a local SNES core"
    OUT.mkdir(parents=True, exist_ok=True)
    animation = [] if args.gif else None
    reference = get_snes_reference(args.snes_rom, args.snes_core, animation)
    probe = GbaProbe()
    trace = {}
    try:
        for frame in range(1, LAST_FRAME + 1):
            probe.gba.run(1)
            raw = probe.snapshot()
            trace[frame] = read_intro(probe, raw)
            if animation is not None and frame % 4 == 0:
                index = frame // 4 - 1
                pair = Image.new("RGB", (480, 180))
                pair.paste(animation[index], (0, 20))
                pair.paste(Image.frombytes("RGB", (240, 160), bytes(probe.gba.last_rgb)), (240, 20))
                labels = ImageDraw.Draw(pair)
                labels.text((4, 3), "SNES reference (5/7)", fill="white")
                labels.text((244, 3), "GBA", fill="white")
                animation[index] = pair
            if frame in (60, 120):
                assert not any(probe.gba.last_rgb), "Boot hold should be black"
            if frame in POINTS:
                probe.gba.screenshot(str(OUT / f"title_gba_f{frame:04d}.png"))
                print(f"[GBA] f{frame}: native phase={trace[frame]['phase']}", flush=True)
        # Compare state at equal animation phases, then require zero hardware
        # drift: this also makes it a comparison at the same hardware frames.
        differences = []
        compared = 0
        last_phase = 0
        for hardware_frame, row in trace.items():
            phase = row["phase"]
            if phase <= 0 or phase == last_phase:
                continue
            last_phase = phase
            expected = reference.get(154 + phase)
            if not expected:
                continue
            compared += 1
            for key in ("size", "scroll", "swing", "width", "arc", "emblem", "groups"):
                if row[key] != expected[key]:
                    differences.append((hardware_frame, phase, key, row[key], expected[key]))
        print(f"[COMPARE] {compared} native animation phases, {len(differences)} differing fields", flush=True)
        print("First differences:", differences[:12], flush=True)
        drift = max(abs(frame - (154 + row["phase"])) for frame, row in trace.items() if row["phase"])
        print(f"[COMPARE] Maximum hardware-frame drift after boot: {drift}", flush=True)
        # The full native script must finish before the attract demo starts.
        probe.gba.run(180)
        assert struct.unpack_from("<H", probe.snapshot(), 0x400)[0] & 7 == 0, "Attract mode not entered"
        probe.gba.run(240)
        assert sum(probe.gba.last_rgb) > 1000, "Attract mode stayed black"
        probe.gba.screenshot("title_attract_entry.png")
        probe.gba.tap(ht.BTN_A, hold=6, wait=120)
        raw = probe.snapshot()
        assert struct.unpack_from("<H", raw, 0x400)[0] & 7 == 1, "Attract exit did not restore the title"
        assert read_intro(probe, raw)["phase"] < 1800, "Title script was not restarted"
        # Skip -> menu and a separate confirmation -> actual Field engine.
        probe.gba.tap(ht.BTN_START, hold=6, wait=30)
        probe.gba.screenshot("title_skip_menu.png")
        assert probe.read_u32(probe.syms["s_cur_framework"]) == 0
        probe.gba.tap(ht.BTN_A, hold=6, wait=520)
        raw = probe.snapshot()
        ptr = probe.read_u32(probe.syms["s_cur_framework"], raw)
        run = struct.unpack_from("<I", probe.gba.rom_data, ptr - 0x08000000)[0] & ~1
        assert probe.addr_to_sym.get(run) == "FieldFrameWork"
        probe.gba.screenshot("title_skip_field.png")
    finally:
        probe.close()
    sheet = Image.new("RGB", (480, len(POINTS) * 180))
    labels = ImageDraw.Draw(sheet)
    scores = {}
    for row, frame in enumerate(POINTS):
        ref = fit_reference(Image.open(OUT / f"title_snes_f{frame:04d}.png").convert("RGB"))
        gba = Image.open(OUT / f"title_gba_f{frame:04d}.png").convert("RGB")
        sheet.paste(ref, (0, row * 180 + 20))
        sheet.paste(gba, (240, row * 180 + 20))
        score = silhouette_score(ref, gba)
        scores[frame] = score
        labels.text((4, row * 180 + 3), f"SNES fitted / f{frame}", fill="white")
        labels.text((244, row * 180 + 3), f"GBA / silhouette {score:.3f}", fill="white")
    sheet.save(OUT / "title_snes_gba_comparison.png")
    report = {"gba_rom_sha256": hashlib.sha256(probe.gba.rom_data).hexdigest(),
              "snes": reference, "gba": trace, "differing_fields": differences,
              "max_hardware_drift": drift, "silhouette": scores}
    (OUT / "title_comparison.json").write_text(json.dumps(report), encoding="utf-8")
    if animation:
        animation[0].save(OUT / "title_snes_gba_comparison.gif", save_all=True,
                          append_images=animation[1:], loop=0,
                          duration=[60 if i % 3 == 2 else 70 for i in range(len(animation))])
    print("[COMPARE] Foreground scores:", scores)
    assert compared == LAST_FRAME - 154, "Not every animated hardware frame was compared"
    assert not differences, f"Native state diverged from SNES: {differences[:3]}"
    assert drift == 0, f"Intro playback diverged from the SNES frame clock: drift={drift}"
    for frame, score in scores.items():
        # f300 contains only a few thin, moving thread pixels after fitting.
        threshold = 0.75 if frame == 300 else 0.94
        assert score >= threshold, f"Title silhouette differs at f{frame}: {score:.3f}"
    for frame, box in ((180, (128, 124, 212, 150)), (1800, (88, 124, 152, 134))):
        ref = fit_reference(Image.open(OUT / f"title_snes_f{frame:04d}.png").convert("RGB")).crop(box)
        gba = Image.open(OUT / f"title_gba_f{frame:04d}.png").convert("RGB").crop(box)
        assert sum(foreground(gba).histogram()[1:]) > 25, "Missing copyright artwork"
        assert silhouette_score(ref, gba) > 0.9, "Copyright differs from the original artwork"
    print("[PASS] SNES state/visual comparison, copyright, attract return, menu and Field entry")


if __name__ == "__main__":
    main()
