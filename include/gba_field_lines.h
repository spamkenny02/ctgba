#ifndef GBA_FIELD_LINES_H
#define GBA_FIELD_LINES_H

#include "video/picture.h"

/* In gba_picture.c both accessors always return the same scratch buffer
 * without touching its contents. Make that visible to the compiler only
 * in field/screen_lines.c so middle_of's self-copy disappears. Keep the
 * actual line writes, dialogue shading and wave calculations intact. */
extern s32 *picture_lines_tall(nshvc_line_field field) __attribute__((const));
#define picture_lines_beside picture_lines_tall

#endif
