/* Native title scripts/art, sampled on one centred 5/7 pixel grid.
 * BG2 turns the pendulum; regular OBJ carry the original sprite lists and
 * Mode 2 word. The immutable samples stay in ROM until needed in VRAM. */
#include "gba_platform.h"
#include "gba_ui.h"
#include "data/scene_title_tables.h"
#include "title_assets.h"
#include "title_logo.h"
#include <string.h>
#include <tonc.h>

extern void gba_music_play(u8 song_id);

enum { TITLE_TASKS = 16, TITLE_REGIONS = 12, WORD_COLUMNS = 33,
       WORD_FIRST_TILE = 316, TITLE_SAMPLE_PHASES = 49,
       TITLE_OBJ_TILES = WORD_FIRST_TILE + WORD_COLUMNS * 4 };
_Static_assert(TITLE_OBJ_TILES <= 1024, "Title OBJ art exceeds GBA VRAM");

typedef struct TitleDraw {
    s16 x, y;
    u8 region;
} TitleDraw;

/* Only the native title's first 32 wave columns are published to the PPU.
 * Art stays in ROM/VRAM; no desktop-sized title buffers are allocated. */
typedef struct TitleIntro {
    s16 words[16];
    u16 at, turns[2], frame, swing, swing_width;
    s16 angle, arc, emblem_x, emblem_y, group_x[5], late_frames;
    u8 tasks[TITLE_TASKS];
    s8 waves[32];
    u16 startup_left;
    s16 fade_level;
    u8 fade_kind, fade_first, fade_count;
    bool flat, word, leaving, menu;
    u8 object_count;
    u8 region_phase[TITLE_REGIONS];
    u16 word_phase[WORD_COLUMNS];
    s8 wave_last;
    s16 shown_fade_level;
    u8 shown_fade_kind;
    s16 shown_scroll;
    u8 pending_count, shown_count;
    bool skipping;
    TitleDraw pending[TITLE_REGIONS], shown[TITLE_REGIONS];
    s16 along, aside, pend_scroll_y;
    s16 shown_along, shown_aside, shown_pend_scroll_y;
    u8 credit;
    bool original_print;
} TitleIntro;
static TitleIntro s_title_intro;

/* The offline sampler composites native lists before reducing them, so the
 * C, letters and copyright all meet the same output pixel boundaries. */
typedef struct TitleRegion {
    s8 left, top;
    u16 tile;
    u8 width, height, palette, list;
    u16 shape, size;
} TitleRegion;
#include "title_sampled.h"
_Static_assert(sizeof regions / sizeof regions[0] == TITLE_REGIONS, "Title region cache mismatch");

static void zero_vram(void *destination, unsigned bytes)
{
    volatile u16 *to = destination;
    for (unsigned i = 0; i < bytes / 2; i++) { to[i] = 0; }
}

static void hide_oam(void)
{
    for (unsigned i = 0; i < 128; i++) { oam_mem[i].attr0 = ATTR0_HIDE; }
}

static u8 tile_dot(const u8 *tiles, unsigned tile, unsigned x, unsigned y)
{
    u8 packed = tiles[tile * 32 + y * 4 + x / 2];
    return (u8)((packed >> ((x & 1) * 4)) & 15);
}

