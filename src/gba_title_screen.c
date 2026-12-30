/* GBA title: native title scripts/art from the user's cartridge, with an
 * affine BG2 plane and independent OBJ columns for the Mode 2 word.
 * Fit the complete 256x224 scene at 5/7 scale without changing its aspect. */
#include "gba_platform.h"
#include "gba_ui.h"
#include "data/scene_title_tables.h"
#include "title_assets.h"
#include "title_logo.h"
#include <string.h>
#include <tonc.h>

extern void gba_music_play(u8 song_id);
extern void gba_music_mix_frame(void);

enum { TITLE_TASKS = 16, WORD_COLUMNS = 24, WORD_FIRST_TILE = 316,
       WORD_PHASES = 7, WORD_PHASE_TILES = WORD_COLUMNS * 4,
       TITLE_OBJ_TILES = WORD_FIRST_TILE + WORD_PHASES * WORD_PHASE_TILES,
       VIEW_SCALE = 358 }; /* inverse 5/7, in 8.8 */
_Static_assert(TITLE_OBJ_TILES <= 1024, "Title OBJ art exceeds GBA VRAM");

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
} TitleIntro;
static TitleIntro s_title_intro;

/* Composite the original lists into larger hardware sprites to avoid seams
 * between the C's 44 small parts when shrinking the whole composition. */
typedef struct TitleRegion {
    s8 left, top;
    u16 tile;
    u8 width, height, palette, list;
    u16 shape, size;
} TitleRegion;
static const TitleRegion regions[] = {
    {-32,-32,  0,64,64,0,TITLE_UPPER_HALF,ATTR0_SQUARE,ATTR1_SIZE_64},
    {-32,-32, 64,64,32,0,TITLE_LOWER_HALF,ATTR0_WIDE,  ATTR1_SIZE_64},
    {-32,-32, 96,64,64,3,TITLE_LINE,      ATTR0_SQUARE,ATTR1_SIZE_64},
    {-32,-32,160,64,32,4,TITLE_FOOT,      ATTR0_WIDE,  ATTR1_SIZE_64},
    {-32,-32,192,32, 8,4,TITLE_FOOT_REST, ATTR0_WIDE,  ATTR1_SIZE_16},
    {  0,  0,196,64,32,5,TITLE_LATE_LINE, ATTR0_WIDE,  ATTR1_SIZE_64},
    { 64,  0,228,64,32,5,TITLE_LATE_LINE, ATTR0_WIDE,  ATTR1_SIZE_64},
    {-32,-32,260,16,32,0,TITLE_GROUP+0,   ATTR0_TALL,  ATTR1_SIZE_32},
    {-31,-32,268,16,32,1,TITLE_GROUP+1,   ATTR0_TALL,  ATTR1_SIZE_32},
    {-32,-32,276,32,32,1,TITLE_GROUP+2,   ATTR0_SQUARE,ATTR1_SIZE_32},
    {-31,-32,292,16,32,1,TITLE_GROUP+3,   ATTR0_TALL,  ATTR1_SIZE_32},
    {-32,-32,300,32,32,1,TITLE_GROUP+4,   ATTR0_SQUARE,ATTR1_SIZE_32}
};

static void zero_vram(void *destination, unsigned bytes)
{
    volatile u16 *to = destination;
    for (unsigned i = 0; i < bytes / 2; i++) { to[i] = 0; }
}

static void hide_oam(void)
{
    for (unsigned i = 0; i < 128; i++) { oam_mem[i].attr0 = ATTR0_HIDE; }
}

static void obj_dot(unsigned tile, unsigned width, unsigned x, unsigned y, u8 dot)
{
    if (!dot) { return; }
    unsigned cell = tile + (y / 8) * (width / 8) + x / 8;
    volatile u16 *to = (volatile u16 *)&tile_mem[4][cell];
    unsigned at = (y & 7) * 2 + ((x & 7) / 4), shift = (x & 3) * 4;
    to[at] = (u16)((to[at] & ~(15u << shift)) | ((u16)dot << shift));
}

static u8 tile_dot(const u8 *tiles, unsigned tile, unsigned x, unsigned y)
{
    u8 packed = tiles[tile * 32 + y * 4 + x / 2];
    return (u8)((packed >> ((x & 1) * 4)) & 15);
}

