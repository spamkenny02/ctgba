/*
 * gba_realgame_shims.c: English-only cartridge flag.
 * ALL 7/7 native/ct gameplay libraries (field, battle, btlgfx, menu, world,
 * scene, data + text + sys = 413 objects) are linked directly with ZERO
 * gameplay stubs!
 */
#include <stdbool.h>

bool language_japanese = false;
