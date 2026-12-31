/*
 * gba_core_bridge.c: Real GBA hardware implementations of native/ct's
 * sound/sound.h, input/pads.h, and nshvc save APIs.
 */
#include "gba_platform.h"
#include "input/pads.h"
#include "system/game.h"
#include "system/system.h"
#include "menu/menu.h"

#include "sound/sound.h"
#include "nshvc/nshvc.h"
#include <tonc.h>

extern void FieldFrameWork(void);
extern void gba_music_play(u8 song_id);
extern void gba_music_play_part(u8 song_id, bool second_part);
extern void gba_music_keep_song(void);
extern void gba_music_fade_song(u8 ticks, u8 volume);
extern void gba_music_set_ratio(u8 ticks, s8 ratio, bool apply_tempo, bool apply_pitch);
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
    /* Leave the shoulders independent at the Arris password console. */
    if ((gba_keys & (KEY_L | KEY_R)) == (KEY_L | KEY_R) &&
        game.arrival.place != 0xd8) { b |= BUTTON_X; }
    return b;
}

void pads_read(void)
{
    Buttons now = gba_keys_to_snes(gba_input_held());
    buttons.before = buttons.held;
    buttons.bare = now;
    /* Field movement runs before MenuReadPad translates this frame.
     * Mirror the configured dash action without changing the raw event keys. */
    if (now & BUTTONS_DIRECTIONS) {
        const FrameWork *fw = system_frame_work_now();
        if (fw && fw->run == FieldFrameWork) {
            u8 binding = game.settings.buttons[3];
            Buttons dash = (binding & 0xf0u) | ((binding & 15u) << 12);
            now &= ~WORK_DASH;
            if (dash && (buttons.bare & dash) == dash) { now |= WORK_DASH; }
        }
    }
    buttons.held = now;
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
static bool s_last_song_second_part;
static bool s_song_playing = false;

void SoundStart(void)
{
    s_last_song = 0xFFu;
    s_last_song_second_part = false;
    s_song_playing = false;
}

void SoundRequest(u8 command, u8 value_1, u8 value_2, u8 value_3)
{
    (void)value_3;
    if (command >= SOUND_SONG_SHORT && command <= 0x3Fu) {
        u8 song = (u8)(command - SOUND_SONG_SHORT);
        s_last_song = song;
        s_last_song_second_part = false;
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
            if (s_song_playing && s_last_song == value_1 && s_last_song_second_part ==
                (command == SOUND_SONG_SECOND_PART || command == SOUND_SONG_SECOND_PART_KEEP)) {
                break;
            }
            if (command == SOUND_SONG_KEEP || command == SOUND_SONG_SECOND_PART_KEEP) {
                gba_music_keep_song();
            }
            s_last_song = value_1;
            s_last_song_second_part = command == SOUND_SONG_SECOND_PART ||
                                      command == SOUND_SONG_SECOND_PART_KEEP;
            s_song_playing = true;
            gba_music_play_part(value_1, s_last_song_second_part);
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
    case SOUND_SONG_VOLUME:
        gba_music_fade_song(value_1, value_2);
        break;
    case SOUND_TEMPO_AND_PITCH:
    case SOUND_TEMPO:
    case SOUND_PITCH:
        gba_music_set_ratio(value_1, (s8)value_2, command != SOUND_PITCH, command != SOUND_TEMPO);
        break;
    case SOUND_SONG_LEVEL: {
        extern void gba_music_set_song_level(u8 level);
        gba_music_set_song_level(value_1 & 15u);
        break;
    }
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
        gba_music_play_part(s_last_song, s_last_song_second_part);
    }
}

/* ---- nshvc SRAM persistence (8-bit bus at 0x0E000000, multi-slot layout) ---- */
#include <string.h>

typedef struct GbaSaveSlotMap {
    const char *name;
    u32 base_off;
    u32 capacity;
} GbaSaveSlotMap;

#define GBA_SAVE_MAGIC0   0x43u /* 'C' */
#define GBA_SAVE_MAGIC1   0x54u /* 'T' */
#define GBA_SAVE_MAGIC2   0x53u /* 'S' */
#define GBA_SAVE_V1       0x31u /* '1' (legacy, no CRC) */
#define GBA_SAVE_V2       0x32u /* '2' (CRC-32 + verify-after-write) */
#define GBA_SAVE_V1_HDR   8u
#define GBA_SAVE_V2_HDR   12u

/* Compact 64-byte ROM nibble table (0 B EWRAM, ~3x faster than bit-by-bit on ARM7TDMI). */
static const u32 k_sram_crc32_nibble[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu,
    0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
    0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu,
};

static u32 sram_crc32_mem(const u8 *data, u32 n)
{
    u32 crc = 0xFFFFFFFFu;
    for (u32 i = 0; i < n; i++) {
        crc ^= data[i];
        crc = (crc >> 4) ^ k_sram_crc32_nibble[crc & 0x0Fu];
        crc = (crc >> 4) ^ k_sram_crc32_nibble[crc & 0x0Fu];
    }
    return ~crc;
}

static u32 sram_crc32_bus(volatile const u8 *src, u32 n)
{
    u32 crc = 0xFFFFFFFFu;
    for (u32 i = 0; i < n; i++) {
        crc ^= src[i];
        crc = (crc >> 4) ^ k_sram_crc32_nibble[crc & 0x0Fu];
        crc = (crc >> 4) ^ k_sram_crc32_nibble[crc & 0x0Fu];
    }
    return ~crc;
}

static u32 sram_read_u32(volatile const u8 *src)
{
    return (u32)src[0] | ((u32)src[1] << 8) | ((u32)src[2] << 16) | ((u32)src[3] << 24);
}

static void sram_write_u32(volatile u8 *dst, u32 v)
{
    dst[0] = (u8)(v & 0xFFu);
    dst[1] = (u8)((v >> 8) & 0xFFu);
    dst[2] = (u8)((v >> 16) & 0xFFu);
    dst[3] = (u8)((v >> 24) & 0xFFu);
}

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

/* Returns payload length (>0) and header size if slot holds a valid CTS2 or legacy CTS1 record. */
static u32 slot_validate(const GbaSaveSlotMap *m, u32 *out_hdr)
{
    volatile const u8 *src = GBA_SRAM_BASE + m->base_off;
    if (src[0] != GBA_SAVE_MAGIC0 || src[1] != GBA_SAVE_MAGIC1 || src[2] != GBA_SAVE_MAGIC2) {
        return 0u;
    }
    if (src[3] == GBA_SAVE_V2) {
        u32 stored = sram_read_u32(src + 4);
        u32 max_payload = m->capacity - GBA_SAVE_V2_HDR;
        if (stored == 0u || stored > max_payload) {
            return 0u;
        }
        u32 want_crc = sram_read_u32(src + 8);
        if (sram_crc32_bus(src + GBA_SAVE_V2_HDR, stored) != want_crc) {
            return 0u;
        }
        *out_hdr = GBA_SAVE_V2_HDR;
        return stored;
    }
    if (src[3] == GBA_SAVE_V1) {
        u32 stored = sram_read_u32(src + 4);
        u32 max_payload = m->capacity - GBA_SAVE_V1_HDR;
        if (stored == 0u || stored > max_payload) {
            return 0u;
        }
        *out_hdr = GBA_SAVE_V1_HDR;
        return stored;
    }
    return 0u;
}

bool gba_save_exists(void)
{
    u32 hdr = 0u;
    for (u32 i = 0; i < 3u; i++) {
        if (slot_validate(&k_save_slots[i], &hdr) != 0u) {
            return true;
        }
    }
    return false;
}

size_t nshvc_save_read(const char *slot, void *out, size_t max_bytes)
{
    const GbaSaveSlotMap *m = find_save_slot(slot);
    if (m == NULL || out == NULL || max_bytes == 0u) {
        return 0u;
    }
    u32 hdr = 0u;
    u32 stored = slot_validate(m, &hdr);
    if (stored == 0u) {
        return 0u;
    }
    volatile const u8 *src = GBA_SRAM_BASE + m->base_off + hdr;
    u32 n = (stored < max_bytes) ? stored : (u32)max_bytes;
    u8 *dst = (u8 *)out;
    for (u32 i = 0; i < n; i++) {
        dst[i] = src[i];
    }
    return n;
}

int nshvc_save_write(const char *slot, const void *data, size_t bytes)
{
    const GbaSaveSlotMap *m = find_save_slot(slot);
    if (m == NULL || data == NULL || bytes == 0u) {
        return -1;
    }
    u32 max_payload = m->capacity - GBA_SAVE_V2_HDR;
    if (bytes > max_payload) {
        return -1; /* Reject overflow instead of truncating silently. */
    }
    u32 n = (u32)bytes;
    const u8 *src = (const u8 *)data;
    volatile u8 *dst = GBA_SRAM_BASE + m->base_off;
    u32 crc = sram_crc32_mem(src, n);

    /* Clear magic first so a power loss mid-write cannot look valid. */
    dst[0] = 0u;
    dst[1] = 0u;
    dst[2] = 0u;
    dst[3] = 0u;
    for (u32 i = 0; i < n; i++) {
        dst[GBA_SAVE_V2_HDR + i] = src[i];
    }
    sram_write_u32(dst + 4, n);
    sram_write_u32(dst + 8, crc);
    /* Verify-after-write directly across the 8-bit SRAM bus. */
    if (sram_read_u32(dst + 4) != n || sram_read_u32(dst + 8) != crc ||
        sram_crc32_bus(dst + GBA_SAVE_V2_HDR, n) != crc) {
        return -2;
    }
    /* Commit magic last. */
    dst[0] = GBA_SAVE_MAGIC0;
    dst[1] = GBA_SAVE_MAGIC1;
    dst[2] = GBA_SAVE_MAGIC2;
    dst[3] = GBA_SAVE_V2;
    return 0;
}

int nshvc_save_delete(const char *slot)
{
    const GbaSaveSlotMap *m = find_save_slot(slot);
    if (m == NULL) {
        return -1;
    }
    volatile u8 *dst = GBA_SRAM_BASE + m->base_off;
    for (u32 i = 0; i < GBA_SAVE_V2_HDR; i++) {
        dst[i] = 0u;
    }
    return 0;
}