static void build_obj_art(void)
{
    zero_vram(&tile_mem[4][0], TITLE_OBJ_TILES * 32);
    for (unsigned r = 0; r < sizeof regions / sizeof regions[0]; r++) {
        const TitleRegion *region = &regions[r];
        ScenePartList list = scene_part_list(title_parts, title_parts_starts, region->list);
        for (unsigned i = 0; i < list.count; i++) {
            const ScenePart *part = &list.parts[i];
            unsigned side = part->large ? 16 : 8;
            for (unsigned y = 0; y < side; y++) {
                for (unsigned x = 0; x < side; x++) {
                    int dx = part->x - region->left + (int)x;
                    int dy = part->y - region->top + (int)y;
                    if (dx < 0 || dy < 0 || dx >= region->width || dy >= region->height) { continue; }
                    unsigned sx = part->hflip ? side - 1 - x : x;
                    unsigned sy = part->vflip ? side - 1 - y : y;
                    unsigned tile = part->tile + (sy / 8) * 16 + sx / 8;
                    if ((tile + 1) * 32 > TITLE_LOGO_TILES_BYTES) { continue; }
                    obj_dot(region->tile, region->width, (unsigned)dx, (unsigned)dy,
                            tile_dot(title_logo_tiles_4bpp, tile, sx & 7, sy & 7));
                }
            }
        }
    }
    /* A shrunk 8px affine OBJ always samples only five pixels, leaving
     * cracks when adjacent centres are six pixels apart. Pre-sample the
     * seven horizontal phases into VRAM, then use 1:1 horizontal OBJ
     * mapping. Each column covers exactly five or six consecutive pixels.
     * All nonempty TRIGGER cells use BG palette 2 (OBJ bank 10). */
    for (unsigned phase = 0; phase < WORD_PHASES; phase++) {
        for (unsigned col = 0; col < WORD_COLUMNS; col++) {
            unsigned left = (phase + col * 40 + 3) / 7;
            unsigned right = (phase + (col + 1) * 40 + 3) / 7;
            u8 samples[8];
            for (unsigned x = 0; x < right - left; x++) {
                samples[x] = (u8)(((left + x) * 14 + 7 - phase * 2) / 10 - col * 8);
            }
            for (unsigned y = 0; y < 32; y++) {
                u16 cell = title_word_map[(y / 8) * 32 + col];
                unsigned sy = cell & (1u << 11) ? 7 - (y & 7) : y & 7;
                u32 packed = 0;
                for (unsigned x = 0; x < right - left; x++) {
                    unsigned sx = cell & (1u << 10) ? 7 - samples[x] : samples[x];
                    packed |= (u32)tile_dot(title_picture_tiles_4bpp, cell & 1023, sx, sy) << (x * 4);
                }
                unsigned tile = WORD_FIRST_TILE + phase * WORD_PHASE_TILES + col * 4 + y / 8;
                volatile u16 *to = (volatile u16 *)&tile_mem[4][tile];
                to[(y & 7) * 2] = (u16)packed;
                to[(y & 7) * 2 + 1] = (u16)(packed >> 16);
            }
        }
    }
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
        t->swing += 7;
        /* Original SNES arithmetic: the absolute sine table product loses
         * its low byte before the two shifts, then regains its sign. */
        s16 cosine = sine(t->swing + 256);
        unsigned magnitude = cosine < 0 ? (unsigned)-cosine : (unsigned)cosine;
        s16 offset = (s16)(((magnitude * t->swing_width) >> 8) >> 2);
        t->angle = (s16)(512 + (cosine < 0 ? -offset : offset));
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
        }
        break;
    }
    case RUN_TITLE_DRAW_LATE_LINE:
        if (t->late_frames > 0) { t->late_frames--; }
        if (!t->late_frames) { remove_task(task); }
        break;
    case RUN_TITLE_WAVES: {
        memmove(&t->waves[1], &t->waves[0], sizeof t->waves - 1);
        s16 wave = sine(t->frame << 4);
        int height = (wave < 0 ? -wave : wave) * t->words[6] >> 8;
        t->waves[0] = (s8)(-74 + (wave < 0 ? -height : height));
        break;
    }
    case RUN_TITLE_CALM_WAVES:
        if (!(t->frame & 31) && --t->words[6] == 0) { remove_task(task); }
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
    u8 tasks[TITLE_TASKS];
    memcpy(tasks, s_title_intro.tasks, sizeof tasks);
    for (unsigned i = 0; i < TITLE_TASKS; i++) { run_routine(tasks[i]); }
    s_title_intro.frame++;
}

/* Title coordinates stay below 8192 in magnitude. This exact reciprocal
 * division avoids four Thumb software divides per sprite on ARM7TDMI. */
