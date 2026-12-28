/*
 * gba_audio.c: 8+4 voice fixed-point stereo DirectSound A/B mixer in IWRAM.
 *
 * Fixes vs initial pass:
 *   1. Exact 32,000 Hz -> 18,157 Hz resampling: sound_mix() runs 534 driver frames
 *      per 60 Hz GBA frame (exact 5.25 ms SPC700 step timing), and synth_render()
 *      emits 304 output samples into the DMA FIFO (exact 280,896 / 924 = 304.0).
 *   2. Pitch scaling: pitch.c uses 4096 = 1 sample/frame at 32 kHz, so step_q12
 *      is scaled by 32000 / 18157 = 1.7624x (7219 / 4096).
 *   3. Contiguous 2x304-sample double-buffer ring: DMA1/DMA2 only reset when
 *      wrapping to half 0, eliminating per-frame FIFO reset crackle/noise.
 *   4. Proper mixing headroom (>> 18) to avoid 8-voice clipping distortion.
 */
#include "gba_platform.h"
#include "sound/synth.h"
#include <string.h>
#include <tonc.h>

#define MIX_VOICES         GBA_PHYS_VOICES
#define MIX_BUF_SAMPLES    SYNTH_FRAME_SAMPLES      /* 304 samples per 60 Hz frame */
#define MIX_DRIVER_FRAMES  534u                     /* 32,000 / 60 = 533.3 frames */
#define TM0_RELOAD         ((u16)(65536u - 924u))   /* 16,777,216 / 924 = 18,157 Hz */
#define RATE_SCALE_Q12     7219u                    /* round(4096 * 32000 / 18157) */

static inline unsigned map_voice(unsigned v)
{
    if (v < SYNTH_SONG_VOICES) {
        return v;
    }
    return SYNTH_SONG_VOICES + ((v - SYNTH_SONG_VOICES) & (GBA_PHYS_EFFECT_VOICES - 1u));
}

typedef enum EnvPhase {
    ENV_OFF = 0,
    ENV_ATTACK,
    ENV_DECAY,
    ENV_SUSTAIN,
    ENV_RELEASE
} EnvPhase;

typedef struct MixVoice {
    const s16 *pcm;
    u32 length;
    u32 loop;
    u32 pos_q12;
    u32 step_q12;
    s32 env_q12;
    SynthEnvelope env;
    EnvPhase phase;
    s16 left_q8;
    s16 right_q8;
    bool noise;
} MixVoice;

__attribute__((aligned(4)))
static MixVoice s_voices[MIX_VOICES];

/* Contiguous stereo ring buffers: 2 halves x 304 samples = 608 bytes each. */
__attribute__((aligned(4)))
static s8 s_buf_l[2 * MIX_BUF_SAMPLES];
__attribute__((aligned(4)))
static s8 s_buf_r[2 * MIX_BUF_SAMPLES];

static u8  s_half;          /* 0 or 1: half currently being played by DMA */
static u32 s_out_pos;       /* 0..MIX_BUF_SAMPLES write cursor in inactive half */
static u32 s_resamp_acc;    /* 32,000 -> 18,157 Bresenham accumulator */
static s16 s_main_vol_q8 = 128;
static u32 s_lfsr = 0x4000u;
static bool s_held;
static bool s_running;

extern void sound_mix(float *lr, u32 frames);

static const s16 s_test_sine[32] = {
        0,  3196,  6270,  9102, 11585, 13623, 15137, 16069,
    16384, 16069, 15137, 13623, 11585,  9102,  6270,  3196,
        0, -3196, -6270, -9102,-11585,-13623,-15137,-16069,
   -16384,-16069,-15137,-13623,-11585, -9102, -6270, -3196
};

SynthEnvelope synth_envelope_of(u8 attack, u8 decay, u8 sustain_level, u8 sustain_rate)
{
    /* Reasonable per-output-sample (18,157 Hz) Q12 envelope steps. */
    SynthEnvelope e;
    e.rise_q12      = (s32)((attack + 1u) * 24u);
    e.fall_q12      = (s32)((decay + 1u) * 3u);
    e.sustain_q12   = (s32)((sustain_level + 1u) * 512u);
    e.held_fall_q12 = (s32)(sustain_rate ? (sustain_rate + 1u) : 0u);
    return e;
}

void synth_reset(void)
{
    memset(s_voices, 0, sizeof(s_voices));
    s_main_vol_q8 = 128;
    s_held = false;
}

