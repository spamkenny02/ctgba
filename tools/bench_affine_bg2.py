"""Original-art GBA BG2 affine placement/sampling & ARM7TDMI cycle benchmark.

Builds a standalone GBA ROM under build/bench_affine/ using 100% procedurally
generated geometry (checkerboard, concentric rings, crosshair, synthetic
pendulum, 1 px tick marks — zero external or copyrighted assets).

Measures on the real mgba_libretro.dll core:
  1. Placement error (centroid shift) & sampling error (RGB5 differing pixels,
     RMSE) for three fixed-point BG2 matrix strategies vs a float64 reference:
       - corner_trunc   : integer truncation Q8, top-left (x, y) sample
       - center_round   : nearest-rounded Q8, pixel-center (+0.5, +0.5) sample
       - center_hblank  : center_round + per-scanline Q16 BG2X/BG2Y HBlank ISR
  2. Exact ARM7TDMI cycle counts via cascaded hardware timers TM2/TM3
     (16.777216 MHz, 280,896 cycles/frame budget).

Outputs (ignored by Git):
  - build/tests/bench_affine_bg2.json
  - build/tests/bench_affine_bg2.png
"""
import json
import math
import shutil
import struct
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw

BASE = Path(__file__).resolve().parent.parent
WORK = BASE / "build" / "bench_affine"
OUT = BASE / "build" / "tests"
DEVKITARM = Path(r"D:\devkitPro\devkitARM\bin")
LIBTONC = Path(r"D:\devkitPro\libtonc")
GBAFIX = Path(r"D:\devkitPro\tools\bin\gbafix.exe")

sys.path.insert(0, str(BASE / "tools"))
import headless_test as ht

# Palette: 16 original colors (index 0 = black/transparent)
PAL_RGB = [
    (0, 0, 0),
    (248, 248, 248),  # 1 white crosshair
    (248, 192, 32),   # 2 gold ring / bob
    (200, 128, 16),   # 3 dark gold
    (48, 144, 248),   # 4 cyan checker A
    (24, 72, 168),    # 5 blue checker B
    (248, 72, 72),    # 6 red axis / tip
    (64, 224, 120),   # 7 green ring
    (160, 160, 184),  # 8 steel tick
    (248, 248, 112),  # 9 highlight
] + [(0, 0, 0)] * 6

# Test cases: (name, angle_deg, inv_scale_q8_float, pivot_sx, pivot_sy, tex_px, tex_py)
# Note: inv_scale = 1.4 mimics 7/5 downsampling of a larger source canvas.
CASES = [
    ("vert_1x",      0.0,   1.0, 120.0,  20.0, 128.0,  32.0),
    ("vert_7_5",     0.0,   1.4, 120.0,  20.0, 128.0,  32.0),
    ("tilt_m12_7_5", -12.0, 1.4, 120.0,  16.0, 128.0,  32.0),
    ("tilt_p29_7_5", 29.0,  1.4, 120.0,  16.0, 128.0,  32.0),
    ("rot_45_1p25",  45.0,  1.25, 120.0, 80.0, 128.0, 112.0),
    ("zoom_0p7",     18.0,  0.7, 120.0,  80.0, 128.0, 112.0),
]


def rgb_to_bgr15(r, g, b):
    return ((b >> 3) << 10) | ((g >> 3) << 5) | (r >> 3)


