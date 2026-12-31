/*
 * gba_platform.h: Hardware abstraction layer replacing nativeshvc (nshvc/nshvc.h)
 * for Game Boy Advance (ARM7TDMI, 16.78 MHz, 240x160).
 */
#ifndef CT_GBA_PLATFORM_H
#define CT_GBA_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t   s8;
typedef int16_t  s16;
typedef int32_t  s32;

/* GBA hardware limits */
#define GBA_SCREEN_WIDTH    240
#define GBA_SCREEN_HEIGHT   160
#define GBA_MAX_SPRITES     128
#define GBA_EWRAM_BYTES     (256u * 1024u)
#define GBA_IWRAM_BYTES     (32u * 1024u)
#define GBA_VRAM_BYTES      (96u * 1024u)
#define GBA_ROM_BASE        ((const u8 *)0x08000000u)
#define GBA_SRAM_BASE       ((volatile u8 *)0x0E000000u)

/* Fixed-point helpers (Q8.8 for Mode 7 / affine, audio fades, LFO) */
typedef s32 fx8_t;
#define FX8_FROM_INT(x)     ((fx8_t)(x) << 8)
#define FX8_TO_INT(x)       ((x) >> 8)

/* State / arena (replaces native/ct/src/system/state.c 32 MB arena) */
void gba_state_init(void);
void *gba_state_alloc(size_t bytes);
size_t gba_state_used(void);

/* Video (replaces native/ct/src/video/picture.h + nshvc renderer) */
void gba_music_vblank(void);
void gba_video_init(void);
void gba_video_set_mode(u8 gba_mode);
void gba_video_set_brightness(u8 level_0_to_15);
void gba_video_set_bg_palette(u16 index, u16 bgr15);
void gba_video_set_bg_bank(const u16 *colours);
void gba_video_set_scroll(u8 bg, s16 x, s16 y);
void gba_video_vblank_flush(void);

/* Input (replaces nshvc_input) */
u16 gba_input_poll(void);
u16 gba_input_held(void);
u16 gba_input_pressed(void);

/* Audio (replaces native/ct/src/sound/synth.c float 1032-voice synth) */
#define GBA_AUDIO_VOICES    8
#define GBA_AUDIO_HZ        16384
void gba_audio_init(void);
void gba_audio_tick_190hz(void);
void gba_audio_mix_frame(void);

/* ROM XIP asset access (replaces malloc of game.dat in data.c) */
const void *gba_data_section(u32 section_id, u32 *out_size);

#endif /* CT_GBA_PLATFORM_H */