static void build_pendulum(void)
{
    u16 seen[256];
    u8 pixels[64] __attribute__((aligned(4)));
    unsigned next = 1;
    zero_vram(&tile_mem[1][0], 64);
    zero_vram(se_mem[24], 64 * 64);
    /* Include the thread above the original picture around the off-screen
     * pivot. The complete 280-pixel picture needs a 512x512 affine map. */
    for (unsigned row = 0; row < 35; row++) {
        unsigned source_row = row < 8 ? 0 : row - 8;
        for (unsigned col = 0; col < 8; col += 2) {
            u16 pair = 0;
            for (unsigned half = 0; half < 2; half++) {
                u16 cell = title_pendulum_map[source_row * 32 + col + half];
                unsigned tile = cell & 1023, found = 0;
                if (tile) {
                    for (unsigned i = 1; i < next; i++) {
                        if (seen[i] == cell) { found = i; break; }
                    }
                    if (!found && next < 256) {
                        found = next++;
                        seen[found] = cell;
                        for (unsigned y = 0; y < 8; y++) {
                            for (unsigned x = 0; x < 8; x++) {
                                unsigned sx = cell & (1u << 10) ? 7 - x : x;
                                unsigned sy = cell & (1u << 11) ? 7 - y : y;
                                pixels[y * 8 + x] = tile_dot(title_picture_tiles_4bpp, tile, sx, sy);
                            }
                        }
                        volatile u16 *to = (volatile u16 *)((u8 *)&tile_mem[1][0] + found * 64);
                        for (unsigned i = 0; i < 32; i++) { to[i] = ((u16 *)pixels)[i]; }
                    }
                }
                pair |= (u16)(found << (half * 8));
            }
            ((volatile u16 *)se_mem[24])[row * 32 + (12 + col) / 2] = pair;
        }
    }
}

static s16 sine(int angle)
{
    unsigned at = (unsigned)angle & 1023;
    return at < 512 ? -(s16)scene_sines[at] : scene_sines[at];
}

static void add_task(u8 task)
{
    for (unsigned i = 0; i < TITLE_TASKS; i++) {
        if (!s_title_intro.tasks[i]) { s_title_intro.tasks[i] = task; return; }
    }
}

static void remove_task(u8 task)
{
    for (unsigned i = 0; i < TITLE_TASKS; i++) {
        if (s_title_intro.tasks[i] == task) { s_title_intro.tasks[i] = 0; }
    }
}

static bool has_task(u8 task)
{
    for (unsigned i = 0; i < TITLE_TASKS; i++) {
        if (s_title_intro.tasks[i] == task) { return true; }
    }
    return false;
}

static void run_routine(u8 task);

static void queue_region(unsigned region, int x, int y)
{
    TitleIntro *t = &s_title_intro;
    if (!t->skipping && t->pending_count < TITLE_REGIONS) {
        t->pending[t->pending_count++] = (TitleDraw){(s16)x,(s16)y,(u8)region};
    }
}

static void run_script(void)
{
    TitleIntro *t = &s_title_intro;
    for (;;) {
        const SceneCommand *command = &scene_scripts[t->at++];
        switch (command->does) {
        case SCRIPT_SET: t->words[command->word] = command->value; break;
        case SCRIPT_ADD: t->words[command->word] += command->value; break;
        case SCRIPT_FRAME_TASK: add_task((u8)command->value); break;
        case SCRIPT_NO_FRAME_TASK: remove_task((u8)command->value); break;
        case SCRIPT_RUN: run_routine((u8)command->value); break;
        case SCRIPT_PUT:
            if (command->word == NUMBER_LATE_LINE_FRAMES) { t->late_frames = command->value; }
            if (command->word == NUMBER_LEAVING) { t->leaving = command->value != 0; }
            break;
        case SCRIPT_LOOP_FRAMES: {
            u16 *turns = &t->turns[command->word];
            if (*turns && *turns >= (u16)command->value) { *turns = 0; }
            else { (*turns)++; t->at = command->to; }
            return;
        }
        case SCRIPT_FRAME_ENDS: return;
        case SCRIPT_GO_ON_NEXT_FRAME: t->at = command->to; return;
        default: break; /* Blank tasks are supplied by the hardware renderer. */
        }
    }
}