static int divide_14(int value)
{
    unsigned magnitude = value < 0 ? (unsigned)-value : (unsigned)value;
    unsigned quotient = magnitude * 4682u >> 16;
    if (quotient * 14u > magnitude) { quotient--; }
    return value < 0 ? -(int)quotient : (int)quotient;
}

static void draw_sprite(unsigned *index, unsigned tile, unsigned palette, u16 shape,
                        u16 size, unsigned width, unsigned height, int left, int top)
{
    /* x'=(5*x+200)/7, y'=5*y/7. Centre the affine bounding box rather
     * than rounding every 8-pixel part of a larger sprite independently. */
    int cx = divide_14((left * 2 + (int)width) * 5 + 400);
    int cy = divide_14((top * 2 + (int)height) * 5);
    int hx = divide_14((int)width * 5), hy = divide_14((int)height * 5);
    if (cx + hx < 28 || cx - hx >= 212 || cy + hy < 0 || cy - hy >= 160 || *index >= 128) { return; }
    OBJ_ATTR *obj = &oam_mem[(*index)++];
    obj->attr0 = (u16)(((cy - (int)height / 2) & 255) | ATTR0_AFF | shape);
    obj->attr1 = (u16)(((cx - (int)width / 2) & 511) | size);
    obj->attr2 = (u16)(tile | ATTR2_PALBANK(palette));
}

static void draw_region(unsigned *index, unsigned region, int x, int y)
{
    const TitleRegion *r = &regions[region];
    draw_sprite(index,r->tile,r->palette,r->shape,r->size,r->width,r->height,x+r->left,y+r->top);
}

static void show_pendulum(void)
{
    TitleIntro *t = &s_title_intro;
    if (t->flat) {
        REG_BG2PA = VIEW_SCALE; REG_BG2PB = 0;
        REG_BG2PC = 0; REG_BG2PD = VIEW_SCALE;
        REG_BG2X = -136 * 256; REG_BG2Y = 64 * 256;
    } else {
        s32 size = t->words[0];
        s32 along = (sine(t->angle + 256) * size >> 8) + 1;
        s16 vertical = sine(t->angle);
        s32 aside = (vertical < 0 ? -vertical : vertical) * size >> 8;
        if (vertical < 0) { aside = -aside; }
        s32 a = along * 7 / 5, b = aside * 7 / 5;
        s32 pivot_x = 1320 * 256 / 7;
        s32 scroll_y = 65536 / (size > 0 ? size : 1) - 256;
        s32 pivot_y = (-scroll_y - 65) * 5 * 256 / 7;
        REG_BG2PA = (s16)a; REG_BG2PB = (s16)b;
        REG_BG2PC = (s16)-b; REG_BG2PD = (s16)a;
        REG_BG2X = 128 * 256 - ((a * pivot_x + b * pivot_y) >> 8);
        REG_BG2Y = (b * pivot_x - a * pivot_y) >> 8;
    }
}

