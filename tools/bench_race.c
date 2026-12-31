/* Diagnostic only. Direct SceneRun, production audio and timer 2/3. */
#include "gba_platform.h"
#include "field/field_objects.h"
#include "system/system.h"
#include "gba_ui.h"
#include "system/game.h"
#include <tonc.h>

#include "scene/race.h"

Flow __wrap_GameMain(void)
{
    scene_request.number = SCENE_RACE;
    return SceneRun();
}

bool __wrap_gba_run_title_screen(void)
{
    REG_TM2CNT = REG_TM3CNT = 0;
    REG_TM2D = REG_TM3D = 0;
    REG_TM3CNT = TM_ENABLE | TM_CASCADE;
    REG_TM2CNT = TM_ENABLE | TM_FREQ_64;
    return false;
}

static u32 now(void)
{
    u16 top, low;
    do {
        top = REG_TM3D;
        low = REG_TM2D;
    } while (top != REG_TM3D);
    return ((u32)top << 16) | low;
}

enum { SAMPLES = 90, PERIOD = 280896 / 64 };
typedef struct Sample { u32 first, elapsed, count; } Sample;
static Sample load_sample, race_sample;

static void record(Sample *sample, u32 clock)
{
    if (!sample->count) { sample->first = clock; }
    if (sample->count == SAMPLES) { sample->elapsed = clock - sample->first; }
    if (sample->count <= SAMPLES) { ++sample->count; }
}

static void result(unsigned y, const char *label, u32 value)
{
    char digits[6] = "00000";
    for (int i = 4; i >= 0; --i) {
        digits[i] += value % 10u;
        value /= 10u;
    }
    gba_ui_put_str(3, y, label);
    gba_ui_put_str(20, y, digits);
}

static void report(unsigned stage)
{
    REG_DISPCNT = DCNT_MODE0 | DCNT_BG2;
    REG_BLDCNT = 0;
    gba_ui_init();
    gba_ui_box(1, 1, 28, 17);
    gba_ui_put_str(3, 3, "LAB 32 - 90 UPDATES");
    gba_ui_put_str(3, 5, "ELAPSED VBLANKS");
    result(8, "LOAD", (load_sample.elapsed + PERIOD/2) / PERIOD);
    result(10, "RACE", (race_sample.elapsed + PERIOD/2) / PERIOD);
    result(14, "STAGE", stage);
    for (;;) { VBlankIntrWait(); }
}

u16 __wrap_gba_input_poll(void)
{
    static unsigned calls;
    u32 clock = now();
    if (!calls++) { load_sample.first = clock; }
    else if (!load_sample.elapsed) { load_sample.elapsed = clock - load_sample.first; }
    if (race.frames > 24) { record(&race_sample, clock); }
    if (race_sample.elapsed || calls > 1200) { report(race_sample.elapsed ? 5 : 6); }
    return 0;
}