static void run_routine(u8 task)
{
    TitleIntro *t = &s_title_intro;
    switch (task) {
    case RUN_OBJECT_A: run_script(); break;
    case RUN_TITLE_SWING: {
        /* A menu skip discards motion samples; the final pendulum is flat. */
        if (t->skipping) { break; }
        t->swing += 7;
        /* Original SNES arithmetic: the absolute sine table product loses
         * its low byte before the two shifts, then regains its sign. */
        s16 cosine = sine(t->swing + 256);
        unsigned magnitude = cosine < 0 ? (unsigned)-cosine : (unsigned)cosine;
        s16 offset = (s16)(((magnitude * t->swing_width) >> 8) >> 2);
        t->angle = (s16)(512 + (cosine < 0 ? -offset : offset));
        s32 size = t->words[0];
        t->along = (s16)((sine(t->angle + 256) * size >> 8) + 1);
        s16 vertical = sine(t->angle);
        s32 aside = (vertical < 0 ? (unsigned)-vertical : (unsigned)vertical) * (u32)size >> 8;
        if (vertical < 0) { aside = -aside; }
        t->aside = (s16)aside;
        t->pend_scroll_y = (s16)(65536 / (size > 0 ? size : 1) - 256);
        if (t->swing_width > 1) { t->swing_width--; }
        break;
    }
    case RUN_TITLE_WHEEL_IN:
        if (t->arc - 2 < 0x70) {
            t->flat = true; t->emblem_x = 0x38; t->emblem_y = 0x3A;
            t->at = scene_script_starts[SCRIPT_TITLE_STANDS];
            remove_task(RUN_TITLE_WHEEL_IN);
        } else {
            t->arc -= 2;
            s16 cosine = sine(t->arc + 256), vertical = sine(t->arc);
            t->emblem_x = (s16)(224 + cosine * 216 / 256);
            if (vertical < 0) { vertical = -vertical; }
            t->emblem_y = (s16)(-64 + (vertical * 195 >> 8));
        }
        break;
    case RUN_TITLE_SLIDE_GROUPS: {
        static const s16 goals[5] = {0x670,0x770,0x860,0x9A0,0xA90};
        for (unsigned i = 0; i < 5; i++) {
            int x = t->group_x[i] + title_group_speeds[i];
            t->group_x[i] = (s16)(x < goals[i] ? x : goals[i]);
            queue_region(7+i,t->group_x[i]>>4,82);
        }
        break;
    }
    case RUN_TITLE_DRAW_LATE_LINE:
        queue_region(5,144,176); queue_region(6,144,176);
        if (t->late_frames > 0) { t->late_frames--; }
        if (!t->late_frames) { remove_task(task); }
        break;
    case RUN_TITLE_DRAW_EMBLEM:
        queue_region(0,t->emblem_x,t->emblem_y);
        queue_region(1,t->emblem_x,t->emblem_y+64);
        break;
    case RUN_TITLE_DRAW_LINE: queue_region(2,58,100); break;
    case RUN_TITLE_DRAW_FOOT:
        queue_region(3,120,208); queue_region(4,184,208);
        break;
    case RUN_TITLE_WAVES: {
        /* The menu uses the calm final word, not these discarded samples. */
        if (t->skipping) { break; }
        t->wave_last = t->waves[31];
        memmove(&t->waves[1], &t->waves[0], sizeof t->waves - 1);
        /* SNES increments frame_count before its tasks. Its multiply leaks
         * bit 7 of the preceding long division's scratch byte into the
         * result: the first part of the zoom has an extra unit of height. */
        s16 wave = sine((t->frame + 1) << 4);
        int height = (wave < 0 ? -wave : wave) * t->words[6] >> 8;
        if (has_task(RUN_TITLE_SWING) && (65536u / (u16)t->words[0] & 128u)) { height++; }
        t->waves[0] = (s8)(-74 + (wave < 0 ? -height : height));
        break;
    }
    case RUN_TITLE_CALM_WAVES:
        if (!((t->frame + 1) & 31) && --t->words[6] == 0) { remove_task(task); }
        break;
    case RUN_TITLE_SHOW_WAVES: t->word = true; break;
    case RUN_TITLE_COLOURS_TWO:
        t->fade_kind = 1; t->fade_level = 128; t->fade_first = 48; t->fade_count = 11;
        break;
    case RUN_TITLE_COLOURS_ONE:
        t->fade_kind = 2; t->fade_level = 0; t->fade_first = 64; t->fade_count = 16;
        break;
    case RUN_RUN_SOUND_SYSTEM:
        if (t->fade_kind == 1) {
            t->fade_level -= 2;
            if (t->fade_level < 0) { t->fade_kind = 0; }
        } else if (t->fade_kind == 2) {
            t->fade_level += 4;
            if (t->fade_level >= 255) { t->fade_kind = 0; }
        }
        break;
    case RUN_FADE_OUT_WITH_SOUND: t->leaving = true; break;
    default: break;
    }
}

