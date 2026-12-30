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
PIXEL_AUDIT_FIRST = 813  # Native WRAM first switches to the unrotated title.


def get_snes_reference(rom, core, animation=None, pixel_reference=None):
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
            ram = ctypes.string_at(pointer, 0xC80)
            trace[frame] = {
                "size": struct.unpack_from("<h", ram, 0xA00)[0],
                "scroll": struct.unpack_from("<h", ram, 0xA02)[0],
                "swing": struct.unpack_from("<H", ram, 0x66)[0],
                "width": struct.unpack_from("<H", ram, 0x6C)[0],
                "arc": struct.unpack_from("<H", ram, 0x68)[0],
                "emblem": [ram[0x62], ram[0x64]],
                "groups": list(struct.unpack_from("<5H", ram, 0x46)),
                "waves": [((value & 1023) ^ 512) - 512
                          for value in struct.unpack_from("<32H", ram, 0xC40)],
                "colour_fade": list(ram[0x520:0x529]),
            }
            if animation is not None and frame % 4 == 0:
                image = Image.frombytes("RGB", (snes.fb_w, snes.fb_h), bytes(snes.last_rgb))
                animation.append(fit_reference(image))
            if pixel_reference is not None and frame >= PIXEL_AUDIT_FIRST:
                image = Image.frombytes("RGB", (snes.fb_w, snes.fb_h), bytes(snes.last_rgb))
                pixel_reference[frame] = fit_reference(image)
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
        "waves": list(struct.unpack_from("<32b", data, 80)),
        "colour_fade": list(data[114:119]),
    }


def fit_reference(image):
    # One exact, centred 5/7 grid: x'=(5*x+200)/7, y'=5*y/7.
    # Pillow samples output pixel centres. Rounding the width to 183 and
    # pasting at x=28 shifted the earlier reference by about half a pixel.
    return image.transform((240, 160), Image.Transform.AFFINE,
                           (7 / 5, 0, -40, 0, 7 / 5, 0), Image.Resampling.NEAREST)


def different_rgb5_pixels(reference, candidate):
    # Both original PPUs use RGB5; their libretro cores expand it to RGB8
    # differently. Count actual colour/placement errors, including black.
    diff = ImageChops.difference(reference.point(lambda x: x >> 3),
                                candidate.point(lambda x: x >> 3))
    red, green, blue = diff.split()
    mask = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    return sum(mask.histogram()[1:])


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