def make_original_texture():
    """Generate a 256x256 indexed test texture with crisp geometric features."""
    tex = bytearray(256 * 256)
    cx, cy = 128, 112
    for y in range(256):
        for x in range(256):
            idx = 0
            # Subtle 16x16 checkerboard frame inside [48..208] x [32..224]
            if 48 <= x < 208 and 32 <= y < 224:
                cb = ((x // 16) + (y // 16)) & 1
                if x < 56 or x >= 200 or y < 40 or y >= 216:
                    idx = 4 if cb else 5
            # Synthetic pendulum rod from (128, 32) to (128, 112)
            if 32 <= y < 112 and abs(x - 128) <= 1:
                idx = 2 if x == 128 else 3
            # Concentric rings around bob center (128, 112)
            dx, dy = x - cx, y - cy
            d = math.hypot(dx, dy)
            if d <= 44.0:
                if d >= 38.0:
                    idx = 3
                elif d >= 32.0:
                    idx = 2
                elif d >= 26.0:
                    idx = 7
                elif d >= 20.0:
                    idx = 5 if ((dx + dy) & 8) else 4
                elif d >= 10.0:
                    idx = 2
                else:
                    idx = 9 if (dx < 0 and dy < 0) else 6
            # Lower spike tip
            if 156 <= y < 192:
                half = max(0, int((192 - y) * 5 / 36))
                if abs(dx) <= half:
                    idx = 6 if abs(dx) <= 1 else 2
            # 1-px crosshair ticks every 16 px
            if y == cy and 48 <= x < 208 and (x % 2 == 0):
                idx = 1 if (x % 16 == 0) else 8
            if x == cx and 32 <= y < 224 and (y % 2 == 0):
                idx = 1 if (y % 16 == 0) else 8
            tex[y * 256 + x] = idx
    return bytes(tex)


def tex_to_gba_affine_c(tex):
    """Pack 256x256 8bpp pixels into 256 unique-ish 8x8 tiles + 32x32 affine map.

    To fit comfortably inside 256 8bpp tiles, we only store non-empty tiles and
    deduplicate identical tiles!
    """
    tile_map = {}
    tiles = [bytearray(64)]  # tile 0 = all transparent
    tile_map[bytes(64)] = 0
    sbb = bytearray(32 * 32)
    for ty in range(32):
        for tx in range(32):
            block = bytearray(64)
            for py in range(8):
                row_off = (ty * 8 + py) * 256 + tx * 8
                block[py * 8:py * 8 + 8] = tex[row_off:row_off + 8]
            key = bytes(block)
            tid = tile_map.get(key)
            if tid is None:
                if len(tiles) >= 256:
                    # Fallback: reuse closest already-allocated non-empty tile
                    tid = 1
                else:
                    tid = len(tiles)
                    tile_map[key] = tid
                    tiles.append(block)
            sbb[ty * 32 + tx] = tid
    return tiles, sbb


def render_float64_reference(tex, case):
    """Ideal nearest-neighbor sampling at exact pixel centers (x+0.5, y+0.5)."""
    _, ang_deg, scale, psx, psy, tpx, tpy = case
    rad = math.radians(ang_deg)
    a = math.cos(rad) * scale
    b = math.sin(rad) * scale
    im = Image.new("RGB", (240, 160), (0, 0, 0))
    px = im.load()
    for y in range(160):
        dy = (y + 0.5) - psy
        for x in range(240):
            dx = (x + 0.5) - psx
            u = tpx + a * dx + b * dy
            v = tpy - b * dx + a * dy
            iu, iv = int(math.floor(u)), int(math.floor(v))
            if 0 <= iu < 256 and 0 <= iv < 256:
                ci = tex[iv * 256 + iu]
                if ci:
                    r, g, bl = PAL_RGB[ci]
                    px[x, y] = (r, g, bl)
    return im


def generate_c_source(tiles, sbb):
    pal_words = ", ".join(f"0x{rgb_to_bgr15(*c):04X}u" for c in PAL_RGB)
    tile_bytes = b"".join(bytes(t) for t in tiles)
    tile_hex = ", ".join(f"0x{b:02X}" for b in tile_bytes)
    map_hex = ", ".join(f"0x{b:02X}" for b in sbb)

    case_rows = []
    for name, ang_deg, scale, psx, psy, tpx, tpy in CASES:
        rad = math.radians(ang_deg)
        # Q16 matrix components for exact fixed-point reference inside ROM
        a_q16 = int(round(math.cos(rad) * scale * 65536.0))
        b_q16 = int(round(math.sin(rad) * scale * 65536.0))
        psx_q8 = int(round(psx * 256.0))
        psy_q8 = int(round(psy * 256.0))
        tpx_q8 = int(round(tpx * 256.0))
        tpy_q8 = int(round(tpy * 256.0))
        case_rows.append(
            f"    {{ {a_q16}, {b_q16}, {psx_q8}, {psy_q8}, {tpx_q8}, {tpy_q8} }}"
        )
    cases_c = ",\n".join(case_rows)

    return f"""/* Auto-generated original-art BG2 affine & ARM7TDMI cycle benchmark. */
#include <tonc.h>
#include <stdint.h>

typedef struct Case {{
    int32_t a_q16, b_q16;
    int32_t psx_q8, psy_q8;
    int32_t tpx_q8, tpy_q8;
}} Case;

/* Results readable via savestate EWRAM offset (0x02000000). */
typedef struct BenchResults {{
    uint32_t magic;
    uint32_t cycles_corner;
    uint32_t cycles_center;
    uint32_t cycles_hblank_prep;
    uint32_t cycles_crc32_bit;
    uint32_t cycles_crc32_nibble;
    uint32_t crc32_check;
    uint32_t cur_case;
    uint32_t cur_mode;
    int32_t  last_pa, last_pb, last_pc, last_pd, last_bg2x, last_bg2y;
}} BenchResults;

__attribute__((section(".ewram")))
volatile BenchResults g_bench;

static const u16 k_pal[16] = {{ {pal_words} }};
static const u8 k_tiles[{len(tile_bytes)}] __attribute__((aligned(4))) = {{ {tile_hex} }};
static const u8 k_map[{len(sbb)}] __attribute__((aligned(4))) = {{ {map_hex} }};
static const Case k_cases[{len(CASES)}] = {{
{cases_c}
}};

/* Per-scanline BG2X/BG2Y table in IWRAM for mode 2 (HBlank compensation). */
static int32_t s_line_x[160];
static int32_t s_line_y[160];
static volatile uint32_t s_use_hblank = 0;

static inline uint32_t timer_start(void)
{{
    REG_TM2CNT_H = 0;
    REG_TM3CNT_H = 0;
    REG_TM2CNT_L = 0;
    REG_TM3CNT_L = 0;
    REG_TM3CNT_H = TM_ENABLE | TM_CASCADE;
    REG_TM2CNT_H = TM_ENABLE | TM_FREQ_1;
    return 0;
}}

static inline uint32_t timer_stop(void)
{{
    REG_TM2CNT_H = 0;
    uint32_t lo = REG_TM2CNT_L;
    uint32_t hi = REG_TM3CNT_L;
    REG_TM3CNT_H = 0;
    return (hi << 16) | lo;
}}

IWRAM_CODE static void hblank_isr(void)
{{
    if (!s_use_hblank) {{ return; }}
    uint32_t v = REG_VCOUNT;
    if (v < 159u) {{
        REG_BG2X = s_line_x[v + 1u];
        REG_BG2Y = s_line_y[v + 1u];
    }} else if (v == 227u) {{
        REG_BG2X = s_line_x[0];
        REG_BG2Y = s_line_y[0];
    }}
}}

/* Mode 0: integer truncation Q8, top-left (x, y) sample. */
static void compute_corner_trunc(const Case *c, int32_t *pa, int32_t *pb,
                                 int32_t *bx, int32_t *by)
{{
    int32_t a = c->a_q16 / 256;
    int32_t b = c->b_q16 / 256;
    *pa = a; *pb = b;
    *bx = c->tpx_q8 - ((a * c->psx_q8 + b * c->psy_q8) >> 8);
    *by = c->tpy_q8 - ((-b * c->psx_q8 + a * c->psy_q8) >> 8);
}}

/* Mode 1: pure int32 nearest-rounded Q8 + pixel-center (+0.5, +0.5) sample. */
static inline int32_t rshift_round32(int32_t v, int shift)
{{
    int32_t half = 1 << (shift - 1);
    return (v >= 0 ? (v + half) : (v - half)) >> shift;
}}

static void compute_center_round(const Case *c, int32_t *pa, int32_t *pb,
                                 int32_t *bx, int32_t *by)
{{
    int32_t a = rshift_round32(c->a_q16, 8);
    int32_t b = rshift_round32(c->b_q16, 8);
    int32_t psx_c = c->psx_q8 - 128; /* sample at x + 0.5 */
    int32_t psy_c = c->psy_q8 - 128; /* sample at y + 0.5 */
    *pa = a; *pb = b;
    *bx = c->tpx_q8 - rshift_round32(a * psx_c + b * psy_c, 8);
    *by = c->tpy_q8 - rshift_round32(-b * psx_c + a * psy_c, 8);
}}

/* Mode 2: exact Q8 horizontal match at x=0 (matches hardware PA/PB) + pure int32
 * incremental Q16 row starts loaded via HBlank (eliminates vertical Q8 drift). */
static void compute_hblank_table(const Case *c, int32_t *pa, int32_t *pb)
{{
    int32_t a = rshift_round32(c->a_q16, 8);
    int32_t b = rshift_round32(c->b_q16, 8);
    *pa = a; *pb = b;
    int32_t psx_c = c->psx_q8 - 128;
    int32_t psy_c = c->psy_q8 - 128;
    int32_t rx = (c->tpx_q8 << 8) - (a * psx_c + b * psy_c);
    int32_t ry = (c->tpy_q8 << 8) - (-b * psx_c + a * psy_c);
    for (int y = 0; y < 160; y++) {{
        s_line_x[y] = rshift_round32(rx, 8);
        s_line_y[y] = rshift_round32(ry, 8);
        rx += c->b_q16;
        ry += c->a_q16;
    }}
}}

static uint32_t bench_crc32_bit(const uint8_t *data, uint32_t n)
{{
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n; i++) {{
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {{
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(crc & 1u));
        }}
    }}
    return ~crc;
}}

/* Compact 64-byte ROM nibble table: ~10x faster than bit-by-bit on ARM7TDMI. */
static const uint32_t k_crc32_nibble[16] = {{
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu,
    0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
    0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu,
}};

static uint32_t bench_crc32_nibble(const uint8_t *data, uint32_t n)
{{
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n; i++) {{
        crc ^= data[i];
        crc = (crc >> 4) ^ k_crc32_nibble[crc & 0x0Fu];
        crc = (crc >> 4) ^ k_crc32_nibble[crc & 0x0Fu];
    }}
    return ~crc;
}}

static void apply_case_mode(uint32_t ci, uint32_t mode)
{{
    const Case *c = &k_cases[ci];
    int32_t pa = 0, pb = 0, bx = 0, by = 0;
    if (mode == 0) {{
        s_use_hblank = 0;
        compute_corner_trunc(c, &pa, &pb, &bx, &by);
    }} else if (mode == 1) {{
        s_use_hblank = 0;
        compute_center_round(c, &pa, &pb, &bx, &by);
    }} else {{
        compute_hblank_table(c, &pa, &pb);
        bx = s_line_x[0];
        by = s_line_y[0];
        s_use_hblank = 1;
    }}
    REG_BG2PA = (s16)pa;
    REG_BG2PB = (s16)pb;
    REG_BG2PC = (s16)-pb;
    REG_BG2PD = (s16)pa;
    REG_BG2X = bx;
    REG_BG2Y = by;
    g_bench.cur_case = ci;
    g_bench.cur_mode = mode;
    g_bench.last_pa = pa;
    g_bench.last_pb = pb;
    g_bench.last_pc = -pb;
    g_bench.last_pd = pa;
    g_bench.last_bg2x = bx;
    g_bench.last_bg2y = by;
}}

int main(void)
{{
    irq_init(NULL);
    irq_enable(II_VBLANK);
    irq_add(II_HBLANK, hblank_isr);

    /* Clear screen and load original palette, tiles (CBB 0), and 32x32 affine map (SBB 24). */
    pal_bg_mem[0] = 0;
    for (int i = 0; i < 16; i++) {{ pal_bg_mem[i] = k_pal[i]; }}
    volatile u16 *dst_t = (volatile u16 *)&tile_mem[0][0];
    const u16 *src_t = (const u16 *)k_tiles;
    for (unsigned i = 0; i < sizeof(k_tiles) / 2; i++) {{ dst_t[i] = src_t[i]; }}
    volatile u16 *dst_m = (volatile u16 *)se_mem[24];
    const u16 *src_m = (const u16 *)k_map;
    for (unsigned i = 0; i < sizeof(k_map) / 2; i++) {{ dst_m[i] = src_m[i]; }}

    REG_BG2CNT = BG_CBB(0) | BG_SBB(24) | BG_AFF_32x32;
    REG_DISPCNT = 0;

    /* Profile matrix setup + CRC-32(2048 B) using real hardware timers 2/3. */
    volatile int32_t sink_pa, sink_pb, sink_bx, sink_by;
    int32_t pa, pb, bx, by;

    timer_start();
    for (int rep = 0; rep < 100; rep++) {{
        compute_corner_trunc(&k_cases[2], &pa, &pb, &bx, &by);
        sink_pa = pa; sink_pb = pb; sink_bx = bx; sink_by = by;
    }}
    g_bench.cycles_corner = timer_stop() / 100u;

    timer_start();
    for (int rep = 0; rep < 100; rep++) {{
        compute_center_round(&k_cases[2], &pa, &pb, &bx, &by);
        sink_pa = pa; sink_pb = pb; sink_bx = bx; sink_by = by;
    }}
    g_bench.cycles_center = timer_stop() / 100u;

    timer_start();
    compute_hblank_table(&k_cases[2], &pa, &pb);
    g_bench.cycles_hblank_prep = timer_stop();

    timer_start();
    uint32_t crc_bit = bench_crc32_bit(k_tiles, 2048u);
    g_bench.cycles_crc32_bit = timer_stop();

    timer_start();
    uint32_t crc_nib = bench_crc32_nibble(k_tiles, 2048u);
    g_bench.cycles_crc32_nibble = timer_stop();
    g_bench.crc32_check = (crc_bit == crc_nib) ? crc_nib : 0u;

    (void)sink_pa; (void)sink_pb; (void)sink_bx; (void)sink_by;

    VBlankIntrWait();
    apply_case_mode(0u, 0u);
    REG_DISPCNT = DCNT_MODE1 | DCNT_BG2;
    g_bench.magic = 0x424E4331u; /* 'BNC1' */
    /* Cycle through (case, mode) pairs; hold each for 5 frames for clean capture. */
    for (;;) {{
        for (uint32_t ci = 0; ci < {len(CASES)}u; ci++) {{
            for (uint32_t mode = 0; mode < 3u; mode++) {{
                VBlankIntrWait();
                apply_case_mode(ci, mode);
                for (int hold = 0; hold < 5; hold++) {{
                    VBlankIntrWait();
                }}
            }}
        }}
    }}
}}
"""


def build_rom(tiles, sbb):
    WORK.mkdir(parents=True, exist_ok=True)
    c_path = WORK / "bench_main.c"
    o_path = WORK / "bench_main.o"
    elf_path = WORK / "bench_affine.elf"
    gba_path = WORK / "bench_affine.gba"
    c_path.write_text(generate_c_source(tiles, sbb), encoding="utf-8")

    gcc = str(DEVKITARM / "arm-none-eabi-gcc.exe")
    objcopy = str(DEVKITARM / "arm-none-eabi-objcopy.exe")
    subprocess.run([
        gcc, "-mthumb", "-mthumb-interwork", "-mcpu=arm7tdmi", "-O2", "-Wall",
        f"-I{LIBTONC / 'include'}", "-c", str(c_path), "-o", str(o_path),
    ], check=True)
    subprocess.run([
        gcc, "-mthumb", "-mthumb-interwork", "-mcpu=arm7tdmi",
        "-specs=gba.specs", str(o_path),
        f"-L{LIBTONC / 'lib'}", "-ltonc", "-o", str(elf_path),
    ], check=True)
    subprocess.run([objcopy, "-O", "binary", str(elf_path), str(gba_path)], check=True)
    subprocess.run([str(GBAFIX), str(gba_path)], check=True)
    return gba_path, elf_path


def img_metrics(ref, cand):
    d_rgb5 = ImageChops.difference(ref.point(lambda x: x >> 3), cand.point(lambda x: x >> 3))
    r, g, b = d_rgb5.split()
    diff_px = sum(ImageChops.lighter(ImageChops.lighter(r, g), b).histogram()[1:])

    # Centroid shift (placement error)
    def centroid(im):
        px = im.load()
        sx = sy = n = 0
        for y in range(160):
            for x in range(240):
                rr, gg, bb = px[x, y]
                if rr + gg + bb > 24:
                    sx += x; sy += y; n += 1
        return (sx / n, sy / n) if n else (0.0, 0.0)

    cr = centroid(ref)
    cc = centroid(cand)
    # RMSE over RGB8
    d8 = ImageChops.difference(ref, cand)
    hist = d8.histogram()
    sq = sum((i % 256) ** 2 * c for i, c in enumerate(hist))
    rmse = math.sqrt(sq / (240 * 160 * 3))
    return {
        "rgb5_diff_pixels": diff_px,
        "dx_px": round(cc[0] - cr[0], 3),
        "dy_px": round(cc[1] - cr[1], 3),
        "rmse_rgb8": round(rmse, 3),
    }


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    tex = make_original_texture()
    tiles, sbb = tex_to_gba_affine_c(tex)
    print(f"[GEN] Original 256x256 texture -> {len(tiles)} unique 8bpp tiles")
    # Build exact 256x256 texture matching what GBA loaded (post-dedup)
    tex_loaded = bytearray(256 * 256)
    for ty in range(32):
        for tx in range(32):
            tid = sbb[ty * 32 + tx]
            t = tiles[tid]
            for py in range(8):
                off = (ty * 8 + py) * 256 + tx * 8
                tex_loaded[off:off + 8] = t[py * 8:py * 8 + 8]
    tex_loaded = bytes(tex_loaded)

    gba_path, elf_path = build_rom(tiles, sbb)
    # Read g_bench address via nm
    nm_out = subprocess.check_output([
        str(DEVKITARM / "arm-none-eabi-nm.exe"), str(elf_path)
    ], text=True)
    syms = {}
    for line in nm_out.splitlines():
        parts = line.split()
        if len(parts) == 3:
            syms[parts[2]] = int(parts[0], 16)
    g_bench_addr = syms["g_bench"]

    gba = ht.HeadlessGBA(str(gba_path))
    import ctypes
    gba.lib.retro_serialize_size.restype = ctypes.c_size_t
    gba.lib.retro_serialize.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
    gba.lib.retro_serialize.restype = ctypes.c_bool

    def read_bench():
        sz = gba.lib.retro_serialize_size()
        buf = ctypes.create_string_buffer(sz)
        assert gba.lib.retro_serialize(buf, sz)
        raw = buf.raw
        off = 0x021000 + (g_bench_addr - 0x02000000)
        return struct.unpack_from("<9I6i", raw, off)

    sheet = Image.new("RGB", (240 * 4, 180 * len(CASES)), (12, 12, 16))
    draw = ImageDraw.Draw(sheet)
    results = {"unique_tiles": len(tiles), "cases": [], "cycles": {}}
    try:
        # Wait until ROM finishes profiling and sets magic 'BNC1'
        for _ in range(30):
            vals = read_bench()
            if vals[0] == 0x424E4331:
                break
            gba.run(1)
        assert vals[0] == 0x424E4331, f"Bench did not init, magic={hex(vals[0])}"
        for ci, case in enumerate(CASES):
            ref = render_float64_reference(tex_loaded, case)
            row_y = ci * 180
            sheet.paste(ref, (0, row_y + 20))
            draw.text((4, row_y + 3), f"{case[0]} (float64 ref)", fill="white")
            entry = {"name": case[0], "angle_deg": case[1], "inv_scale": case[2], "modes": {}}
            for mode, mname in enumerate(("corner_trunc", "center_round", "center_hblank")):
                # Wait until g_bench shows exact (ci, mode), then wait 2 full VBlanks
                for _ in range(30):
                    vals = read_bench()
                    if vals[7] == ci and vals[8] == mode:
                        break
                    gba.run(1)
                else:
                    raise RuntimeError(f"Never reached case={ci} mode={mode} (last={vals[7]},{vals[8]})")
                gba.run(4)  # let HBlank / display latch settle cleanly
                cand = Image.frombytes("RGB", (240, 160), bytes(gba.last_rgb))
                m = img_metrics(ref, cand)
                m["regs"] = {
                    "pa": vals[9], "pb": vals[10], "pc": vals[11], "pd": vals[12],
                    "bg2x": vals[13], "bg2y": vals[14],
                }
                entry["modes"][mname] = m
                sheet.paste(cand, ((mode + 1) * 240, row_y + 20))
                draw.text(((mode + 1) * 240 + 4, row_y + 3),
                          f"{mname}: {m['rgb5_diff_pixels']} px ({m['dx_px']:+.2f},{m['dy_px']:+.2f})",
                          fill="yellow" if m["rgb5_diff_pixels"] > 0 else "lime")
                print(f"[{case[0]:12s} | {mname:13s}] diff={m['rgb5_diff_pixels']:4d} px  "
                      f"dc=({m['dx_px']:+.2f},{m['dy_px']:+.2f})  rmse={m['rmse_rgb8']:.2f}")
            results["cases"].append(entry)
        vals = read_bench()
        assert vals[0] == 0x424E4331, f"Bad bench magic: {hex(vals[0])}"
        results["cycles"] = {
            "corner_trunc_setup": vals[1],
            "center_round_setup": vals[2],
            "hblank_table_160_rows": vals[3],
            "crc32_2048b_bit": vals[4],
            "crc32_2048b_nibble": vals[5],
            "crc32_value": f"0x{vals[6]:08X}",
            "frame_budget_cycles": 280896,
        }
        print("[CYCLES]", results["cycles"])
    finally:
        gba.close()

    # Cross-check CRC-32 against Python zlib.crc32!
    import zlib
    expected_crc = zlib.crc32(b"".join(bytes(t) for t in tiles)[:2048]) & 0xFFFFFFFF
    actual_crc = int(results["cycles"]["crc32_value"], 16)
    assert actual_crc == expected_crc, f"CRC mismatch: {actual_crc:#x} != {expected_crc:#x}"
    print(f"[PASS] Hardware ARM7TDMI CRC-32 matches zlib: 0x{actual_crc:08X}")

    sheet.save(OUT / "bench_affine_bg2.png")
    (OUT / "bench_affine_bg2.json").write_text(json.dumps(results, indent=2), encoding="utf-8")
    print(f"[OK] Saved {OUT / 'bench_affine_bg2.png'} and .json")


if __name__ == "__main__":
    main()