static void step_intro(void)
{
    /* The SNES blank sends colours and the Mode 7 matrix before this frame's tasks run. */
    s_title_intro.shown_fade_level = s_title_intro.fade_level;
    s_title_intro.shown_fade_kind = s_title_intro.fade_kind;
    s_title_intro.shown_scroll = s_title_intro.words[1];
    s_title_intro.shown_along = s_title_intro.along;
    s_title_intro.shown_aside = s_title_intro.aside;
    s_title_intro.shown_pend_scroll_y = s_title_intro.pend_scroll_y;
    if (!s_title_intro.skipping) {
        s_title_intro.shown_count = s_title_intro.pending_count;
        memcpy(s_title_intro.shown,s_title_intro.pending,
               s_title_intro.pending_count * sizeof(TitleDraw));
    }
    s_title_intro.pending_count = 0;
    u8 tasks[TITLE_TASKS];
    memcpy(tasks, s_title_intro.tasks, sizeof tasks);
    for (unsigned i = 0; i < TITLE_TASKS; i++) {
        if (tasks[i]) { run_routine(tasks[i]); }
    }
    s_title_intro.frame++;
}

/* Exact shared 5/7 pixel grid; each source position repeats after 7 dots. */
static int divide_7(int value)
{
    /* Title coordinates fit in [-1024, 1024]. Bias by 147 whole
     * cells for floor division. 2341 * 7 = 16384 + 3, so rounding
     * cannot cross a cell boundary in this range. */
    return (int)(((unsigned)(value + 1029) * 2341u) >> 14) - 147;
}

static unsigned sample_place(int x, int y, int *left, int *top)
{
    static const u8 xs[7] = {29,29,30,31,31,32,33};
    static const u8 ys[7] = {0,1,1,2,3,4,4};
    int qx = divide_7(x), qy = divide_7(y);
    unsigned px = x - qx * 7, py = y - qy * 7;
    *left = qx * 5 + xs[px]; *top = qy * 5 + ys[py];
    return py * 7 + px;
}

static void draw_region(unsigned *index, unsigned region, int x, int y)
{
    TitleIntro *t = &s_title_intro;
    const TitleRegion *r = &regions[region];
    int left, top;
    unsigned phase = sample_place(x+r->left,y+r->top,&left,&top);
    if (left >= 211 || left+(int)r->width < 29 || top >= 160 || top+(int)r->height < 0 || *index >= 128) { return; }
    if (t->region_phase[region] != phase) {
        unsigned bytes = r->width * r->height / 2;
        memcpy32(&tile_mem[4][r->tile],gba_title_samples+title_sample_offsets[region]+phase*bytes,bytes/4);
        t->region_phase[region] = phase;
    }
    OBJ_ATTR *obj = &oam_mem[(*index)++];
    obj->attr0 = (u16)((top & 255) | r->shape);
    obj->attr1 = (u16)((left & 511) | r->size);
    obj->attr2 = (u16)(r->tile | ATTR2_PALBANK(r->palette));
}

static inline s32 rshift_round32(s32 v, int shift)
{
    s32 half = 1 << (shift - 1);
    return (v >= 0 ? (v + half) : (v - half)) >> shift;
}

