/* Compare the native field line code with the GBA build on the host.
 * Link the optimized screen_lines.o separately, as described in ARCHITECTURE.md. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "field/field_frame.h"

#define FieldLinesShow ReferenceShow
#define FieldDialogueLinesAre ReferenceLines
#define FieldWavesStep ReferenceStep
#include "field/screen_lines.c"
#undef FieldLinesShow
#undef FieldDialogueLinesAre
#undef FieldWavesStep

Picture picture;
View view;
FieldScreen field_screen;
FieldEffect field_effect;
Dialogue dialogue;
static s32 buffer[SCREEN_LINES];
static unsigned windows;

s32 *picture_lines_tall(nshvc_line_field field) { (void)field; return buffer; }
s32 *picture_lines_beside(nshvc_line_field field) { (void)field; return buffer; }
void picture_middle(int left, int right)
{
    assert(left == 0 && right == SCREEN_WIDTH - 1);
    ++windows;
}
int FieldLayerSlideY(int layer) { return 7 * layer; }
DialogueShade FieldDialogueShade(int line)
{
    return (DialogueShade){ .strength = line % 32, .subtract = (line & 1) != 0 };
}

static void reset_lines(void)
{
    for (unsigned i = 0; i < SCREEN_LINES; ++i) { buffer[i] = 1000 + i; }
    picture.math_half = picture.math_with_sub = true;
    windows = 0;
}

static void compare(bool battle)
{
    s32 expected[SCREEN_LINES];
    reset_lines();
    ReferenceShow(battle);
    memcpy(expected, buffer, sizeof(expected));
    unsigned calls = windows;
    bool half = picture.math_half, sub = picture.math_with_sub;
    reset_lines();
    FieldLinesShow(battle);
    assert(memcmp(expected, buffer, sizeof(expected)) == 0);
    assert(calls == windows && half == picture.math_half && sub == picture.math_with_sub);

    reset_lines();
    ReferenceLines(NSHVC_LINE_FIXED, 71);
    memcpy(expected, buffer, sizeof(expected));
    reset_lines();
    FieldDialogueLinesAre(NSHVC_LINE_FIXED, 71);
    assert(memcmp(expected, buffer, sizeof(expected)) == 0);
}

int main(void)
{
    unsigned count = 0;
    for (unsigned flags = 0; flags < 16; ++flags) {
        field_screen.waves[LAYER_2] = flags & 1;
        field_screen.waves[LAYER_3] = (flags & 2) != 0;
        picture.sub = flags & 4;
        for (unsigned place = 0; place <= DIALOGUE_BOTTOM; ++place) {
            dialogue.place = place;
            for (unsigned lines = 0; lines <= DIALOGUE_OPEN_LINES; ++lines) {
                dialogue.open_lines = lines;
                field_screen.wave_line = lines;
                compare((flags & 8) != 0);
                ++count;
            }
        }
    }
    printf("[PASS] %u field line cases match upstream\n", count);
}
