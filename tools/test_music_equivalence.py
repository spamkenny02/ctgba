"""Compare raw PCM bytes from the old and current mixers on real ARM7TDMI.

Builds two temporary diagnostic ROMs using the existing local objects/data.
The drivers call the music API directly (not a natural gameplay test). They
cover the complete title interval, four other song IDs, pauses and existing
sound effects. No audio files or cartridge bytes are written to the report.
"""
import argparse
import hashlib
import json
import re
import subprocess
from pathlib import Path

from gba_probe import BASE, GbaProbe

CALLS = 4096
SAMPLES = 304
DEVKIT = Path(r"D:\devkitPro")
BUILD = BASE / "build" / "music_equivalence"
DRIVER = r'''
#include "MUSIC_SOURCE"
volatile u32 gba_audio_probe_done;
int main(void)
{
    irq_init(NULL); irq_add(II_VBLANK,NULL);
    gba_state_init(); data_load(false); gba_video_init(); gba_music_init();
    irq_disable(II_VCOUNT); /* This offline driver mixes each page manually. */
    for (u32 call=0;call<4096;call++) {
        if(call==0) { gba_music_play(0x30); }
        if(call==2048) { gba_music_play(0x1E); }
        if(call==2560) { gba_music_play(0x05); }
        if(call==3072) { gba_music_play(0x14); }
        if(call==3584) { gba_music_play(0x00); }
        if(call==2368) { gba_music_pause(true); }
        if(call==2400) { gba_music_pause(false); }
        if(call>=2048 && (call&127)==16) { gba_sfx_play((u8)(1+(call/128)%6)); }
        VBlankIntrWait();
        gba_music_mix_frame();
        __asm__ volatile("" ::: "memory");
        gba_audio_probe_done=call+1;
    }
    for(;;) { VBlankIntrWait(); }
}
'''


def run(command):
    subprocess.run([str(x) for x in command], cwd=BASE, check=True)


def build_driver(source, name, objects):
    driver = BUILD / f"{name}.c"
    driver.write_text(DRIVER.replace("MUSIC_SOURCE", source.resolve().as_posix()), encoding="utf-8")
    cc = DEVKIT / "devkitARM/bin/arm-none-eabi-gcc.exe"
    flags = ["-mcpu=arm7tdmi", "-mtune=arm7tdmi", "-mthumb", "-mthumb-interwork",
             "-O2", "-Wall", "-std=gnu11", "-ffunction-sections", "-fdata-sections",
             "-Iinclude", "-Isrc", "-I../ct/src", "-Ibuild/sound",
             f"-I{DEVKIT.as_posix()}/libtonc/include", "-DDATA_ONLY"]
    shell = BUILD / "shell.o"
    if not shell.exists():
        run([cc, *flags, "-Dmain=gba_unused_main", "-c", "src/real_main.c", "-o", shell])
    obj = BUILD / f"{name}.o"
    run([cc, *flags, "-c", driver, "-o", obj])
    linked = [str(shell) if x == "build/real_main.o" else str(obj) if x == "build/gba_music.o" else x
              for x in objects]
    elf, rom = BUILD / f"{name}.elf", BUILD / f"{name}.gba"
    run([cc, "-specs=gba_ct.specs", "-mthumb", "-mthumb-interwork", *linked,
         f"-L{DEVKIT.as_posix()}/libtonc/lib", "-ltonc", "-lm", "-o", elf])
    run([DEVKIT / "devkitARM/bin/arm-none-eabi-objcopy.exe", "-O", "binary", elf, rom])
    run([DEVKIT / "tools/bin/gbafix.exe", rom])
    return rom, elf


def capture(rom, elf, label):
    probe = GbaProbe(rom, elf)
    completed = 0
    pcm = bytearray()
    try:
        for frame in range(CALLS * 3 + 1000):
            probe.gba.run(1)
            raw = probe.snapshot()
            count = probe.read_u32(probe.syms["gba_audio_probe_done"], raw)
            if count == completed:
                continue
            assert count == completed + 1, f"Missed a completed buffer: {completed}->{count}"
            # A following call may have started. Count parity identifies the
            # completed buffer independently of the mixer's working s_half.
            offset = ((count - 1) & 1) * SAMPLES
            pcm.extend(probe.read_bytes(probe.syms["s_buf_l"] + offset, SAMPLES, raw))
            pcm.extend(probe.read_bytes(probe.syms["s_buf_r"] + offset, SAMPLES, raw))
            completed = count
            if count % 512 == 0:
                print(f"[{label}] {count}/{CALLS} complete buffers", flush=True)
            if count == CALLS:
                return bytes(pcm), frame + 1
        raise AssertionError(f"Driver stopped at {completed}/{CALLS} calls")
    finally:
        probe.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference-commit", default="d322edc")
    parser.add_argument("--candidate-source", type=Path, default=BASE / "src/gba_music.c")
    args = parser.parse_args()
    BUILD.mkdir(parents=True, exist_ok=True)
    old_source = subprocess.check_output(
        ["git", "show", f"{args.reference_commit}:src/gba_music.c"], cwd=BASE)
    reference = BUILD / "reference_music.c"
    reference.write_bytes(old_source)
    candidate_source = BUILD / "candidate_music.c"
    candidate_bytes = args.candidate_source.read_bytes()
    candidate_source.write_bytes(candidate_bytes)
    script = (BASE / "build_realgame.ps1").read_text(encoding="utf-8-sig")
    objects = re.findall(r'"([^"]+)"', script.split("$objs = @(")[1].split("\n)")[0])
    # Recompile the harmless entry-point alias for this exact source tree.
    shell = BUILD / "shell.o"
    if shell.exists():
        shell.unlink()
    old = build_driver(reference, "reference", objects)
    new = build_driver(candidate_source, "candidate", objects)
    baseline, old_frames = capture(*old, "reference")
    candidate, new_frames = capture(*new, "candidate")
    assert len(baseline) == len(candidate) == CALLS * SAMPLES * 2
    first = next((i for i, (a, b) in enumerate(zip(baseline, candidate)) if a != b), None)
    report = {
        "reference_commit": args.reference_commit,
        "candidate_source_sha256": hashlib.sha256(candidate_bytes).hexdigest(),
        "reference_rom_sha256": hashlib.sha256(old[0].read_bytes()).hexdigest(),
        "candidate_rom_sha256": hashlib.sha256(new[0].read_bytes()).hexdigest(),
        "buffers": CALLS, "stereo_pcm_bytes": len(candidate),
        "reference_hardware_frames": old_frames, "candidate_hardware_frames": new_frames,
        "first_differing_byte": first, "pcm_sha256": hashlib.sha256(candidate).hexdigest(),
    }
    (BASE / "build/tests/music_equivalence.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    assert first is None, f"PCM changed at byte {first}, buffer {first // (SAMPLES * 2)}"
    print(f"[PASS] {CALLS} calls, {len(candidate):,} raw PCM bytes identical")


if __name__ == "__main__":
    main()