static void show_pendulum(void)
{
    TitleIntro *t = &s_title_intro;
    if (t->flat) {
        REG_BG2CNT = BG_CBB(0)|BG_SBB(26)|BG_AFF_32x32|BG_PRIO(2);
        REG_BG2PA = 256; REG_BG2PB = 0;
        REG_BG2PC = 0; REG_BG2PD = 256;
        REG_BG2X = 0; REG_BG2Y = 0;
    } else {
        /* Publish the preceding frame's Mode 7 matrix (matches SNES blank timing)
         * using nearest-rounded 7/5 Q8 scale and pixel-center (+0.5, +0.5) sampling. */
        s32 a_q16 = ((s32)t->shown_along * 7 * 256) / 5;
        s32 b_q16 = ((s32)t->shown_aside * 7 * 256) / 5;
        s32 a = rshift_round32(a_q16, 8);
        s32 b = rshift_round32(b_q16, 8);
        s32 pivot_x_c = (1320 * 256 + 3) / 7 - 128; /* exact 188.571 - 0.5 */
        s32 py_num = (-t->shown_pend_scroll_y - 65) * 5 * 256;
        s32 pivot_y_c = ((py_num >= 0 ? py_num + 3 : py_num - 3) / 7) - 128;
        REG_BG2PA = (s16)a; REG_BG2PB = (s16)b;
        REG_BG2PC = (s16)-b; REG_BG2PD = (s16)a;
        REG_BG2X = (128 << 8) - rshift_round32(a * pivot_x_c + b * pivot_y_c, 8);
        REG_BG2Y = -rshift_round32(-b * pivot_x_c + a * pivot_y_c, 8);
    }
}

static void render_intro(bool has_save, u8 cursor)
{
    TitleIntro *t = &s_title_intro;
    unsigned index = 0;
    /* Keep VCount from interrupting sprite uploads partway through.
     * Release it before drawing menu text or credits. */
    u16 ime = REG_IME;
    REG_IME = 0;
    show_pendulum();
    /* Only the shared colour-fade run changes after setup. Restore its base
     * colours when finished instead of recopying all 128 OBJ colours/frame. */
    for (unsigned c = t->fade_first; c < t->fade_first + t->fade_count; c++) {
        u16 colour = title_logo_pal_bgr15[c];
        unsigned red = colour & 31, green = colour >> 5 & 31, blue = colour >> 10 & 31;
        if (t->shown_fade_kind == 1) {
            red += (31 - red) * t->shown_fade_level >> 8;
            green += (31 - green) * t->shown_fade_level >> 8;
            /* Original FieldLightenRedGreen loses blue (FD:EA5C). */
            blue = 0;
        } else if (t->shown_fade_kind == 2) {
            red = red * t->shown_fade_level >> 8; green = green * t->shown_fade_level >> 8;
            blue = blue * t->shown_fade_level >> 8;
        }
        pal_obj_mem[c] = (u16)(red | green << 5 | blue << 10);
    }
    /* Native Mode 2 BG1 is ahead of the title's priority-zero OBJ. */
    if (t->word) {
        const u16 *samples = (const u16 *)(gba_title_samples + TITLE_WORD_INDEX_OFFSET);
        for (unsigned col = 0; col < WORD_COLUMNS; col++) {
            /* Mode 2 offset columns include BG1's fine horizontal scroll;
             * the partial column at x=254/255 also needs its own OBJ. */
            int x = (int)col * 8 - (t->shown_scroll & 7);
            int source = x + t->shown_scroll;
            if (source < -7 || source >= 192) { continue; }
            unsigned column = col ? col - 1 : 0;
            int left, top;
            /* The SNES blank task publishes the preceding wave row. The
             * regular BG's visible scanlines start at 1, hence -1 here. */
            int wave = column < 31 ? t->waves[column+1] : t->wave_last;
            unsigned phase = sample_place(x,-wave-1,&left,&top);
            if (left >= 211 || left + 6 < 29) { continue; }
            unsigned key = (((unsigned)source & 255) / 8) * TITLE_SAMPLE_PHASES + phase;
            unsigned sample = samples[key];
            if (!sample) { continue; }
            unsigned tile = WORD_FIRST_TILE + col*4;
            if (t->word_phase[col] != key) {
                memcpy32(&tile_mem[4][tile],gba_title_samples+TITLE_WORD_SAMPLES_OFFSET+sample*128,32);
                t->word_phase[col] = (u16)key;
            }
            OBJ_ATTR *obj = &oam_mem[index++];
            obj->attr0 = (u16)((top & 255) | ATTR0_TALL);
            obj->attr1 = (u16)((left & 511) | ATTR1_SIZE_16);
            obj->attr2 = (u16)(tile | ATTR2_PALBANK(10));
        }
    }
    /* Publish the preceding frame's native draw list. Recording inside the
     * tasks preserves both their OAM order and their point-in-frame state:
     * the emblem task runs before its motion task, groups move before draw. */
    u8 credit = 0;
    for (unsigned i = 0; i < t->shown_count; i++) {
        const TitleDraw *draw = &t->shown[i];
        if (!t->original_print && draw->region >= 3 && draw->region <= 6) {
            credit = draw->region >= 5 ? 1 : 2;
            continue;
        }
        if (t->menu && (draw->region == 3 || draw->region == 4)) { continue; }
        draw_region(&index,draw->region,draw->x,draw->y);
    }
    /* Setup hides all 128 entries. Only sprites published by the preceding
     * frame can need hiding now; affine matrix slots live in attr3. */
    for (unsigned i = index; i < t->object_count; i++) { oam_mem[i].attr0 = ATTR0_HIDE; }
    t->object_count = (u8)index;
    REG_IME = ime;
    if (t->menu) { gba_ui_title_menu(has_save,cursor); }
    else if (t->credit != credit) {
        gba_ui_title_credit(credit);
        t->credit = credit;
    }
    if (!t->menu && credit == 1) {
        /* Fade just the native credit ink over 16 frames at each end.
         * The pendulum and the original script keep their own timing. */
        int frames = t->late_frames;
        if (frames > 55) { frames = 110 - frames; }
        if (frames < 0) { frames = 0; }
        unsigned ink = frames >= 16 ? 31u : (unsigned)frames * 2u;
        pal_bg_mem[14 * 16 + 2] = RGB15(ink, ink, ink);
    }
}

