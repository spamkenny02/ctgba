/*
 * gba_input.c: Keypad polling mapped for native/ct frame loop.
 */
#include "gba_platform.h"
#include <tonc.h>

u16 gba_input_poll(void)
{
    key_poll();
    return (u16)key_curr_state();
}

u16 gba_input_held(void)
{
    return (u16)key_held(KEY_MASK);
}

u16 gba_input_pressed(void)
{
    return (u16)key_hit(KEY_MASK);
}
