/*
 * gba_core_bridge.c: Real GBA hardware implementations of native/ct's
 * sound/sound.h, input/pads.h, and nshvc save APIs.
 */
#include "gba_platform.h"
#include "input/pads.h"
#include "sound/sound.h"
#include "nshvc/nshvc.h"
#include <tonc.h>

extern void gba_music_play(u8 song_id);
extern void gba_music_pause(bool pause);
extern void gba_sfx_play(u8 sfx_id);

/* ---- input/pads.h ---- */
PadButtons buttons;

static Buttons gba_keys_to_snes(u16 gba_keys)
{
    Buttons b = 0;
    if (gba_keys & KEY_A)      { b |= BUTTON_A; }
    if (gba_keys & KEY_B)      { b |= BUTTON_B; }
    if (gba_keys & KEY_L)      { b |= BUTTON_L; }
    if (gba_keys & KEY_R)      { b |= BUTTON_R; }
    if (gba_keys & KEY_UP)     { b |= BUTTON_UP; }
    if (gba_keys & KEY_DOWN)   { b |= BUTTON_DOWN; }
    if (gba_keys & KEY_LEFT)   { b |= BUTTON_LEFT; }
    if (gba_keys & KEY_RIGHT)  { b |= BUTTON_RIGHT; }
    if (gba_keys & KEY_START)  { b |= BUTTON_START; }
    if (gba_keys & KEY_SELECT) { b |= BUTTON_SELECT; }
    /* Chord L+R = X (Menu), B+SELECT = Y for 10-button SNES parity on GBA. */
    if ((gba_keys & (KEY_L | KEY_R)) == (KEY_L | KEY_R)) { b |= BUTTON_X; }
    return b;
}

void pads_read(void)
{
    Buttons now = gba_keys_to_snes(gba_input_held());
    buttons.before = buttons.held;
    buttons.held = now;
    buttons.bare = now;
    buttons.pressed = (Buttons)(now & (Buttons)~buttons.before);
    buttons.repeating = buttons.pressed;
}

Buttons pad_held(unsigned pad)
{
    return (pad == 0u) ? gba_keys_to_snes(gba_input_held()) : 0u;
}

Buttons pad_buttons(unsigned pad)
{
    return (pad == 0u) ? gba_keys_to_snes(gba_input_held()) : 0u;
}

Buttons pad_touched(unsigned pad)
{
    (void)pad;
    return 0u;
}

Buttons action_button(unsigned action)
{
    (void)action;
    return 0u;
}

/* ---- sound/sound.h ---- */
static u8 s_last_song = 0xFFu;
static bool s_song_playing = false;

void SoundStart(void)
{
    s_last_song = 0xFFu;
    s_song_playing = false;
}

void SoundRequest(u8 command, u8 value_1, u8 value_2, u8 value_3)
{
    (void)value_2;
    (void)value_3;
    if (command >= SOUND_SONG_SHORT && command <= 0x3Fu) {
        u8 song = (u8)(command - SOUND_SONG_SHORT);
        s_last_song = song;
        s_song_playing = true;
        gba_music_play(song);
        return;
    }
    switch (command) {
    case SOUND_SONG:
    case SOUND_SONG_SECOND_PART:
    case SOUND_SONG_KEEP:
    case SOUND_SONG_SECOND_PART_KEEP:
        if (value_1 != SOUND_NO_SONG) {
            s_last_song = value_1;
            s_song_playing = true;
            gba_music_play(value_1);
        }
        break;
    case SOUND_EFFECT:
    case SOUND_EFFECT_LOWER:
        if (value_1 != SOUND_NO_EFFECT) {
            gba_sfx_play((u8)(1u + (value_1 % 6u)));
        }
        break;
    case SOUND_STOP_ALL:
    case SOUND_STOP_SONG:
        s_song_playing = false;
        gba_music_pause(true);
        break;
    case SOUND_PAUSE:
        gba_music_pause(value_1 != 0u);
        break;
    default:
        break;
    }
}

void SoundSendDirect(u8 command, u8 v1, u8 v2, u8 v3)
{
    SoundRequest(command, v1, v2, v3);
}

void SoundWantEffectSet(SoundEffectSet set)
{
    (void)set;
}

u8   SoundFadeLeft(void)    { return 0u; }
u8 SoundSongMark(void)
{
    extern u8 gba_music_song_mark(void);
    return gba_music_song_mark();
}
bool SoundSongPlays(void)   { return s_song_playing; }
u8   SoundSongVoices(void)  { return s_song_playing ? 0xFFu : 0u; }
u8   SoundEffectLines(void) { return 0u; }

