"""Standalone SRAM CTS2/CTS1 integrity & ARM7TDMI timing test (original data).

Compiles the real src/gba_core_bridge.c SRAM backend into a tiny headless GBA
ROM under build/test_sram_integrity/ with minimal stubs for unrelated APIs, and
exercises every hardware edge case on the real mgba_libretro.dll core:
  1. Multi-slot write/read isolation (game1.sav, game2.sav, game3.sav, common.sav)
  2. CTS2 header magic, length, and CRC-32 match Python zlib.crc32
  3. Single-bit payload corruption rejected by nshvc_save_read & gba_save_exists
  4. Corrupt length (0 and > max_payload) rejected
  5. Overflow write (bytes > max_payload) returns -1 & does not clobber slot
  6. Legacy CTS1 record read backward-compatibility
  7. nshvc_save_delete clears full 12-byte header and hides slot
  8. Hardware ARM7TDMI timer cycles for 1824 B write (incl. verify) & read
"""
import ctypes
import json
import struct
import subprocess
import sys
import zlib
from pathlib import Path

BASE = Path(__file__).resolve().parent.parent
WORK = BASE / "build" / "test_sram_integrity"
OUT = BASE / "build" / "tests"
DEVKITARM = Path(r"D:\devkitPro\devkitARM\bin")
LIBTONC = Path(r"D:\devkitPro\libtonc")
GBAFIX = Path(r"D:\devkitPro\tools\bin\gbafix.exe")

sys.path.insert(0, str(BASE / "tools"))
import headless_test as ht

