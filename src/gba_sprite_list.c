#include "field/field_objects.h"

/* In the GBA field path __wrap_FieldSpritesShow bypasses the software
 * list entirely. sync_real_field_sprites reads field_objects directly.
 * Keep the buffer handoff used by object_poses.c even for hidden actors. */
void SpriteListBuild(void)
{
    field_sprite_count = 0;
    for (unsigned n = 0; n < FIELD_OBJECTS; ++n) {
        object_rooms[n].listed = object_rooms[n].made;
    }
}
