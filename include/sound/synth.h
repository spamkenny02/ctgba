/*
 * sound/synth.h (GBA override): Shadows native/ct/src/sound/synth.h via -Iinclude.
 * Provides the exact synthesizer contract expected by native/ct/src/sound/driver/,
 * backed by an 8-voice fixed-point DirectSound A/B mixer in IWRAM (no float FIR echo,
 * no 1032-voice allocation, no nshvc dependency).
 */
#ifndef CT_SYNTH_H
#define CT_SYNTH_H

#include "system/types.h"

/* Exact GBA frame-synced rate: 16,777,216 / 924 = 18,157 Hz -> 304 samples/frame. */
enum { SYNTH_HZ = 18157 };
enum { SYNTH_FRAME_SAMPLES = 304 };
/* Logical IDs match driver.h's _Static_assert; gba_audio.c folds effect slots into 4 physical voices. */
enum { SYNTH_SONG_VOICES = 8, SYNTH_EFFECTS = 2 * 256, SYNTH_EFFECT_VOICES = 2 };
enum { SYNTH_GROUPS = 1 + SYNTH_EFFECTS, SYNTH_VOICES = SYNTH_SONG_VOICES + SYNTH_EFFECTS * SYNTH_EFFECT_VOICES };
enum { GBA_PHYS_EFFECT_VOICES = 4, GBA_PHYS_VOICES = SYNTH_SONG_VOICES + GBA_PHYS_EFFECT_VOICES };

typedef struct SynthSample {
    const s16 *values;
    u32 length;
    u32 loop;
} SynthSample;

typedef struct SynthEnvelope {
    s32 rise_q12;
    s32 fall_q12;
    s32 sustain_q12;
    s32 held_fall_q12;
} SynthEnvelope;

SynthEnvelope synth_envelope_of(u8 attack, u8 decay, u8 sustain_level, u8 sustain_rate);

void synth_reset(void);
void synth_key_on(unsigned v, SynthSample sample);
void synth_key_off(unsigned v);
void synth_envelope(unsigned v, SynthEnvelope envelope);
bool synth_sounds(unsigned v);
void synth_rate(unsigned v, float rate, u32 after);
void synth_volume(unsigned v, float left, float right);
void synth_route(unsigned v, bool noise, bool echo, bool bent);

void synth_main_volume(float volume);
void synth_noise_rate(unsigned group, u8 rate);
void synth_echo_length(u32 frames);
void synth_echo(float volume, float feedback, const float taps[8]);

void synth_hold(bool on);
void synth_shut(void);
void synth_render(float *lr, u32 frames);

/* Direct fixed-point helpers for GBA-native callers. */
void synth_rate_q12(unsigned v, u32 step_q12);
void synth_volume_q8(unsigned v, s16 left_q8, s16 right_q8);
void synth_test_beep(u32 voice, u32 freq_hz);

#endif /* CT_SYNTH_H */
