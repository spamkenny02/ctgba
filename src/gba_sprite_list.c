/* Reuse the native emitter (room visibility, priorities and tile selection).
 * Only the traversal changes. The upstream file is built into an archive,
 * so our definition satisfies callers before the archive member is needed. */
#define SpriteListBuild SpriteListBuildReference
#include "field/sprite_list.c"
#undef SpriteListBuild

void SpriteListBuild(void)
{
    static const u8 depths[] = { DEPTH_BEFORE, DEPTH_ORDINARY, DEPTH_BEHIND };
    s16 rows[FIELD_OBJECTS];
    unsigned used = 0;

    field_sprite_count = 0;
    for (unsigned n = 0; n < FIELD_OBJECTS; ++n) {
        object_rooms[n].listed = object_rooms[n].made;

        /* ObjectRowEnter/Leave maintain exactly one head per occupied
         * row. Use the stored row, even when screen_y has since changed. */
        int row = field_objects[n].row;
        unsigned index = (unsigned)(row - OBJECT_ROW_FIRST);
        if (index >= COUNT(row_first) || row_first[index] != n) {
            continue;
        }
        unsigned i = used++;
        while (i && rows[i - 1] < row) {
            rows[i] = rows[i - 1];
            --i;
        }
        rows[i] = (s16)row;
    }

    /* Follow the actual chains to preserve exact tie order. */
    for (unsigned d = 0; d < COUNT(depths); ++d) {
        for (unsigned i = 0; i < used; ++i) {
            u8 n = row_first[rows[i] - OBJECT_ROW_FIRST];
            while (n != NO_OBJECT) {
                if (field_objects[n].depth_list == depths[d]) {
                    add_object(n);
                }
                n = field_objects[n].after;
            }
        }
    }
}