static void render_intro(bool has_save, u8 cursor)
{
    TitleIntro *t = &s_title_intro;
    unsigned index = 0;
    show_pendulum();
    /* Only the shared colour-fade run changes after setup. Restore its base
     * colours when finished instead of recopying all 128 OBJ colours/frame. */
    for (unsigned c = t->fade_first; c < t->fade_first + t->fade_count; c++) {
        u16 colour = title_logo_pal_bgr15[c];
        unsigned red = colour & 31, green = colour >> 5 & 31, blue = colour >> 10 & 31;
        if (t->fade_kind == 1) {
            red += (31 - red) * t->fade_level >> 8;
            green += (31 - green) * t->fade_level >> 8;
        } else if (t->fade_kind == 2) {
            red = red * t->fade_level >> 8; green = green * t->fade_level >> 8;
            blue = blue * t->fade_level >> 8;
        }
        pal_obj_mem[c] = (u16)(red | green << 5 | blue << 10);
    }
    if (has_task(RUN_TITLE_DRAW_EMBLEM)) {
        draw_region(&index,0,t->emblem_x,t->emblem_y);
        draw_region(&index,1,t->emblem_x,t->emblem_y+64);
    }
    if (has_task(RUN_TITLE_DRAW_LINE)) { draw_region(&index,2,58,100); }
    if (has_task(RUN_TITLE_SLIDE_GROUPS)) {
        for (unsigned g = 0; g < 5; g++) { draw_region(&index,7+g,t->group_x[g]>>4,82); }
    }
    if (t->word) {
        int base = 200 - t->words[1] * 5;
        unsigned phase = (unsigned)base % WORD_PHASES;
        for (unsigned col = 0; col < WORD_COLUMNS; col++) {
            int x = (int)col * 8 - t->words[1];
            int column = x / 8 - 1;
            if (column < 0) { column = 0; }
            if (column > 31) { column = 31; }
            int left = (base + (int)col * 40 + 3) / 7;
            if (left >= 212 || left + 6 < 29) { continue; }
            int cy = divide_14((-t->waves[column] * 2 + 32) * 5);
            OBJ_ATTR *obj = &oam_mem[index++];
            obj->attr0 = (u16)(((cy - 16) & 255) | ATTR0_AFF | ATTR0_TALL);
            obj->attr1 = (u16)((left & 511) | ATTR1_SIZE_16 | ATTR1_AFF_ID(1));
            obj->attr2 = (u16)((WORD_FIRST_TILE + phase * WORD_PHASE_TILES + col * 4) | ATTR2_PALBANK(10));
        }
    }
    if (has_task(RUN_TITLE_DRAW_LATE_LINE)) {
        draw_region(&index,5,144,176); draw_region(&index,6,144,176);
    }
    if (has_task(RUN_TITLE_DRAW_FOOT) && !t->menu) {
        draw_region(&index,3,120,208); draw_region(&index,4,184,208);
    }
    /* Setup hides all 128 entries. Only sprites published by the preceding
     * frame can need hiding now; affine matrix slots live in attr3. */
    for (unsigned i = index; i < t->object_count; i++) { oam_mem[i].attr0 = ATTR0_HIDE; }
    t->object_count = (u8)index;
    if (t->menu) { gba_ui_title_menu(has_save,cursor); }
}

static void finish_intro(void)
{
    /* Skip the native script to its final picture, without fast-forwarding
     * the music or substituting an arbitrary animation tick. */
    while (!has_task(RUN_TITLE_DRAW_FOOT)) { step_intro(); }
    s_title_intro.fade_kind = 0;
    s_title_intro.menu = true;
    gba_video_set_brightness(15);
}

static void set_up_title(void)
{
    /* Forced blank is white on GBA. Show only a black backdrop while
     * assembling VRAM so a cold boot never flashes white. */
    hide_oam(); REG_DISPCNT = 0;
    pal_bg_mem[0] = 0;
    gba_ui_init(); build_obj_art(); build_pendulum();
    obj_aff_mem[0].pa = VIEW_SCALE; obj_aff_mem[0].pb = 0;
    obj_aff_mem[0].pc = 0; obj_aff_mem[0].pd = VIEW_SCALE;
    obj_aff_mem[1].pa = 256; obj_aff_mem[1].pb = 0;
    obj_aff_mem[1].pc = 0; obj_aff_mem[1].pd = VIEW_SCALE;
    REG_BG0CNT = BG_CBB(2)|BG_SBB(22)|BG_4BPP|BG_REG_32x32|BG_PRIO(0);
    REG_BG2CNT = BG_CBB(1)|BG_SBB(24)|BG_AFF_64x64|BG_PRIO(2);
    gba_video_set_scroll(0,0,0);
    REG_WIN0H = (29u << 8)|212u; REG_WIN0V = 160u;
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
    /* Boot and artwork assembly take ~66 hardware frames on ARM7TDMI. Together
     * with this hold, the first animated frame matches SNES boot f154. */
    t->startup_left = 88;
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
        VBlankIntrWait(); gba_input_poll();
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
        if (!music_started && (s_title_intro.startup_left <= 44 || s_title_intro.menu)) {
            gba_music_play(TITLE_MUSIC_ID); music_started = true;
        }
        if (!s_title_intro.menu) {
            if (s_title_intro.startup_left) { s_title_intro.startup_left--; }
            else { gba_video_set_brightness(15); step_intro(); }
        }
        render_intro(has_save,cursor);
        if (music_started) { gba_music_mix_frame(); }
        gba_video_vblank_flush();
        if (s_title_intro.leaving) { break; }
    }
    for (s16 light = 15; light >= 0; light--) {
        VBlankIntrWait(); gba_video_set_brightness((u8)light);
        gba_music_mix_frame(); gba_video_vblank_flush();
    }
    gba_ui_clear(); hide_oam(); REG_DISPCNT &= ~DCNT_WIN0;
    if (s_title_intro.leaving || idle >= 720) {
        gba_run_title_demo(); goto restart_title;
    }
    return has_save && cursor == 1;
}