HARNESS_C = r"""
#include "gba_platform.h"
#include "nshvc/nshvc.h"
#include <tonc.h>
#include <stdint.h>

/* Minimal stubs for non-SRAM symbols referenced in gba_core_bridge.c. */
u16 gba_input_held(void) { return 0; }
void gba_music_play(u8 song_id) { (void)song_id; }
void gba_music_pause(bool pause) { (void)pause; }
void gba_sfx_play(u8 sfx_id) { (void)sfx_id; }
u8 gba_music_song_mark(void) { return 0; }
extern bool gba_save_exists(void);

typedef struct SramTestResults {
    uint32_t magic;
    uint32_t passed_mask;
    uint32_t failed_mask;
    uint32_t cycles_write_1824;
    uint32_t cycles_read_1824;
    uint32_t cycles_write_common;
    uint32_t reserved;
} SramTestResults;

__attribute__((section(".ewram")))
volatile SramTestResults g_sram_res;

static uint8_t s_buf_a[2048];
static uint8_t s_buf_b[2048];
static uint8_t s_buf_big[2060];

static inline void timer_start(void)
{
    REG_TM2CNT_H = 0; REG_TM3CNT_H = 0;
    REG_TM2CNT_L = 0; REG_TM3CNT_L = 0;
    REG_TM3CNT_H = TM_ENABLE | TM_CASCADE;
    REG_TM2CNT_H = TM_ENABLE | TM_FREQ_1;
}

static inline uint32_t timer_stop(void)
{
    REG_TM2CNT_H = 0;
    uint32_t lo = REG_TM2CNT_L;
    uint32_t hi = REG_TM3CNT_L;
    REG_TM3CNT_H = 0;
    return (hi << 16) | lo;
}

static void record(int bit, int ok)
{
    if (ok) { g_sram_res.passed_mask |= (1u << bit); }
    else    { g_sram_res.failed_mask |= (1u << bit); }
}

static void fill_pattern(uint8_t *dst, uint32_t n, uint8_t seed)
{
    for (uint32_t i = 0; i < n; i++) {
        dst[i] = (uint8_t)((seed + i * 37u + (i >> 5)) & 0xFFu);
    }
}

static int eq_bytes(const uint8_t *a, const uint8_t *b, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        if (a[i] != b[i]) { return 0; }
    }
    return 1;
}

int main(void)
{
    irq_init(NULL);
    irq_enable(II_VBLANK);
    g_sram_res.passed_mask = 0;
    g_sram_res.failed_mask = 0;

    /* 0. Clean slate: delete all slots, gba_save_exists must be false. */
    nshvc_save_delete("game1.sav");
    nshvc_save_delete("game2.sav");
    nshvc_save_delete("game3.sav");
    nshvc_save_delete("common.sav");
    record(0, !gba_save_exists());

    /* 1. Multi-slot write/read isolation + hardware timing (1824 B payload). */
    fill_pattern(s_buf_a, 1824u, 0x11u);
    timer_start();
    int w1 = nshvc_save_write("game1.sav", s_buf_a, 1824u);
    g_sram_res.cycles_write_1824 = timer_stop();

    fill_pattern(s_buf_b, 1824u, 0x5Au);
    int w2 = nshvc_save_write("game2.sav", s_buf_b, 1824u);
    uint8_t c_in[200];
    fill_pattern(c_in, 200u, 0xC3u);
    timer_start();
    int wc = nshvc_save_write("common.sav", c_in, 200u);
    g_sram_res.cycles_write_common = timer_stop();

    uint8_t r_buf[2048];
    timer_start();
    size_t r1 = nshvc_save_read("game1.sav", r_buf, sizeof(r_buf));
    g_sram_res.cycles_read_1824 = timer_stop();
    int ok1 = (w1 == 0 && w2 == 0 && wc == 0 && r1 == 1824u && eq_bytes(r_buf, s_buf_a, 1824u));
    size_t r2 = nshvc_save_read("game2.sav", r_buf, sizeof(r_buf));
    int ok2 = (r2 == 1824u && eq_bytes(r_buf, s_buf_b, 1824u));
    size_t rc = nshvc_save_read("common.sav", r_buf, sizeof(r_buf));
    int okc = (rc == 200u && eq_bytes(r_buf, c_in, 200u));
    record(1, ok1 && ok2 && okc && gba_save_exists());

    /* 2. Overflow write refused (-1) and existing slot preserved intact. */
    fill_pattern(s_buf_big, 2040u, 0x99u);
    int w_over = nshvc_save_write("game1.sav", s_buf_big, 2040u);
    int w_zero = nshvc_save_write("game1.sav", s_buf_a, 0u);
    int w_unk  = nshvc_save_write("nope.sav", s_buf_a, 16u);
    size_t r1_after = nshvc_save_read("game1.sav", r_buf, sizeof(r_buf));
    record(2, w_over == -1 && w_zero == -1 && w_unk == -1 &&
              r1_after == 1824u && eq_bytes(r_buf, s_buf_a, 1824u));

    /* 3. Single-bit corruption in game1.sav payload must be rejected by CRC-32. */
    volatile u8 *s1 = GBA_SRAM_BASE + 0x0100u;
    s1[12u + 500u] ^= 0x01u;
    size_t r1_corrupt = nshvc_save_read("game1.sav", r_buf, sizeof(r_buf));
    /* game2 is still valid so gba_save_exists remains true until game2 deleted */
    int exists_with_g2 = gba_save_exists();
    nshvc_save_delete("game2.sav");
    int exists_none = gba_save_exists();
    record(3, r1_corrupt == 0u && exists_with_g2 && !exists_none);

    /* 4. Corrupt length (0 and > max_payload) in CTS2 rejected. */
    s1[0] = 'C'; s1[1] = 'T'; s1[2] = 'S'; s1[3] = '2';
    s1[4] = 0u; s1[5] = 0u; s1[6] = 0u; s1[7] = 0u;
    int rej_len0 = (nshvc_save_read("game1.sav", r_buf, sizeof(r_buf)) == 0u);
    s1[4] = 0xFFu; s1[5] = 0x0Fu;
    int rej_lenhi = (nshvc_save_read("game1.sav", r_buf, sizeof(r_buf)) == 0u);
    record(4, rej_len0 && rej_lenhi);

    /* 5. Legacy CTS1 backward compatibility in game3.sav. */
    volatile u8 *s3 = GBA_SRAM_BASE + 0x1100u;
    uint8_t leg[64];
    fill_pattern(leg, 64u, 0x77u);
    for (u32 i = 0; i < 64u; i++) { s3[8u + i] = leg[i]; }
    s3[4] = 64u; s3[5] = 0u; s3[6] = 0u; s3[7] = 0u;
    s3[0] = 'C'; s3[1] = 'T'; s3[2] = 'S'; s3[3] = '1';
    size_t r3 = nshvc_save_read("game3.sav", r_buf, sizeof(r_buf));
    record(5, r3 == 64u && eq_bytes(r_buf, leg, 64u) && gba_save_exists());

    /* 6. Delete clears 12-byte header and hides slot. */
    int del3 = nshvc_save_delete("game3.sav");
    int hdr_zero = 1;
    for (u32 i = 0; i < 12u; i++) { if (s3[i] != 0u) { hdr_zero = 0; } }
    record(6, del3 == 0 && hdr_zero && !gba_save_exists());

    /* 7. Rewrite game1.sav cleanly for Python-side CRC-32 & CTS2 check. */
    int w_final = nshvc_save_write("game1.sav", s_buf_a, 1824u);
    record(7, w_final == 0 && gba_save_exists());

    g_sram_res.magic = 0x53524D32u; /* 'SRM2' */
    for (;;) { VBlankIntrWait(); }
}
"""


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    harness_c = WORK / "harness.c"
    harness_c.write_text(HARNESS_C, encoding="utf-8")

    gcc = str(DEVKITARM / "arm-none-eabi-gcc.exe")
    objcopy = str(DEVKITARM / "arm-none-eabi-objcopy.exe")
    inc = [
        f"-I{BASE / 'include'}",
        f"-I{BASE.parent / 'ct' / 'src'}",
        f"-I{LIBTONC / 'include'}",
    ]
    objs = []
    for name, src in [
        ("harness.o", harness_c),
        ("gba_core_bridge.o", BASE / "src" / "gba_core_bridge.c"),
    ]:
        obj = WORK / name
        subprocess.run([
            gcc, "-mthumb", "-mthumb-interwork", "-mcpu=arm7tdmi", "-O2", "-Wall",
            *inc, "-c", str(src), "-o", str(obj),
        ], check=True)
        objs.append(str(obj))

    elf = WORK / "sram_test.elf"
    gba_path = WORK / "sram_test.gba"
    subprocess.run([
        gcc, "-mthumb", "-mthumb-interwork", "-mcpu=arm7tdmi",
        "-specs=gba.specs", *objs,
        f"-L{LIBTONC / 'lib'}", "-ltonc", "-o", str(elf),
    ], check=True)
    subprocess.run([objcopy, "-O", "binary", str(elf), str(gba_path)], check=True)
    subprocess.run([str(GBAFIX), str(gba_path)], check=True)

    nm_out = subprocess.check_output([
        str(DEVKITARM / "arm-none-eabi-nm.exe"), str(elf)
    ], text=True)
    syms = {}
    for line in nm_out.splitlines():
        parts = line.split()
        if len(parts) == 3:
            syms[parts[2]] = int(parts[0], 16)
    res_addr = syms["g_sram_res"]

    gba = ht.HeadlessGBA(str(gba_path))
    gba.lib.retro_serialize_size.restype = ctypes.c_size_t
    gba.lib.retro_serialize.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
    gba.lib.retro_serialize.restype = ctypes.c_bool
    gba.lib.retro_get_memory_data.argtypes = [ctypes.c_uint]
    gba.lib.retro_get_memory_data.restype = ctypes.c_void_p
    gba.lib.retro_get_memory_size.argtypes = [ctypes.c_uint]
    gba.lib.retro_get_memory_size.restype = ctypes.c_size_t
    try:
        for _ in range(60):
            gba.run(1)
            sz = gba.lib.retro_serialize_size()
            buf = ctypes.create_string_buffer(sz)
            assert gba.lib.retro_serialize(buf, sz)
            vals = struct.unpack_from("<7I", buf.raw, 0x021000 + (res_addr - 0x02000000))
            if vals[0] == 0x53524D32:
                break
        else:
            raise AssertionError("SRAM harness did not finish")

        magic, passed, failed, cyc_w, cyc_r, cyc_wc, _ = vals
        # Verify final game1.sav SRAM bytes independently with Python zlib.crc32
        sram_ptr = gba.lib.retro_get_memory_data(0)
        sram_sz = gba.lib.retro_get_memory_size(0)
        sram = ctypes.string_at(sram_ptr, sram_sz)
        slot_magic = sram[0x0100:0x0104]
        slot_len, slot_crc = struct.unpack_from("<II", sram, 0x0104)
        py_crc = zlib.crc32(sram[0x010C:0x010C + slot_len]) & 0xFFFFFFFF
        assert slot_magic == b"CTS2", f"Unexpected magic: {slot_magic!r}"
        assert slot_len == 1824, f"Unexpected len: {slot_len}"
        assert py_crc == slot_crc, f"CRC mismatch: {py_crc:#x} != {slot_crc:#x}"
    finally:
        gba.close()

    report = {
        "passed_mask": f"0x{passed:02X}",
        "failed_mask": f"0x{failed:02X}",
        "slot_magic": slot_magic.decode("ascii"),
        "slot_len": slot_len,
        "slot_crc32": f"0x{slot_crc:08X}",
        "cycles_write_1824b": cyc_w,
        "cycles_read_1824b": cyc_r,
        "cycles_write_common_200b": cyc_wc,
        "frame_budget_cycles": 280896,
    }
    (OUT / "sram_integrity.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps(report, indent=2))
    assert failed == 0 and passed == 0xFF, f"SRAM test failed: passed={passed:#x} failed={failed:#x}"
    print("[ALL PASS] SRAM CTS2/CTS1 integrity & timing suite OK")


if __name__ == "__main__":
    main()
