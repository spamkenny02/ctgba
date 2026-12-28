/*
 * gba_scene_compact.c: Compact GBA implementations for the 4 widescreen-heavy
 * scene objects (warp.o 388 KB, scene_sprites.o 144 KB, flight_lamps.o 92 KB,
 * scene_stars.o 48 KB -> ~6 KB total BSS), with zero edits to native/ct/.
 */
#include "gba_platform.h"
#include "field/field_video.h"
#include "scene/scene_routines.h"
#include "scene/scene_state.h"
#include "scene/scene_video.h"
#include "system/window_shapes.h"
#include "video/picture.h"
#include <string.h>

/* ---- scene_sprites (GBA hardware limit: 128 OAM sprites instead of 2048) ---- */
#define GBA_SCENE_SPRITES 128u
static Sprite s_scene_lists[2][GBA_SCENE_SPRITES];
static u16 s_drawn_count;
static u8  s_drawn;

void SceneSpriteAdd(Sprite sprite)
{
    if (s_drawn_count < GBA_SCENE_SPRITES) {
        sprite.shown = true;
        s_scene_lists[s_drawn][s_drawn_count++] = sprite;
    }
}

void SceneSpritesClear(void)
{
    s_drawn_count = 0u;
}

void SceneSendSprites(void)
{
    unsigned count = s_drawn_count < GBA_SCENE_SPRITES ? s_drawn_count : GBA_SCENE_SPRITES;
    memset(picture.sprites, 0, sizeof(picture.sprites));
    memcpy(picture.sprites, s_scene_lists[s_drawn], count * sizeof(Sprite));
    picture.side_sprites = NULL;
    picture.side_sprite_count = 0u;
    s_drawn ^= 1u;
    SceneSpritesClear();
}

void SceneDrawPart(const ScenePart *part, int x, int y)
{
    SceneSpriteAdd((Sprite){
        .x = (s16)(x + part->x), .y = (s16)(y + part->y),
        .tile = part->tile, .palette = part->palette,
        .priority = part->priority, .hflip = part->hflip,
        .vflip = part->vflip, .large = part->large
    });
}

void SceneDrawParts(ScenePartList list, int x, int y)
{
    for (u32 i = 0; i < list.count; i++) {
        SceneDrawPart(&list.parts[i], x, y);
    }
}

void SceneDrawNumber(u16 number, int x, int y)
{
    enum { ZERO_TILE = 0x20 };
    for (unsigned i = 0; i < SCENE_DIGITS && (i == 0u || number != 0u); i++) {
        ScenePart part = scene_digits[i];
        part.tile = (u16)(part.tile + ZERO_TILE + number % 10u);
        SceneDrawPart(&part, x, y);
        number /= 10u;
    }
}

const u8 *SceneTextDraw(const u8 *text, u8 *column, u8 *line, u16 first_tile, u8 palette)
{
    enum { LINE_HEIGHT = 16, SPACE_WIDTH = 8, NARROW = 9, NEXT_ROW = 0x10 };
    int x = *column, y = *line;
    u8 code;
    while ((code = *text++) != TEXT_ENDS) {
        Sprite letter = { .palette = palette, .priority = 3 };
        unsigned number = code - LETTER_FIRST;
        if (code == TEXT_PLACE) {
            x = *column = *text++;
            y = *line = *text++;
        } else if (code == TEXT_NEXT_LINE) {
            x = *column;
            y += LINE_HEIGHT;
        } else if (code == TEXT_SPACE) {
            x += SPACE_WIDTH;
        } else if (number < LETTERS_OF_SPRITES) {
            letter.x = (s16)x;
            letter.y = (s16)y;
            letter.tile = (u16)(first_tile + scene_letter_tiles[number]);
            letter.large = scene_letter_widths[number] >= NARROW;
            SceneSpriteAdd(letter);
            if (!letter.large) {
                letter.y += 8;
                letter.tile += NEXT_ROW;
                SceneSpriteAdd(letter);
            }
            x += scene_letter_widths[number] + 1;
        }
    }
    return text;
}

/* ---- scene_stars (128 stars, original SNES count, instead of 8192) ---- */
#define GBA_STARS 128u
typedef struct GbaStar { s16 across, down; u8 depth; } GbaStar;
static GbaStar s_stars[GBA_STARS];
static bool s_stars_behind;

static u16 gba_star_rand(void)
{
    static u32 seed = 0x13572468u;
    seed = seed * 1103515245u + 12345u;
    return (u16)(seed >> 16);
}

void SceneStarsScatter(void)
{
    for (u32 i = 0; i < GBA_STARS; i++) {
        s_stars[i].across = (s16)gba_star_rand();
        s_stars[i].down   = (s16)gba_star_rand();
        s_stars[i].depth  = (u8)(gba_star_rand() & 0x7Fu);
    }
    s_stars_behind = false;
}

void SceneStarsBehind(void)
{
    s_stars_behind = true;
}

void SceneStarsMove(void)
{
    for (u32 i = 0; i < GBA_STARS; i++) {
        int d = (int)s_stars[i].depth - 1;
        if (d < 0) {
            d += 128;
            s_stars[i].across = (s16)gba_star_rand();
            s_stars[i].down   = (s16)gba_star_rand();
        }
        s_stars[i].depth = (u8)d;
    }
}