def check_native_print():
    """The default title draws credits at GBA resolution on BG0."""
    p = GbaProbe()
    try:
        last = 0
        for frame, rows in ((180, (13, 15, 17)), (300, ()), (1800, (16,))):
            # Check all three RGB5 channels of the native credit ink.
            for tick, level in ((152, 0), (160, 10), (164, 18), (168, 26), (172, 31),
                                (248, 31), (252, 26), (256, 18), (260, 10), (268, 0)):
                if last < tick < frame:
                    p.gba.run(tick - last)
                    last = tick
                    ink, = struct.unpack_from("<H", p.snapshot(), 0x800 + (14 * 16 + 2) * 2)
                    assert ink == level * 0x421, (tick, level, ink)
            p.gba.run(frame - last)
            last = frame
            p.gba.screenshot(f"title_readable_{frame}.png")
            raw = p.snapshot()
            for row in rows:
                # Eleven white scanlines with an unlit margin above and below.
                lines = []
                for y in range(row * 8, row * 8 + 16):
                    pixels = p.gba.last_rgb[y * 720:(y + 1) * 720]
                    lines.append(sum(min(pixels[i:i+3]) >= 240 for i in range(0, 720, 3)))
                assert all(n >= 10 for n in lines[2:13]), (frame, row, lines)
            if not rows:
                start = p.VRAM_BASE + 22 * 2048
                assert not any(v & 1023 for v in struct.unpack_from("<640H", raw, start))
        print("[PASS] Native intro credits, 11 visible lines per glyph row")
    finally:
        p.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--snes-rom", type=Path, default=BASE / "../../references/Chrono Trigger (USA).sfc")
    parser.add_argument("--snes-core", type=Path, default=ht.core("snes9x"))
    parser.add_argument("--gif", action="store_true", help="Export a silent side-by-side animation")
    parser.add_argument("--pixels", action="store_true", help="Audit every RGB5 pixel of frames 813..2100")
    args = parser.parse_args()
    assert args.snes_rom.is_file() and args.snes_core.is_file(), "Supply the user's ROM and a local SNES core"
    OUT.mkdir(parents=True, exist_ok=True)
    animation = [] if args.gif else None
    sampled_pixel_errors = {}
    pixel_reference = {} if args.pixels else None
    all_pixel_errors = {}
    reference = get_snes_reference(args.snes_rom, args.snes_core, animation, pixel_reference)
    probe = GbaProbe()
    trace = {}
    try:
        # Select during startup requests the cartridge artwork for the exact audit.
        probe.gba.keys.add(ht.BTN_SELECT)
        for frame in range(1, LAST_FRAME + 1):
            if frame == 100:
                probe.gba.keys.discard(ht.BTN_SELECT)
            probe.gba.run(1)
            raw = probe.snapshot()
            trace[frame] = read_intro(probe, raw)
            if pixel_reference is not None and frame >= PIXEL_AUDIT_FIRST:
                actual = Image.frombytes("RGB", (240, 160), bytes(probe.gba.last_rgb))
                all_pixel_errors[frame] = different_rgb5_pixels(pixel_reference.pop(frame), actual)
            if animation is not None and frame % 4 == 0:
                index = frame // 4 - 1
                actual = Image.frombytes("RGB", (240, 160), bytes(probe.gba.last_rgb))
                sampled_pixel_errors[frame] = different_rgb5_pixels(animation[index], actual)
                pair = Image.new("RGB", (480, 180))
                pair.paste(animation[index], (0, 20))
                pair.paste(actual, (240, 20))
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
            for key in ("size", "scroll", "swing", "width", "arc", "emblem", "groups", "waves"):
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
    rgb5_differences = {}
    for row, frame in enumerate(POINTS):
        ref = fit_reference(Image.open(OUT / f"title_snes_f{frame:04d}.png").convert("RGB"))
        gba = Image.open(OUT / f"title_gba_f{frame:04d}.png").convert("RGB")
        sheet.paste(ref, (0, row * 180 + 20))
        sheet.paste(gba, (240, row * 180 + 20))
        score = silhouette_score(ref, gba)
        scores[frame] = score
        rgb5_differences[frame] = different_rgb5_pixels(ref, gba)
        labels.text((4, row * 180 + 3), f"SNES fitted / f{frame}", fill="white")
        labels.text((244, row * 180 + 3), f"GBA / silhouette {score:.3f}", fill="white")
    sheet.save(OUT / "title_snes_gba_comparison.png")
    report = {"gba_rom_sha256": hashlib.sha256(probe.gba.rom_data).hexdigest(),
              "reference_transform": "centred exact 5/7, pixel centres, x offset -40",
              "snes": reference, "gba": trace, "differing_fields": differences,
              "max_hardware_drift": drift, "silhouette": scores,
              "rgb5_differing_pixels": rgb5_differences,
              "rgb5_sampled_frames": sampled_pixel_errors,
              "rgb5_all_late_frames": all_pixel_errors}
    (OUT / "title_comparison.json").write_text(json.dumps(report), encoding="utf-8")
    if animation:
        animation[0].save(OUT / "title_snes_gba_comparison.gif", save_all=True,
                          append_images=animation[1:], loop=0,
                          duration=[60 if i % 3 == 2 else 70 for i in range(len(animation))])
    print("[COMPARE] Foreground scores:", scores)
    print("[COMPARE] Pixels with different RGB5 values:", rgb5_differences)
    assert compared == LAST_FRAME - 154, "Not every animated hardware frame was compared"
    assert not differences, f"Native state diverged from SNES: {differences[:3]}"
    assert drift == 0, f"Intro playback diverged from the SNES frame clock: drift={drift}"
    late_samples = {f: n for f, n in sampled_pixel_errors.items() if f >= PIXEL_AUDIT_FIRST}
    assert not any(late_samples.values()), "A sampled unrotated title frame differs"
    if args.pixels:
        assert len(all_pixel_errors) == LAST_FRAME - PIXEL_AUDIT_FIRST + 1
        assert not any(all_pixel_errors.values()), "An unrotated title frame differs in RGB5"
        print(f"[PASS] All pixels identical in RGB5 for {len(all_pixel_errors)} consecutive frames")
    for frame, score in scores.items():
        # Locked to verified b89a920 metrics (Mode 7 f-1 lag + center_round).
        threshold = 0.99 if frame == 180 else 0.995
        assert score >= threshold, f"Title silhouette differs at f{frame}: {score:.3f}"
    for frame, limit in ((180, 2700), (300, 200), (540, 450), (780, 200)):
        assert rgb5_differences[frame] <= limit, f"Rotating title regressed at f{frame}: {rgb5_differences[frame]}"
    for frame in (840, 1080, 1200, 1440, 1560, 1800):
        assert rgb5_differences[frame] == 0, f"Unrotated title differs at f{frame}"
    for frame, box in ((180, (128, 124, 211, 160)), (1800, (88, 124, 152, 134))):
        ref = fit_reference(Image.open(OUT / f"title_snes_f{frame:04d}.png").convert("RGB")).crop(box)
        gba = Image.open(OUT / f"title_gba_f{frame:04d}.png").convert("RGB").crop(box)
        assert sum(foreground(gba).histogram()[1:]) > 25, "Missing copyright artwork"
        assert different_rgb5_pixels(ref, gba) == 0, "Copyright differs from the original artwork"
    print("[PASS] SNES state/visual comparison, copyright, attract return, menu and Field entry")
    check_native_print()


if __name__ == "__main__":
    main()
