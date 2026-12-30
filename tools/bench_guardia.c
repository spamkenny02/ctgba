/* Diagnostic build only. Replay the prison office save using keypad inputs.
 * Measure intervals between main-loop polls with cascaded timers 2 and 3.
 * Timer 0, audio interrupts and the production rendering path remain active. */
#include "gba_platform.h"
#include "gba_ui.h"
#include "field/field_objects.h"
#include "system/system.h"
#include "system/game.h"
#include <string.h>
#include <tonc.h>

extern void FieldFrameWork(void);
extern void BattleGfxFrameWork(void);
static const u8 slot[] = {
#include "guardia_slot.inc"
};

size_t __wrap_nshvc_save_read(const char *name, void *dest, size_t capacity)
{
    if (strcmp(name, "game1.sav") || capacity < sizeof slot) { return 0; }
    memcpy(dest, slot, sizeof slot);
    return sizeof slot;
}

bool __wrap_gba_run_title_screen(void)
{
    REG_TM2CNT = REG_TM3CNT = 0;
    REG_TM2D = REG_TM3D = 0;
    REG_TM3CNT = TM_ENABLE | TM_CASCADE;
    REG_TM2CNT = TM_ENABLE | TM_FREQ_64;
    return true;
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
static Sample walk, tank;
static u16 keys;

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
    gba_ui_put_str(3, 3, "GUARDIA - 90 UPDATES");
    gba_ui_put_str(3, 5, "ELAPSED VBLANKS");
    result(8, "BRIDGE", (walk.elapsed + PERIOD/2) / PERIOD);
    result(10, "DRAGON TANK", (tank.elapsed + PERIOD/2) / PERIOD);
    result(14, "STAGE", stage);
    for (;;) { VBlankIntrWait(); }
}

u16 __wrap_gba_input_held(void) { return keys; }

u16 __wrap_gba_input_poll(void)
{
    static unsigned calls, stage, warm;
    u32 clock = now();
    const FrameWork *fw = system_frame_work_now();
    keys = 0;
    if (++calls > 4000) { report(stage); }
    if (!fw) { return 0; }
    if (fw->run == BattleGfxFrameWork && game.arrival.place == 0x1c &&
        battle_request.enemies[0].kind == 0x93) {
        if (++warm > 24) { record(&tank, clock); }
        if (tank.elapsed) { report(walk.elapsed ? 5 : 6); }
    } else if (fw->run == FieldFrameWork && field_party.members[0] < FIELD_OBJECTS) {
        const FieldObject *o = &field_objects[field_party.members[0]];
        unsigned x = o->x >> 4, y = o->y >> 4;
        if (game.arrival.place == 0x1d && field_party.player_control && calls > 180) {
            if (!stage && y >= 204) { stage = 1; }
            if (stage == 1 && x <= 87) { stage = 2; }
            if (stage == 2 && y <= 96) { stage = 3; }
            keys = stage == 0 ? KEY_DOWN : stage == 2 ? KEY_UP : KEY_LEFT;
        } else if (game.arrival.place == 0x1c) {
            stage = 4;
            if (field_party.player_control) {
                keys = KEY_LEFT;
                if (x <= 680 && x > 450) { record(&walk, clock); }
            } else if ((calls & 7u) < 3u) { keys = KEY_A; }
        }
    }
    return keys;
}