static void finish_intro(void)
{
    /* Skip the native script to its final picture, without fast-forwarding
     * the music or substituting an arbitrary animation tick. */
    /* Skipped frames need their script state, not hundreds of sprite lists. */
    s_title_intro.skipping = true;
    while (!has_task(RUN_TITLE_DRAW_FOOT)) { step_intro(); }
    s_title_intro.skipping = false;
    s_title_intro.pending_count = 0;
    for (unsigned i = 0; i < TITLE_TASKS; i++) {
        u8 task = s_title_intro.tasks[i];
        if (task == RUN_TITLE_DRAW_EMBLEM || task == RUN_TITLE_DRAW_LINE ||
            task == RUN_TITLE_SLIDE_GROUPS || task == RUN_TITLE_DRAW_FOOT) { run_routine(task); }
    }
    s_title_intro.shown_count = s_title_intro.pending_count;
    memcpy(s_title_intro.shown,s_title_intro.pending,
           s_title_intro.pending_count * sizeof(TitleDraw));
    s_title_intro.shown_scroll = s_title_intro.words[1];
    s_title_intro.fade_kind = 0;
    s_title_intro.shown_fade_kind = 0;
    memcpy32(pal_obj_mem,title_logo_pal_bgr15,64);
    pal_obj_mem[113] = 0x7FFF;
    s_title_intro.menu = true;
    memset(s_title_intro.waves,-74,sizeof s_title_intro.waves);
    s_title_intro.wave_last = -74;
    gba_video_set_brightness(15);
}