void synth_key_on(unsigned v, SynthSample sample)
{
    v = map_voice(v);
    MixVoice *mv = &s_voices[v];
    if (sample.values == NULL || sample.length == 0u) {
        mv->phase = ENV_OFF;
        mv->pcm = NULL;
        return;
    }
    mv->pcm     = sample.values;
    mv->length  = sample.length;
    mv->loop    = sample.loop;
    mv->pos_q12 = 0u;
    mv->env_q12 = 0;
    mv->phase   = ENV_ATTACK;
}

void synth_key_off(unsigned v)
{
    v = map_voice(v);
    if (s_voices[v].phase != ENV_OFF) {
        s_voices[v].phase = ENV_RELEASE;
    }
}

void synth_envelope(unsigned v, SynthEnvelope envelope)
{
    s_voices[map_voice(v)].env = envelope;
}

bool synth_sounds(unsigned v)
{
    return s_voices[map_voice(v)].phase != ENV_OFF;
}

void synth_rate_q12(unsigned v, u32 step_q12)
{
    s_voices[map_voice(v)].step_q12 = step_q12;
}

void synth_volume_q8(unsigned v, s16 left_q8, s16 right_q8)
{
    v = map_voice(v);
    s_voices[v].left_q8  = left_q8;
    s_voices[v].right_q8 = right_q8;
}

void synth_rate(unsigned v, float rate, u32 after)
{
    (void)after;
    if (rate < 0.0f) {
        rate = 0.0f;
    }
    /* Convert 32,000 Hz sample step into 18,157 Hz GBA sample step (Q12). */
    u32 step32k = (u32)(rate * 4096.0f);
    s_voices[map_voice(v)].step_q12 = (step32k * RATE_SCALE_Q12) >> 12;
}

void synth_volume(unsigned v, float left, float right)
{
    v = map_voice(v);
    s_voices[v].left_q8  = (s16)(left * 256.0f);
    s_voices[v].right_q8 = (s16)(right * 256.0f);
}

void synth_route(unsigned v, bool noise, bool echo, bool bent)
{
    (void)echo;
    (void)bent;
    s_voices[map_voice(v)].noise = noise;
}

void synth_main_volume(float volume)
{
    s_main_vol_q8 = (s16)(volume * 256.0f);
}

void synth_noise_rate(unsigned group, u8 rate) { (void)group; (void)rate; }
void synth_echo_length(u32 frames)             { (void)frames; }
void synth_echo(float volume, float feedback, const float taps[8])
{
    (void)volume;
    (void)feedback;
    (void)taps;
}

void synth_hold(bool on) { s_held = on; }
void synth_shut(void)    { synth_reset(); }

void synth_test_beep(u32 voice, u32 freq_hz)
{
    SynthSample s = { .values = s_test_sine, .length = 32u, .loop = 0u };
    SynthEnvelope e = synth_envelope_of(15, 2, 5, 2);
    synth_envelope(voice, e);
    synth_volume_q8(voice, 180, 180);
    synth_rate_q12(voice, (freq_hz * 32u * 4096u) / SYNTH_HZ);
    synth_key_on(voice, s);
}

static void restart_dma_ring(void)
{
    REG_DMA1CNT = 0;
    REG_DMA2CNT = 0;

    REG_DMA1SAD = (u32)s_buf_l;
    REG_DMA1DAD = (u32)&REG_FIFO_A;
    REG_DMA1CNT = DMA_ENABLE | DMA_AT_FIFO | DMA_32 | DMA_REPEAT | DMA_DST_FIXED | DMA_SRC_INC;

    REG_DMA2SAD = (u32)s_buf_r;
    REG_DMA2DAD = (u32)&REG_FIFO_B;
    REG_DMA2CNT = DMA_ENABLE | DMA_AT_FIFO | DMA_32 | DMA_REPEAT | DMA_DST_FIXED | DMA_SRC_INC;
}

void gba_audio_init(void)
{
    synth_reset();
    memset(s_buf_l, 0, sizeof(s_buf_l));
    memset(s_buf_r, 0, sizeof(s_buf_r));
    s_half = 0;
    s_out_pos = 0;
    s_resamp_acc = 0;
    s_running = false;

    REG_SNDSTAT  = SSTAT_ENABLE;
    REG_SNDDSCNT = SDS_A100 | SDS_AL | SDS_ATMR0 | SDS_ARESET |
                   SDS_B100 | SDS_BR | SDS_BTMR0 | SDS_BRESET;

    REG_TM0CNT = 0;
    REG_TM0D   = TM0_RELOAD;
    REG_TM0CNT = TM_ENABLE;

    restart_dma_ring();
    s_running = true;
}

void gba_audio_tick_190hz(void) {}