void SoundPlayAnew(void)
{
    if (s_last_song != SOUND_NO_SONG) {
        gba_music_pause(false);
        gba_music_play(s_last_song);
    }
}

/* ---- nshvc SRAM persistence (8-bit bus at 0x0E000000, multi-slot layout) ---- */
#include <string.h>

typedef struct GbaSaveSlotMap {
    const char *name;
    u32 base_off;
    u32 capacity;
} GbaSaveSlotMap;

#define GBA_SAVE_MAGIC0 0x43u /* 'C' */
#define GBA_SAVE_MAGIC1 0x54u /* 'T' */
#define GBA_SAVE_MAGIC2 0x53u /* 'S' */
#define GBA_SAVE_MAGIC3 0x31u /* '1' */
#define GBA_SAVE_HDR    8u

static const GbaSaveSlotMap k_save_slots[] = {
    { "game1.sav",  0x0100u, 2048u },
    { "game2.sav",  0x0900u, 2048u },
    { "game3.sav",  0x1100u, 2048u },
    { "common.sav", 0x1900u,  256u },
};

static const GbaSaveSlotMap *find_save_slot(const char *slot)
{
    if (slot == NULL) { return NULL; }
    for (u32 i = 0; i < (sizeof(k_save_slots) / sizeof(k_save_slots[0])); i++) {
        if (strcmp(slot, k_save_slots[i].name) == 0) {
            return &k_save_slots[i];
        }
    }
    return NULL;
}

static bool slot_has_magic(const GbaSaveSlotMap *m)
{
    volatile const u8 *src = GBA_SRAM_BASE + m->base_off;
    return src[0] == GBA_SAVE_MAGIC0 && src[1] == GBA_SAVE_MAGIC1 &&
           src[2] == GBA_SAVE_MAGIC2 && src[3] == GBA_SAVE_MAGIC3;
}

bool gba_save_exists(void)
{
    for (u32 i = 0; i < 3u; i++) {
        if (slot_has_magic(&k_save_slots[i])) {
            return true;
        }
    }
    return false;
}

size_t nshvc_save_read(const char *slot, void *out, size_t max_bytes)
{
    const GbaSaveSlotMap *m = find_save_slot(slot);
    if (m == NULL || !slot_has_magic(m)) {
        return 0u;
    }
    volatile const u8 *src = GBA_SRAM_BASE + m->base_off;
    u32 stored = (u32)src[4] | ((u32)src[5] << 8) | ((u32)src[6] << 16) | ((u32)src[7] << 24);
    u32 max_payload = m->capacity - GBA_SAVE_HDR;
    if (stored == 0u || stored > max_payload) {
        return 0u;
    }
    u32 n = (stored < max_bytes) ? stored : (u32)max_bytes;
    u8 *dst = (u8 *)out;
    for (u32 i = 0; i < n; i++) {
        dst[i] = src[GBA_SAVE_HDR + i];
    }
    return n;
}

int nshvc_save_write(const char *slot, const void *data, size_t bytes)
{
    const GbaSaveSlotMap *m = find_save_slot(slot);
    if (m == NULL) {
        return -1;
    }
    u32 max_payload = m->capacity - GBA_SAVE_HDR;
    u32 n = (bytes > max_payload) ? max_payload : (u32)bytes;
    volatile u8 *dst = GBA_SRAM_BASE + m->base_off;
    const u8 *src = (const u8 *)data;
    for (u32 i = 0; i < n; i++) {
        dst[GBA_SAVE_HDR + i] = src[i];
    }
    dst[4] = (u8)(n & 0xFFu);
    dst[5] = (u8)((n >> 8) & 0xFFu);
    dst[6] = (u8)((n >> 16) & 0xFFu);
    dst[7] = (u8)((n >> 24) & 0xFFu);
    dst[0] = GBA_SAVE_MAGIC0;
    dst[1] = GBA_SAVE_MAGIC1;
    dst[2] = GBA_SAVE_MAGIC2;
    dst[3] = GBA_SAVE_MAGIC3;
    return 0;
}

int nshvc_save_delete(const char *slot)
{
    const GbaSaveSlotMap *m = find_save_slot(slot);
    if (m == NULL) {
        return -1;
    }
    volatile u8 *dst = GBA_SRAM_BASE + m->base_off;
    for (u32 i = 0; i < GBA_SAVE_HDR; i++) {
        dst[i] = 0u;
    }
    return 0;
}
