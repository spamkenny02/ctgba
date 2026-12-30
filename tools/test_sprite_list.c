/* Host differential test. Link with src/gba_sprite_list.c and field/object_rows.c. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "field/field_map.h"
#include "field/field_objects.h"

void SpriteListBuildReference(void);
FieldObject field_objects[FIELD_OBJECTS];
ObjectRoom object_rooms[FIELD_OBJECTS];
ObjectSprite object_sprites[FIELD_OBJECTS][LOOK_SPRITES_MOST];
u8 row_first[OBJECT_ROW_END - OBJECT_ROW_FIRST];
Sprite field_sprites[FIELD_SPRITES];
u16 field_sprite_count;

bool FieldInPlace(int x) { return x >= 0 && x < 256; }
bool MapRoomHides(int x, int y) { return x == 10 && y > 0; }

static unsigned random_value(void)
{
    static unsigned state = 42;
    state = state * 1664525u + 1013904223u;
    return state >> 8;
}

static void compare(void)
{
    static Sprite expected[FIELD_SPRITES];
    memset(field_sprites, 0, sizeof(field_sprites));
    SpriteListBuildReference();
    unsigned count = field_sprite_count;
    memcpy(expected, field_sprites, sizeof(expected));
    memset(field_sprites, 0, sizeof(field_sprites));
    for (unsigned i = 0; i < FIELD_OBJECTS; ++i) {
        object_rooms[i].listed = 0xff;
    }
    SpriteListBuild();
    assert(field_sprite_count == count);
    for (unsigned i = 0; i < count; ++i) {
        const Sprite *a = expected + i, *b = field_sprites + i;
        assert(a->x == b->x && a->y == b->y && a->tile == b->tile);
        assert(a->palette == b->palette && a->priority == b->priority);
        assert(a->large == b->large && a->shown == b->shown);
    }
    for (unsigned i = 0; i < FIELD_OBJECTS; ++i) {
        assert(object_rooms[i].listed == object_rooms[i].made);
    }
}

int main(void)
{
    ObjectListsClear();
    compare();
    for (unsigned i = 0; i < FIELD_OBJECTS; ++i) {
        FieldObject *o = field_objects + i;
        o->look.size = LOOK_HUGE;
        o->has_sprites = true;
        o->depth_list = i % 3;
        ObjectRowEnter(o);
    }
    compare();
    assert(field_sprite_count == FIELD_SPRITES);
    for (unsigned trial = 0; trial < 5000; ++trial) {
        for (unsigned j = 0; j < 12; ++j) {
            unsigned i = random_value() % FIELD_OBJECTS;
            FieldObject *o = field_objects + i;
            ObjectRowLeave(o);
            object_rooms[i].made = random_value() % 2;
            o->screen_x = (s16)(random_value() % 300 - 16);
            o->screen_y = (s16)(random_value() % 8192 - 3000);
            o->has_sprites = random_value() % 5 != 0;
            o->depth_list = random_value() % 3;
            o->look.size = random_value() % LOOK_SIZES;
            if (random_value() % 4) { ObjectRowEnter(o); }
        }
        compare();
    }
    puts("[PASS] 5002 sprite lists match upstream");
}