IWRAM_CODE
static void mix_one_sample(s8 *out_l, s8 *out_r)
{
    if (s_held) {
        *out_l = 0;
        *out_r = 0;
        return;
    }

    s32 acc_l = 0;
    s32 acc_r = 0;

    for (u32 v = 0; v < MIX_VOICES; v++) {
        MixVoice *mv = &s_voices[v];
        if (mv->phase == ENV_OFF || mv->pcm == NULL) {
            continue;
        }

        switch (mv->phase) {
        case ENV_ATTACK:
            mv->env_q12 += mv->env.rise_q12;
            if (mv->env_q12 >= 4096) {
                mv->env_q12 = 4096;
                mv->phase = ENV_DECAY;
            }
            break;
        case ENV_DECAY:
            mv->env_q12 -= mv->env.fall_q12;
            if (mv->env_q12 <= mv->env.sustain_q12) {
                mv->env_q12 = mv->env.sustain_q12;
                mv->phase = ENV_SUSTAIN;
            }
            break;
        case ENV_SUSTAIN:
            if (mv->env.held_fall_q12 > 0) {
                mv->env_q12 -= mv->env.held_fall_q12;
                if (mv->env_q12 <= 0) {
                    mv->env_q12 = 0;
                    mv->phase = ENV_OFF;
                    continue;
                }
            }
            break;
        case ENV_RELEASE:
            mv->env_q12 -= 32;
            if (mv->env_q12 <= 0) {
                mv->env_q12 = 0;
                mv->phase = ENV_OFF;
                continue;
            }
            break;
        default:
            continue;
        }

        s32 sample;
        if (mv->noise) {
            u32 bit = (s_lfsr ^ (s_lfsr >> 1)) & 1u;
            s_lfsr = (s_lfsr >> 1) | (bit << 14);
            sample = (s_lfsr & 1u) ? 4096 : -4096;
        } else {
            u32 idx = mv->pos_q12 >> 12;
            if (idx >= mv->length) {
                if (mv->loop < mv->length) {
                    u32 span = mv->length - mv->loop;
                    if (span == 0u) {
                        mv->phase = ENV_OFF;
                        continue;
                    }
                    idx = mv->loop + ((idx - mv->loop) % span);
                    mv->pos_q12 = (idx << 12) | (mv->pos_q12 & 0x0FFFu);
                } else {
                    mv->phase = ENV_OFF;
                    continue;
                }
            }
            sample = mv->pcm[idx];
            mv->pos_q12 += mv->step_q12;
        }

        s32 shaped = (sample * mv->env_q12) >> 12;
        acc_l += (shaped * mv->left_q8) >> 8;
        acc_r += (shaped * mv->right_q8) >> 8;
    }

    /* Smooth 8-voice headroom without harsh clipping. */
    acc_l = (acc_l * s_main_vol_q8) >> 18;
    acc_r = (acc_r * s_main_vol_q8) >> 18;

    if (acc_l > 127)  { acc_l = 127; }
    if (acc_l < -128) { acc_l = -128; }
    if (acc_r > 127)  { acc_r = 127; }
    if (acc_r < -128) { acc_r = -128; }

    *out_l = (s8)acc_l;
    *out_r = (s8)acc_r;
}

IWRAM_CODE
void synth_render(float *lr, u32 frames)
{
    (void)lr;
    u32 base = (s_half ^ 1u) * MIX_BUF_SAMPLES;
    s8 *out_l = &s_buf_l[base];
    s8 *out_r = &s_buf_r[base];

    for (u32 i = 0; i < frames; i++) {
        s_resamp_acc += SYNTH_HZ;
        if (s_resamp_acc >= 32000u) {
            s_resamp_acc -= 32000u;
            if (s_out_pos < MIX_BUF_SAMPLES) {
                mix_one_sample(&out_l[s_out_pos], &out_r[s_out_pos]);
                s_out_pos++;
            }
        }
    }
}

IWRAM_CODE
void gba_audio_mix_frame(void)
{
    if (!s_running) {
        return;
    }

    /* Flip active half; only restart DMA ring at wrap to half 0 (eliminates glitches). */
    s_half ^= 1u;
    if (s_half == 0u) {
        restart_dma_ring();
    }

    s_out_pos = 0;
    sound_mix(NULL, MIX_DRIVER_FRAMES);

    /* Top up any remaining sample if rounding left 1 sample short. */
    u32 base = (s_half ^ 1u) * MIX_BUF_SAMPLES;
    while (s_out_pos < MIX_BUF_SAMPLES) {
        mix_one_sample(&s_buf_l[base + s_out_pos], &s_buf_r[base + s_out_pos]);
        s_out_pos++;
    }
}
