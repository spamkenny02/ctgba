/*
 * GBA override for native/ct/src/world/world_objects.h.
 * Replaces WORLD_OBJECTS = 1024 with WORLD_OBJECTS = 64 ("There are places for
 * far more than the scripts ever start"), shrinking libct_world.a BSS by
 * ~181.7 KB with zero edits to native/ct/!
 */
#ifndef CT_WORLD_OBJECTS_H
#define CT_WORLD_OBJECTS_H

#include "data/world_script_tables.h"
#include "system/game.h"

enum { WORLD_WIDTH = 0x600, WORLD_HEIGHT = 0x400 };

#define WORLD_DOT 0x10000
static inline int world_whole(s32 value) { return value >> 16; }

static inline int world_way_across(int from, int to)
{
    return (((to - from) % WORLD_WIDTH + WORLD_WIDTH + WORLD_WIDTH / 2) % WORLD_WIDTH) - WORLD_WIDTH / 2;
}
static inline int world_way_down(int from, int to)
{
    return ((to - from + WORLD_HEIGHT / 2) & (WORLD_HEIGHT - 1)) - WORLD_HEIGHT / 2;
}
static inline int world_wrap_x(int x) { return (x % WORLD_WIDTH + WORLD_WIDTH) % WORLD_WIDTH; }
static inline int world_wrap_y(int y) { return y & (WORLD_HEIGHT - 1); }

enum { FINE_TURN = 1024 };
s16 WorldSineFine(int angle);
s16 WorldCosineFine(int angle);
s16 WorldSine(u8 angle);
s16 WorldCosine(u8 angle);
u8 WorldDirectionBetween(Spot from, Spot to);

typedef struct WorldBox { u16 left, right, up, down; } WorldBox;
bool WorldThingsTouch(Spot first, const WorldBox *first_box, Spot second, const WorldBox *second_box);

void WorldSeedChance(void);
u8 WorldChanceNumber(void);

typedef enum WorldWay { WAY_UP, WAY_DOWN, WAY_LEFT, WAY_RIGHT } WorldWay;

enum { GROUND_NO_WALKING = 3, GROUND_MARKED = 4, GROUND_NO_LANDING = 7 };
typedef struct WorldGround { u8 above_left, above_right, left, right; } WorldGround;

typedef struct WorldWalk {
    u8 way, old_way;
    bool moves;
    bool across_first;
    u8 legs;
    s16 target_x, target_y;
} WorldWalk;

typedef struct WorldObject {
    u8 kind;
    u8 state;
    u16 frames;

    u16 step, back;
    u8 wait;
    u8 command_state;
    s16 goal;
    u8 numbers[WORLD_NUMBERS];

    u16 picture_step;
    u8 picture_left;
    bool stopped;
    bool on_map;
    bool in_front, unsorted;
    bool large;
    u8 palette, depth;
    u16 tile;

    s32 x, y, x_speed, y_speed;
    WorldWalk walk;
} WorldObject;

enum { WORLD_OBJECTS = 64, WORLD_KEPT_OBJECTS = 4 };
extern WorldObject world_objects[WORLD_OBJECTS];
extern WorldObject *world_running;

typedef bool WorldObjectRun(WorldObject *object);

WorldObject *WorldStartObject(WorldObjectKind kind);
WorldObject *WorldStartInKeptPlace(WorldObjectKind kind);
WorldObject *WorldStartScript(u16 first_step);
WorldObject *WorldStartScriptInKeptPlace(u16 first_step);
WorldObject *WorldStartEngineScript(WorldEngineScript script);
void WorldClearObjects(void);
void WorldRunObjects(void);

void WorldMoveObject(WorldObject *object);
void WorldWrapPlace(WorldObject *object);
void WorldTurnSpeedAcross(WorldObject *object);
void WorldTurnSpeedDown(WorldObject *object);
static inline void world_put_object(WorldObject *object, int x, int y)
{
    object->x = x * WORLD_DOT;
    object->y = y * WORLD_DOT;
}
static inline Spot world_spot_of(const WorldObject *object)
{
    return (Spot){ (u16)world_whole(object->x), (u16)world_whole(object->y) };
}

void WorldSetPicture(WorldObject *object, u8 picture);
void WorldPictureScript(WorldObject *object);

void WorldClearSprites(void);
void WorldShowPicture(const WorldObject *object, u16 picture);
void WorldShowPictureParts(const WorldObject *object, u16 picture, unsigned parts);
void WorldLayOutSprites(void);

#endif
