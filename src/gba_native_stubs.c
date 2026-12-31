/*
 * gba_native_stubs.c: Minimal GBA platform implementations for the last ~22
 * desktop/touch/movie/language symbols referenced across all 416 unmodified
 * native/ct object files (field + world + battle + btlgfx + scene + menu + data).
 */
#include "gba_platform.h"
#include "field/field.h"
#include "field/field_objects.h"
#include "input/touch.h"
#include "input/typing.h"
#include "menu/menu.h"
#include "data/touch_texts.h"
#include "video/picture.h"
#include "video/view.h"
#include "system/game.h"
#include "system/system.h"
#include <math.h>
#include <string.h>

View view = { .margin = 0, .margin_rows = 0 };

static const FrameWork *s_cur_framework;
volatile bool gba_restart_requested;

const FrameWork *system_frame_work(const FrameWork *work)
{
    const FrameWork *prev = s_cur_framework;
    /* MenuTransfersReset starts at brightness zero, but setup reuses
     * field VRAM long before the first MenuCommit reaches picture_send.
     * Apply that initial level before setup. Let the menu own its fade. */
    /* FieldTakeScreen can also replace a map without changing the
     * framework pointer, for example during testimony at the trial. */
    if (work && (work->run == FieldFrameWork ||
                 (work != prev && work->run == MenuFrameWork))) {
        gba_video_set_brightness(0);
    }
    s_cur_framework = work;
    return prev;
}

const FrameWork *system_frame_work_now(void) { return s_cur_framework; }
void system_restart(void) { gba_restart_requested = true; }
static u8 s_pending_save_slot = 0xFFu;

void gba_set_pending_save_slot(u8 slot)
{
    s_pending_save_slot = slot;
}

/* Both boot paths skip Place 0. Script 0x17 assigns the purse, the
 * 8.8 shop multiplier, fixed party member and Leene encounter flag
 * at offsets 0xB9..0xDF. Never apply these defaults to a loaded save. */
void gba_new_game(void)
{
    extern void MenuNewGameMemory(void);
    MenuNewGameMemory();
    game.begun = true;
    game.arrival = (Arrival){ .place = 1u, .x = 10u, .y = 10u, .facing = FACE_DOWN };
    game.money = 400u;
    game.story[STORY_SHOP_PRICES + 1] = 1u;
    game.story[STORY_MEMBERS_WHO_STAY] = 0x80u;
    game.story[0x54] |= 0x80u;
}

void quick_save_return(void)
{
    /* GameMain() calls start_game() which memsets game up to story before
     * calling quick_save_return(). Restore the selected save slot here so
     * CONTINUER survives start_game() with zero extra EWRAM buffer. */
    if (s_pending_save_slot < 3u) {
        extern void MenuSaveRead(unsigned place);
        u8 slot = s_pending_save_slot;
        s_pending_save_slot = 0xFFu;
        MenuSaveRead(slot);
        return;
    }
    if (game.begun) {
        return;
    }
    gba_new_game();
}

void MoviePlay(unsigned number) { (void)number; }

bool controls_can_change(void) { return false; }

/* Language switching (English-only GBA cartridge) */
bool language_may_change(void) { return false; }
void language_change(bool to_japanese) { (void)to_japanese; }
void language_name_given(unsigned character) { (void)character; }
void language_names_begin(Game *of)
{
    static const u8 k_default_names[NAMES][NAME_LETTERS] = {
        { 0xA2, 0xCB, 0xC8, 0xC7, 0xC8, 0x00 }, /* Crono */
        { 0xAC, 0xBA, 0xCB, 0xC5, 0xBE, 0x00 }, /* Marle */
        { 0xAB, 0xCE, 0xBC, 0xBC, 0xBA, 0x00 }, /* Lucca */
        { 0xB1, 0xC8, 0xBB, 0xC8, 0x00, 0x00 }, /* Robo  */
        { 0xA5, 0xCB, 0xC8, 0xC0, 0x00, 0x00 }, /* Frog  */
        { 0xA0, 0xD2, 0xC5, 0xBA, 0x00, 0x00 }, /* Ayla  */
        { 0xAC, 0xBA, 0xC0, 0xCE, 0xCC, 0x00 }, /* Magus */
        { 0xA4, 0xC9, 0xC8, 0xBC, 0xC1, 0x00 }, /* Epoch */
    };
    if (of == NULL) {
        return;
    }
    memcpy(of->names, k_default_names, sizeof(of->names));
    memset(of->other_names, 0, sizeof(of->other_names));
    of->names_japanese = false;
}
void language_names_fit(Game *of) { (void)of; }

/* Touch/keyboard stubs (GBA has physical buttons only) */
bool touch_shows(void) { return false; }
TouchChoice touch_choice(void) { return (TouchChoice){ .on = -1, .taken = -1 }; }
int  touch_column_beside_stick(void) { return 0; }
TouchPoint touch_point(void) { return (TouchPoint){0}; }
bool touch_spot_held(TouchSpot spot) { (void)spot; return false; }
u64 touch_asked_spots(void) { return 0; }
void touch_script_asks(u16 place, Buttons button) { (void)place; (void)button; }
TouchDeed touch_script_deed(void) { return DEED_NONE; }
const BlockSet *touch_text(const BlockSet *texts, u16 *number) { (void)number; return texts; }

bool typing_needs_keyboard(void) { return false; }
char typing_next(void) { return 0; }
void typing_switch_keyboard(void) {}

/* Affine Figure helpers (video/picture.h) */
Figure picture_figure(const TileSet *tiles, unsigned tile, unsigned wide, unsigned high,
                      unsigned palette, float x, float y, float size, float turn)
{
    Figure f;
    memset(&f, 0, sizeof(f));
    f.tiles = tiles;
    f.tile = (u16)tile;
    f.wide = (u8)wide;
    f.high = (u8)high;
    f.first_colour = (u8)(128u + 16u * palette);
    float hw = (float)(wide * 4u) * size;
    float hh = (float)(high * 4u) * size;
    float c = cosf(turn), s = sinf(turn);
    float dx[4] = { -hw,  hw, -hw,  hw };
    float dy[4] = { -hh, -hh,  hh,  hh };
    for (int i = 0; i < 4; i++) {
        f.corner[i].x = x + dx[i] * c - dy[i] * s;
        f.corner[i].y = y + dx[i] * s + dy[i] * c;
    }
    return f;
}

static void swap_corner(Figure *f, int a, int b)
{
    float tx = f->corner[a].x, ty = f->corner[a].y;
    f->corner[a].x = f->corner[b].x; f->corner[a].y = f->corner[b].y;
    f->corner[b].x = tx; f->corner[b].y = ty;
}

void figure_flip(Figure *figure, bool across, bool down)
{
    if (figure == NULL) { return; }
    if (across) {
        swap_corner(figure, 0, 1);
        swap_corner(figure, 2, 3);
    }
    if (down) {
        swap_corner(figure, 0, 2);
        swap_corner(figure, 1, 3);
    }
}