static void set_up_title(void)
{
    /* Forced blank is white on GBA. Show only a black backdrop while
     * assembling VRAM so a cold boot never flashes white. */
    hide_oam(); REG_DISPCNT = 0;
    pal_bg_mem[0] = 0;
    gba_ui_init(); zero_vram(&tile_mem[4][0], TITLE_OBJ_TILES * 32); build_pendulum();
    memcpy32(&tile_mem[0][0],gba_title_samples+TITLE_FLAT_TILES_OFFSET,TITLE_FLAT_TILES_BYTES/4);
    memcpy32(se_mem[26],gba_title_samples+TITLE_FLAT_MAP_OFFSET,256);
    REG_BG0CNT = BG_CBB(2)|BG_SBB(22)|BG_4BPP|BG_REG_32x32|BG_PRIO(0);
    REG_BG2CNT = BG_CBB(1)|BG_SBB(24)|BG_AFF_64x64|BG_PRIO(2);
    gba_video_set_scroll(0,0,0);
    REG_WIN0H = (29u << 8)|211u; REG_WIN0V = 160u;
    REG_WININ = WIN_BG0|WIN_BG2|WIN_OBJ|WIN_BLD;
    REG_WINOUT = WIN_BG0|WIN_BLD;
    REG_BLDCNT = BLD_BLACK|BLD_ALL;
    for (unsigned i = 0; i < 128; i++) {
        gba_video_set_bg_palette((u16)i,title_palette_bgr15[i]);
        pal_obj_mem[i] = title_logo_pal_bgr15[i];
        pal_obj_mem[128+i] = title_palette_bgr15[i];
    }
    pal_obj_mem[113] = 0x7FFF;
    gba_video_set_bg_palette(0,0);
    memset(&s_title_intro,0,sizeof s_title_intro);
    TitleIntro *t = &s_title_intro;
    t->swing = 0x14C8; t->swing_width = 512;
    t->arc = 0xF8; t->emblem_x = 216; t->emblem_y = 130;
    for (unsigned i = 0; i < 5; i++) { t->group_x[i] = 0x5A0; }
    t->at = scene_script_starts[SCRIPT_TITLE]; run_script();
    /* Separate boot/loading hold from the native script's animation clock. */
    /* With the unused field list removed, boot and artwork take 32 frames. Together
     * with this hold, the first animated frame matches SNES boot f155. */
    t->startup_left = 122;
    memset(t->region_phase,255,sizeof t->region_phase);
    memset(t->word_phase,255,sizeof t->word_phase);
    gba_video_set_brightness(0);
    REG_DISPCNT = DCNT_MODE1|DCNT_BG0|DCNT_BG2|DCNT_OBJ|DCNT_OBJ_1D|DCNT_WIN0;
}

bool gba_run_title_screen(void)
{
    extern bool gba_save_exists(void);
    extern void gba_run_title_demo(void);
restart_title:
    set_up_title();
    bool has_save = gba_save_exists();
    u8 cursor = 0;
    u16 idle = 0;
    bool music_started = false;
    for (;;) {
        VBlankIntrWait();
        u16 keys = gba_input_poll();
        /* Hold Select during boot for the unmodified SNES print comparison. */
        if (s_title_intro.startup_left && (keys & KEY_SELECT)) {
            s_title_intro.original_print = true;
        }
        u16 hit = gba_input_pressed();
        if (!s_title_intro.menu && (hit & (KEY_A|KEY_START|KEY_B|KEY_UP|KEY_DOWN))) {
            finish_intro(); idle = 0;
            if (has_save && (hit & KEY_DOWN)) { cursor = 1; }
        } else if (s_title_intro.menu) {
            if (hit & (KEY_A|KEY_START)) { break; }
            if (has_save && (hit & (KEY_UP|KEY_DOWN))) { cursor ^= 1; }
            if (hit) { idle = 0; }
            else if (++idle >= 720) { break; }
        }
        /* Prime the FIFO before the animation starts. The first audible
         * frame then coincides with the start of the title animation. */
        if (!music_started && (s_title_intro.startup_left <= 2 || s_title_intro.menu)) {
            gba_music_play(TITLE_MUSIC_ID); music_started = true;
        }
        if (!s_title_intro.menu) {
            if (s_title_intro.startup_left) { s_title_intro.startup_left--; }
            else { gba_video_set_brightness(15); step_intro(); }
        }
        render_intro(has_save,cursor);
        gba_video_vblank_flush();
        if (s_title_intro.leaving) { break; }
    }
    for (s16 light = 15; light >= 0; light--) {
        VBlankIntrWait(); gba_video_set_brightness((u8)light);
        gba_video_vblank_flush();
    }
    gba_ui_clear(); hide_oam(); REG_DISPCNT &= ~DCNT_WIN0;
    if (s_title_intro.leaving || idle >= 720) {
        gba_run_title_demo(); goto restart_title;
    }
    return has_save && cursor == 1;
}