void SceneStarsDraw(void)
{
    for (u32 i = 0; i < GBA_STARS; i++) {
        int sx = GBA_SCREEN_WIDTH / 2 + (s_stars[i].across >> 9);
        int sy = GBA_SCREEN_HEIGHT / 2 + (s_stars[i].down >> 9);
        if (sx >= 0 && sx < GBA_SCREEN_WIDTH && sy >= 0 && sy < GBA_SCREEN_HEIGHT) {
            Sprite sp;
            memset(&sp, 0, sizeof(sp));
            sp.x = (s16)sx;
            sp.y = (s16)sy;
            sp.tile = 0x60u;
            sp.palette = 1u;
            sp.priority = s_stars_behind ? 3u : 1u;
            SceneSpriteAdd(sp);
        }
    }
}

/* ---- flight_lamps ----
 * The depth projected lamp field is too large for the current GBA scene
 * overlay. Keep the native call ABI intact and preserve the already prepared
 * scene figures while the compact renderer is active. */
void FlightLampsShow(const SceneEye *eye, const SceneGround *ground)
{
    (void)eye;
    (void)ground;
}

/* ---- warp ----
 * Keep the field picture visible while the compact GBA build advances the
 * warp script. The full SNES column shear needs more than the available scene
 * overlay, but the setup still has to publish valid layers and colours. */
static void colour_effects(ColourFadeKind kind, u8 speed, u8 from, u8 to)
{
    enum { COUNT_OF_EACH = 32 };
    static const u8 firsts[2] = { 32, 80 };

    for (unsigned i = 0; i < COUNT(firsts); i++) {
        scene_colour_fades[i] = (ColourFade){
            .kind = (u8)kind, .first = firsts[i], .count = COUNT_OF_EACH, .step = speed, .frames = 1,
            .level = from, .end = to
        };
    }
}

static u16 s_warp_phase;
static u8  s_warp_slope;
static bool s_warp_active;

bool gba_scene_warp_params(u16 *phase, u8 *slope)
{
    if (!s_warp_active) {
        return false;
    }
    if (phase != NULL) { *phase = s_warp_phase; }
    if (slope != NULL) { *slope = s_warp_slope; }
    return true;
}

void SceneWarpSetUp(void)
{
    bool short_form = (scene_number & SCENE_SHORT) != 0;
    s_warp_phase = 0u;
    s_warp_slope = 0u;
    s_warp_active = true;
    SceneScriptStart(VIEW_OBJECT, short_form ? SCRIPT_WARP_SHORT : SCRIPT_WARP);
    SceneScriptStart(MOVING_OBJECT, short_form ? SCRIPT_WARP_GROUND_SHORT : SCRIPT_WARP_GROUND);
    SceneScriptRun(VIEW_OBJECT);
    picture.mode = 1;
    SceneLayerShows(LAYER_2, &field_ground_tiles);
    picture.sprite_tiles = &scene_sprite_tiles;
    picture.main = SHOW_1 | SHOW_2 | SHOW_SPRITES;
    picture.sub = SHOW_2 | SHOW_SPRITES;
    picture.math_with_sub = true;
    picture.math_layers = SHOW_1;
    picture.wide = true;
    SceneNoColourFades();
    memcpy(screen_colours, shown_colours, sizeof(screen_colours));
    colour_effects(FADE_DARK, 1, 0, 0);
    SceneRunSoundSystem();
    scene_wipe_out = WIPE_COVERS;
}
void SceneWarpWindow(void)
{
    enum { WIPE_WINDOW = 1 };
    (void)WindowWipeStep();
    WindowWipeDraw(WIPE_WINDOW);
}
void SceneWarpColumns(void)
{
    u8 slope = scene_moving.warp.slope & 7u;
    scene_moving.warp.slope = slope;
    scene_moving.warp.frames_left--;
    s_warp_slope = slope;
    s_warp_phase = (u16)(s_warp_phase + (slope ? (u16)(slope * 2u) : 2u));
}

void SceneWarpSendColumns(void)
{
    /* The compact renderer keeps the valid field layers from setup. */
}

void SceneWarpColoursOut(void)
{
    if (scene_colour_fades[0].kind == FADE_NONE) {
        colour_effects(FADE_DARK, ((scene_number & SCENE_SHORT) != 0) ? 6 : 1, 0, 0xFF);
        SceneReplaceTask(RUN_WARP_COLOURS_BACK);
    }
}

void SceneWarpColoursBack(void)
{
    if (scene_colour_fades[0].kind == FADE_NONE) {
        colour_effects(FADE_LIGHT, ((scene_number & SCENE_SHORT) != 0) ? 8 : 4, 0, 0xFF);
        SceneReplaceTask(RUN_WARP_COLOURS_LAST);
    }
}

void SceneWarpColoursLast(void)
{
    if (scene_colour_fades[0].kind == FADE_NONE) {
        s_warp_active = false;
        picture.sub = 0;
        colour_effects(FADE_LIGHT, ((scene_number & SCENE_SHORT) != 0) ? 8 : 3, 0xFF, 0);
        SceneEndTask();
    }
}
