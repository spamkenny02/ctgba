/*
 * gba_music.c: Refined, 100% integer, 8-track Chrono Trigger music engine for GBA.
 *
 * Upgrades:
 *   - Linear interpolation between pcm[i] and pcm[i+1] (clean highs at 18,157 Hz)
 *   - Exact 5.25 ms step timing (18,157 * 0.00525 = 95.324 samples/step via accumulator)
 *   - Fixed-point fades for volume, pan, and tempo
 *   - Pitch slides, vibrato, slur, envelope overrides (ADSR), and JUMP_ON_PASS
 *   - Soft saturation limiting so 8-voice chords stay clean and warm
 */
#include "gba_platform.h"
#include "data/sound_tables.h"
#include "sound_counts.h"
#include <string.h>
#include <tonc.h>

#define MUSIC_BUF_SAMPLES  304u                     /* exact 280,896 / 924 */
#define MUSIC_TM0_RELOAD   ((u16)(65536u - 924u))   /* 18,157 Hz */
#define RATE_32K_TO_18K    7219u                    /* round(4096 * 32000 / 18157) */
#define STEP_PERIOD_M      95324u                   /* 95.324 samples * 1000 */
#define TRACK_LOOP_STACK   4u

typedef struct MusicLoop {
    u32 start;
    u8  passes_left;
    u8  pass;
} MusicLoop;

typedef struct IntFade {
    s32 level;      /* Q8 */
    s32 step;       /* Q8 per music tick */
    u8  ticks_left;
} IntFade;

typedef struct MusicTrack {
    u32 event_idx;
    u16 ticks_left;
    u8  active;
    u8  percussion;
    u8  slur;
    u8  instrument;
    IntFade volume;
    IntFade pan;
    u8  expression;
    u8  octave;
    s8  transpose;
    s8  detune;
    u8  note;
    u8  fixed_length;
    u8  loop_depth;
    MusicLoop loops[TRACK_LOOP_STACK];

    /* Pitch slide & vibrato */
    s32 slide_step_q8;
    u8  slide_ticks;
    s32 base_pitch_q8;
    u8  vib_delay, vib_delay_left;
    u8  vib_rate, vib_timer;
    u8  vib_depth;
    s16 vib_phase;
    s16 vib_offset;

    /* Synth voice state (all integer, Q12 phase & envelope) */
    const s16 *pcm;
    u32 len_samples;
    u32 loop_sample;
    u32 len_q12;
    u32 span_q12;
    u32 pos_q12;
    u32 step_q12;
    s32 env_q12;
    u8  env_phase;      /* 0=off, 1=attack, 2=decay, 3=sustain, 4=release */
    u16 tuning;
    u8  atk, dcy, sl, sr;
    u8  inst_atk, inst_dcy, inst_sl, inst_sr;
    u8  env_override;
    s16 gain_l;         /* Q8 */
    s16 gain_r;         /* Q8 */
} MusicTrack;

static MusicTrack s_tracks[SONG_TRACKS];
static u8  s_song_id;
static volatile u8 s_song_mark;

u8 gba_music_song_mark(void) { return s_song_mark; }
static u8  s_song_vol = 200;
static IntFade s_tempo;
static u8  s_tempo_acc;
static u8  s_master_vol = 127;
static volatile bool s_paused;
static volatile bool s_playing;
static u32 s_tick_acc;

/* Dedicated integer 9th SFX channel mixed inside IWRAM (zero extra DMA overhead). */
typedef struct GbaSfx {
    u32 phase_q16;
    u32 step_q16;
    s32 sweep_q16;
    u16 frames_left;
    u8  vol;
    u8  kind;   /* 0=square, 1=triangle, 2=noise */
} GbaSfx;
static GbaSfx s_sfx;
static u32 s_sfx_lfsr = 0x55AAu;

void gba_sfx_play(u8 sfx_id)
{
    /* 1=cursor, 2=confirm, 3=hit, 4=heal, 5=magic/cyclone, 6=victory */
    u16 ime = REG_IME;
    REG_IME = 0;
    switch (sfx_id) {
    case 1: s_sfx = (GbaSfx){ 0, 2600,   40,  700, 75, 0 }; break; /* crisp click */
    case 2: s_sfx = (GbaSfx){ 0, 3200,  180, 1400, 80, 0 }; break; /* confirm chime */
    case 3: s_sfx = (GbaSfx){ 0, 1800, -120, 1800, 95, 2 }; break; /* sword hit */
    case 4: s_sfx = (GbaSfx){ 0, 2400,   90, 2600, 85, 1 }; break; /* heal sparkle */
    case 5: s_sfx = (GbaSfx){ 0, 1400,   60, 3600, 90, 2 }; break; /* cyclone / fire */
    case 6: s_sfx = (GbaSfx){ 0, 2800,  140, 4000, 90, 0 }; break; /* victory chime */
    default: break;
    }
    REG_IME = ime;
}

/* Contiguous stereo double-buffer in IWRAM: 2 halves x 304 samples = 608 B each. */
__attribute__((aligned(4)))
static s8 s_buf_l[2 * MUSIC_BUF_SAMPLES];
__attribute__((aligned(4)))
static s8 s_buf_r[2 * MUSIC_BUF_SAMPLES];
static u8 s_half;
static volatile bool s_primed;
static void mix_scanline(void);

static void fade_set(IntFade *f, s32 value)
{
    f->level = value << 8;
    f->step = 0;
    f->ticks_left = 0;
}

static void fade_start(IntFade *f, s32 target, u8 ticks)
{
    if (ticks == 0u) {
        fade_set(f, target);
        return;
    }
    f->step = ((target << 8) - f->level) / (s32)ticks;
    f->ticks_left = ticks;
}

static bool fade_tick(IntFade *f)
{
    if (f->ticks_left == 0u) {
        return false;
    }
    f->level += f->step;
    f->ticks_left--;
    return true;
}

static inline s32 fade_val(const IntFade *f)
{
    return f->level >> 8;
}

static const SoundInstrument *resolve_instrument(u8 inst_id)
{
    if (inst_id < FIXED_INSTRUMENTS) {
        return &sound_instruments[inst_id];
    }
    if (inst_id == INSTRUMENT_PULSE) {
        return &sound_instruments[FIXED_INSTRUMENTS];
    }
    if (inst_id >= INSTRUMENT_OF_SONG && inst_id < INSTRUMENT_OF_SONG + SONG_SAMPLES) {
        u8 slot = sound_songs[s_song_id].samples[inst_id - INSTRUMENT_OF_SONG];
        if (slot == 0u || (u32)(FIXED_INSTRUMENTS + slot) >= SOUND_INSTRUMENTS) {
            return NULL;
        }
        return &sound_instruments[FIXED_INSTRUMENTS + slot];
    }
    return NULL;
}

static void update_track_gains(MusicTrack *t)
{
    s32 v = fade_val(&t->volume);
    if (v < 0)   { v = 0; }
    if (v > 127) { v = 127; }

    s32 vol = (v * (s32)t->expression) >> 8;
    vol = (vol * (s32)s_song_vol) >> 8;
    vol = (vol * (s32)s_master_vol) >> 7;

    s32 right = fade_val(&t->pan);
    if (right < 0)   { right = 0; }
    if (right > 255) { right = 255; }
    s32 left = 255 - right;

    t->gain_l = (s16)((vol * left) >> 8);
    t->gain_r = (s16)((vol * right) >> 8);
}

static u32 pitch_to_step_q12(s32 pitch)
{
    if (pitch <= 0) {
        return 0u;
    }
    if (pitch > 16383) {
        pitch = 16383;
    }
    return ((u32)pitch * RATE_32K_TO_18K) >> 12;
}

static s32 compute_base_pitch(const MusicTrack *t, u8 note)
{
    int semitone = (int)note + (int)t->transpose;
    if (semitone < 0)  { semitone = 0; }
    if (semitone > 95) { semitone = 95; }

    int base   = (int)note_pitches[semitone % SEMITONES];
    int octave = semitone / SEMITONES;
    int coarse = (((int)t->tuning >> 8) + (int)t->detune) & 0xFF;
    int fine   = (int)(t->tuning & 0xFF);
    int pitch  = (coarse * base) >> 8;
    pitch += ((pitch >> 8) * fine) >> 8;
    if (coarse < 0x80) {
        pitch += base;
    }
    if (octave > 4) {
        pitch <<= (octave - 4);
    } else if (octave < 4) {
        pitch >>= (4 - octave);
    }
    return pitch;
}

static void update_track_pitch(MusicTrack *t)
{
    s32 p = (t->base_pitch_q8 >> 8) + t->vib_offset;
    t->step_q12 = pitch_to_step_q12(p);
}

static void key_on_track(MusicTrack *t)
{
    const SoundInstrument *inst = resolve_instrument(t->instrument);
    if (inst == NULL || inst->length == 0u) {
        t->env_phase = 0;
        t->pcm = NULL;
        return;
    }
    t->pcm         = sound_sample_values + inst->start;
    t->len_samples = inst->length;
    t->loop_sample = inst->loop;
    t->len_q12     = inst->length << 12;
    t->span_q12    = (inst->loop < inst->length) ? ((inst->length - inst->loop) << 12) : 0u;
    t->tuning      = inst->tuning;
    t->inst_atk    = inst->attack;
    t->inst_dcy    = inst->decay;
    t->inst_sl     = inst->sustain_level;
    t->inst_sr     = inst->sustain_rate;
    if (!t->env_override) {
        t->atk = t->inst_atk;
        t->dcy = t->inst_dcy;
        t->sl  = t->inst_sl;
        t->sr  = t->inst_sr;
    }
    t->base_pitch_q8 = compute_base_pitch(t, t->note) << 8;
    t->vib_delay_left = t->vib_delay;
    t->vib_offset = 0;
    update_track_pitch(t);

    if (!t->slur || t->env_phase == 0) {
        t->pos_q12 = 0u;
        t->env_q12 = 0;
        t->env_phase = 1;
    }
    update_track_gains(t);
}

static void step_track_modulation(MusicTrack *t)
{
    bool vol_dirty = fade_tick(&t->volume) | fade_tick(&t->pan);
    if (vol_dirty) {
        update_track_gains(t);
    }

    bool pitch_dirty = false;
    if (t->slide_ticks > 0u) {
        t->base_pitch_q8 += t->slide_step_q8;
        t->slide_ticks--;
        pitch_dirty = true;
    }

    if (t->vib_depth > 0u && t->vib_rate > 0u && t->env_phase != 0u) {
        if (t->vib_delay_left > 0u) {
            t->vib_delay_left--;
        } else {
            /* Triangle LFO modulation scaled by depth */
            t->vib_timer++;
            if (t->vib_timer >= t->vib_rate) {
                t->vib_timer = 0;
                t->vib_phase = (s16)((t->vib_phase + 1) & 3);
            }
            s32 sign = (t->vib_phase == 1) ? 1 : (t->vib_phase == 3) ? -1 : 0;
            s32 range = ((t->base_pitch_q8 >> 8) * (s32)t->vib_depth) >> 10;
            t->vib_offset = (s16)(sign * range);
            pitch_dirty = true;
        }
    }

    if (pitch_dirty) {
        update_track_pitch(t);
    }
}

/* Keep the event interpreter in ROM. Inlining it into the IWRAM mixer costs
 * over 1 KiB of stack headroom without helping the hot sample loop. */
__attribute__((noinline))
static void advance_track(MusicTrack *t)
{
    if (!t->active) {
        return;
    }
    step_track_modulation(t);

    if (t->ticks_left > 0u) {
        t->ticks_left--;
        if (t->ticks_left > 0u) {
            return;
        }
    }

    for (u32 guard = 0; guard < 64u; guard++) {
        if (t->event_idx == NO_TRACK) {
            t->active = 0;
            t->env_phase = 0;
            return;
        }
        const SoundEvent *e = &sound_events[t->event_idx++];
        switch ((SoundEventKind)e->kind) {
        case EVENT_NOTE: {
            u8 dur = t->fixed_length ? t->fixed_length : e->ticks;
            t->fixed_length = 0;
            if (t->percussion) {
                u8 d = e->value;
                if (d < SONG_DRUMS) {
                    const SoundDrum *drum = &sound_songs[s_song_id].drums[d];
                    t->instrument = drum->instrument;
                    t->note = drum->note;
                    if (drum->placed) {
                        fade_set(&t->pan, drum->pan);
                    }
                }
            } else {
                t->note = (u8)(t->octave + e->value);
            }
            key_on_track(t);
            t->ticks_left = dur ? dur : 1u;
            return;
        }
        case EVENT_TIE: {
            u8 dur = t->fixed_length ? t->fixed_length : e->ticks;
            t->fixed_length = 0;
            t->ticks_left = dur ? dur : 1u;
            return;
        }
        case EVENT_REST: {
            u8 dur = t->fixed_length ? t->fixed_length : e->ticks;
            t->fixed_length = 0;
            if (t->env_phase != 0) {
                t->env_phase = 4;
            }
            t->ticks_left = dur ? dur : 1u;
            return;
        }
        case EVENT_END:
            t->active = 0;
            if (t->env_phase != 0) {
                t->env_phase = 4;
            }
            return;
        case EVENT_VOLUME:
            fade_set(&t->volume, e->value);
            update_track_gains(t);
            break;
        case EVENT_VOLUME_FADE:
            fade_start(&t->volume, e->value, e->ticks);
            update_track_gains(t);
            break;
        case EVENT_EXPRESSION:
            t->expression = e->value;
            update_track_gains(t);
            break;
        case EVENT_PAN:
            fade_set(&t->pan, e->value);
            update_track_gains(t);
            break;
        case EVENT_PAN_FADE:
            fade_start(&t->pan, e->value, e->ticks);
            update_track_gains(t);
            break;
        case EVENT_SLIDE:
            if (e->ticks > 0u) {
                u8 target_note = (u8)(t->note + (s8)e->value);
                s32 target_p = compute_base_pitch(t, target_note) << 8;
                t->slide_step_q8 = (target_p - t->base_pitch_q8) / (s32)e->ticks;
                t->slide_ticks = e->ticks;
            }
            break;
        case EVENT_VIBRATO:
            t->vib_delay = e->ticks;
            t->vib_rate = e->rate ? e->rate : 4u;
            t->vib_depth = e->value;
            t->vib_timer = 0;
            t->vib_phase = 0;
            break;
        case EVENT_VIBRATO_OFF:
            t->vib_depth = 0;
            t->vib_offset = 0;
            update_track_pitch(t);
            break;
        case EVENT_ATTACK:
            t->atk = e->value & 0x0Fu;
            t->env_override = 1;
            break;
        case EVENT_DECAY:
            t->dcy = e->value & 0x07u;
            t->env_override = 1;
            break;
        case EVENT_SUSTAIN_LEVEL:
            t->sl = e->value & 0x07u;
            t->env_override = 1;
            break;
        case EVENT_SUSTAIN_RATE:
            t->sr = e->value & 0x1Fu;
            t->env_override = 1;
            break;
        case EVENT_ENVELOPE_RESET:
            t->env_override = 0;
            t->atk = t->inst_atk;
            t->dcy = t->inst_dcy;
            t->sl  = t->inst_sl;
            t->sr  = t->inst_sr;
            break;
        case EVENT_SLUR_ON:
            t->slur = 1;
            break;
        case EVENT_SLUR_OFF:
            t->slur = 0;
            break;
        case EVENT_OCTAVE:
            t->octave = e->value;
            break;
        case EVENT_OCTAVE_STEP:
            t->octave = (u8)(t->octave + (s8)e->value);
            break;
        case EVENT_TRANSPOSE:
            t->transpose = (s8)e->value;
            break;
        case EVENT_TRANSPOSE_STEP:
            t->transpose = (s8)(t->transpose + (s8)e->value);
            break;
        case EVENT_DETUNE:
            t->detune = (s8)e->value;
            break;
        case EVENT_INSTRUMENT:
            t->instrument = e->value;
            t->env_override = 0;
            break;
        case EVENT_LENGTH:
            t->fixed_length = e->ticks;
            break;
        case EVENT_PERCUSSION:
            t->percussion = e->value;
            break;
        case EVENT_TEMPO:
            fade_set(&s_tempo, e->value ? e->value : 1);
            break;
        case EVENT_MARK:
            s_song_mark = e->value;
            break;
        case EVENT_TEMPO_FADE:
            fade_start(&s_tempo, e->value ? e->value : 1, e->ticks);
            break;
        case EVENT_SONG_VOLUME:
            s_song_vol = e->value;
            for (u32 i = 0; i < SONG_TRACKS; i++) {
                update_track_gains(&s_tracks[i]);
            }
            break;
        case EVENT_LOOP_START:
            if (t->loop_depth < TRACK_LOOP_STACK) {
                t->loops[t->loop_depth].start = t->event_idx;
                t->loops[t->loop_depth].passes_left = e->value;
                t->loops[t->loop_depth].pass = 1;
                t->loop_depth++;
            }
            break;
        case EVENT_LOOP_END:
            if (t->loop_depth > 0u) {
                MusicLoop *lp = &t->loops[t->loop_depth - 1u];
                lp->pass++;
                if (lp->passes_left == 0u) {
                    t->event_idx = lp->start;
                } else if (--lp->passes_left > 0u) {
                    t->event_idx = lp->start;
                } else {
                    t->loop_depth--;
                }
            }
            break;
        case EVENT_JUMP_ON_PASS:
            if (t->loop_depth > 0u && t->loops[t->loop_depth - 1u].pass == e->value) {
                t->event_idx = e->target;
            }
            break;
        case EVENT_JUMP:
            t->event_idx = e->target;
            break;
        default:
            break;
        }
    }
}

static void play_page(unsigned offset)
{
    REG_DMA1CNT = 0;
    REG_DMA2CNT = 0;

    REG_DMA1SAD = (u32)(s_buf_l + offset);
    REG_DMA1DAD = (u32)&REG_FIFO_A;
    REG_DMA1CNT = DMA_ENABLE | DMA_AT_FIFO | DMA_32 | DMA_REPEAT | DMA_DST_FIXED | DMA_SRC_INC;

    REG_DMA2SAD = (u32)(s_buf_r + offset);
    REG_DMA2DAD = (u32)&REG_FIFO_B;
    REG_DMA2CNT = DMA_ENABLE | DMA_AT_FIFO | DMA_32 | DMA_REPEAT | DMA_DST_FIXED | DMA_SRC_INC;
}

void gba_music_init(void)
{
    REG_TM0CNT = 0;
    REG_DMA1CNT = REG_DMA2CNT = 0;
    s_primed = false;
    memset(s_tracks, 0, sizeof(s_tracks));
    memset(s_buf_l, 0, sizeof(s_buf_l));
    memset(s_buf_r, 0, sizeof(s_buf_r));
    s_half = 0;
    s_tick_acc = 0;
    s_paused = false;
    s_playing = false;
    fade_set(&s_tempo, 94);

    REG_SNDSTAT  = SSTAT_ENABLE;
    REG_SNDDSCNT = SDS_A100 | SDS_AL | SDS_ATMR0 | SDS_ARESET |
                   SDS_B100 | SDS_BR | SDS_BTMR0 | SDS_BRESET;

    REG_TM0CNT = 0;
    REG_TM0D   = MUSIC_TM0_RELOAD;
    irq_add(II_VBLANK, gba_music_vblank);
    REG_DISPSTAT &= ~DSTAT_VCT_MASK;
    irq_add(II_VCOUNT, mix_scanline);
}

void gba_music_play(u8 song_id)
{
    if (song_id >= sound_song_count) {
        return;
    }
    s_playing = false;
    __asm__ volatile("" ::: "memory");
    memset(s_tracks, 0, sizeof(s_tracks));
    s_song_id   = song_id;
    s_song_mark = 0u;
    s_song_vol  = sound_songs[song_id].volume ? sound_songs[song_id].volume : 200u;
    fade_set(&s_tempo, 94);
    s_tempo_acc = 0u;
    s_tick_acc  = 0u;
    s_paused    = false;

    for (u32 i = 0; i < SONG_TRACKS; i++) {
        u32 start = sound_songs[song_id].tracks[0][i];
        MusicTrack *t = &s_tracks[i];
        t->event_idx  = start;
        t->active     = (start != NO_TRACK && start != 0u) ? 1u : 0u;
        fade_set(&t->volume, 100);
        fade_set(&t->pan, 128);
        t->expression = 200u;
        t->octave     = 48u;
        update_track_gains(t);
    }
    __asm__ volatile("" ::: "memory");
    s_playing = true;
}

void gba_music_pause(bool pause)
{
    s_paused = pause;
}

static inline s32 soft_limit(s32 x)
{
    /* Leave headroom for several voices peaking together. */
    if (x > 88) { x = 88 + ((x - 88) >> 3); }
    if (x < -88) { x = -88 - ((-88 - x) >> 3); }
    if (x > 127) {
        return 127;
    }
    if (x < -128) {
        return -128;
    }
    return x;
}


/* Mix between sequencer ticks in small IWRAM chunks. This keeps the original
 * tick boundaries, sample arithmetic and stereo sums, with only 256 bytes
 * of scratch and fewer track-state loads than the sample/voice nested loop. */
enum { MUSIC_CHUNK_SAMPLES = 32 };
static s32 s_mix_l[MUSIC_CHUNK_SAMPLES], s_mix_r[MUSIC_CHUNK_SAMPLES];

IWRAM_CODE __attribute__((target("arm"), noinline))
static void mix_voice(MusicTrack *t, u32 count)
{
    if (!t->env_phase || !t->pcm) { return; }
    u32 pos = t->pos_q12, step = t->step_q12, length = t->len_q12, span = t->span_q12;
    u32 samples = t->len_samples, loop = t->loop_sample;
    const s16 *pcm = t->pcm;
    s32 env = t->env_q12;
    unsigned phase = t->env_phase;
    s32 gain_l = t->gain_l, gain_r = t->gain_r;
    s32 attack = (t->atk + 1u) * 32u, decay = (t->dcy + 1u) * 3u;
    s32 sustain = (t->sl + 1u) * 512u, release = t->sr;
    /* Skip per-sample state/bounds dispatch only when neither can change
     * anywhere in this chunk. The fallback handles every crossing. */
    s32 delta = 0;
    bool linear = false;
    switch (phase) {
    case 1: delta = attack; linear = env + delta * (s32)count < 4096; break;
    case 2: delta = -decay; linear = env + delta * (s32)count > sustain; break;
    case 3: delta = -release; linear = env + delta * (s32)count > 0; break;
    case 4: delta = -44; linear = env + delta * (s32)count > 0; break;
    }
    if (linear && pos < length && length - pos > 4096 && step * count <= length - pos - 4096) {
        for (u32 n = 0; n < count; n++) {
            env += delta;
            u32 idx = pos >> 12;
            s32 s0 = pcm[idx], s1 = pcm[idx + 1];
            s32 sample = s0 + (((s1 - s0) * (s32)(pos & 4095)) >> 12);
            pos += step;
            s32 shaped = (sample * env) >> 12;
            s_mix_l[n] += (shaped * gain_l) >> 8;
            s_mix_r[n] += (shaped * gain_r) >> 8;
        }
    } else {
        for (u32 n = 0; n < count; n++) {
            switch (phase) {
            case 1:
                env += attack;
                if (env >= 4096) { env = 4096; phase = 2; }
                break;
            case 2:
                env -= decay;
                if (env <= sustain) { env = sustain; phase = 3; }
                break;
            case 3:
                if (release) {
                    env -= release;
                    if (env <= 0) { env = 0; phase = 0; }
                }
                break;
            case 4:
                env -= 44;
                if (env <= 0) { env = 0; phase = 0; }
                break;
            default: phase = 0; break;
            }
            if (!phase) { break; }
            if (pos >= length) {
                if (span) { do { pos -= span; } while (pos >= length); }
                else { phase = 0; break; }
            }
            u32 idx = pos >> 12, next = idx + 1;
            if (next >= samples) { next = loop < samples ? loop : idx; }
            s32 s0 = pcm[idx], s1 = pcm[next];
            s32 sample = s0 + (((s1 - s0) * (s32)(pos & 4095)) >> 12);
            pos += step;
            s32 shaped = (sample * env) >> 12;
            s_mix_l[n] += (shaped * gain_l) >> 8;
            s_mix_r[n] += (shaped * gain_r) >> 8;
        }
    }
    t->pos_q12 = pos; t->env_q12 = env; t->env_phase = (u8)phase;
}

IWRAM_CODE
void gba_music_mix_frame(void)
{
    s_half ^= 1u;
    s8 *out_l = &s_buf_l[(s_half ^ 1u) * MUSIC_BUF_SAMPLES];
    s8 *out_r = &s_buf_r[(s_half ^ 1u) * MUSIC_BUF_SAMPLES];
    if (!s_playing || s_paused) {
        memset(out_l, 0, MUSIC_BUF_SAMPLES);
        memset(out_r, 0, MUSIC_BUF_SAMPLES);
        return;
    }
    u32 offset = 0;
    while (offset < MUSIC_BUF_SAMPLES) {
        if (!s_tick_acc) {
            s_tick_acc += STEP_PERIOD_M;
            fade_tick(&s_tempo);
            s32 tempo = fade_val(&s_tempo);
            if (tempo < 1) { tempo = 1; }
            if (tempo > 255) { tempo = 255; }
            u16 sum = (u16)s_tempo_acc + (u16)tempo;
            s_tempo_acc = (u8)sum;
            if (sum > 255) {
                for (u32 i = 0; i < SONG_TRACKS; i++) {
                    if (s_tracks[i].active) { advance_track(&s_tracks[i]); }
                }
            }
        }
        /* Preserve the legacy tick clock exactly, including its rounding. */
        u32 count = (s_tick_acc + 999u) / 1000u;
        if (count > MUSIC_BUF_SAMPLES - offset) { count = MUSIC_BUF_SAMPLES - offset; }
        if (count > MUSIC_CHUNK_SAMPLES) { count = MUSIC_CHUNK_SAMPLES; }
        memset(s_mix_l, 0, count * sizeof(s32));
        memset(s_mix_r, 0, count * sizeof(s32));
        for (u32 i = 0; i < SONG_TRACKS; i++) { mix_voice(&s_tracks[i], count); }
        for (u32 n = 0; n < count; n++) {
            s32 acc_l = s_mix_l[n], acc_r = s_mix_r[n];
            /* The per-track volume and pan are already applied. Retain
             * quiet notes when reducing the stereo sums to signed bytes. */
            acc_l = (acc_l + 8) >> 4;
            acc_r = (acc_r + 8) >> 4;
            if (s_sfx.frames_left > 0u) {
                s_sfx.frames_left--;
                s_sfx.phase_q16 += s_sfx.step_q16;
                s32 ns = (s32)s_sfx.step_q16 + s_sfx.sweep_q16;
                if (ns > 200) { s_sfx.step_q16 = (u32)ns; }
                s32 w = 0;
                if (s_sfx.kind == 0u) {
                    w = (s_sfx.phase_q16 & 0x8000u) ? 40 : -40;
                } else if (s_sfx.kind == 1u) {
                    s32 p = (s32)((s_sfx.phase_q16 >> 8) & 0xFFu);
                    w = (p < 128 ? p - 64 : 192 - p);
                } else {
                    u32 bit = (s_sfx_lfsr ^ (s_sfx_lfsr >> 1)) & 1u;
                    s_sfx_lfsr = (s_sfx_lfsr >> 1) | (bit << 14);
                    w = (s_sfx_lfsr & 1u) ? 36 : -36;
                }
                s32 sv = (w * (s32)s_sfx.vol) >> 7;
                acc_l += sv;
                acc_r += sv;
            }

            out_l[offset + n] = (s8)soft_limit(acc_l);
            out_r[offset + n] = (s8)soft_limit(acc_r);
        }
        offset += count;
        u32 elapsed = count * 1000u;
        s_tick_acc = s_tick_acc > elapsed ? s_tick_acc - elapsed : 0;
    }
}

/* A hardware frame consumes exactly 304 stereo samples, even if a map
 * update takes several frames. Publish the last completed page before
 * mixing the next. Keep both DMA channels off until the first page exists. */
void gba_music_vblank(void)
{
    if (!s_primed) {
        if (!s_playing) { return; }
        s_primed = true;
        /* Fill the two 32-byte FIFOs before enabling auto-refill. */
        for (unsigned i = 0; i < 8; ++i) {
            REG_FIFO_A = 0;
            REG_FIFO_B = 0;
        }
        play_page(MUSIC_BUF_SAMPLES); /* initial silent page */
        REG_TM0CNT = TM_ENABLE;
    } else {
        play_page((s_half ^ 1u) * MUSIC_BUF_SAMPLES);
    }
}

/* Start work at line zero. Keep VBlank free for OAM, palettes and affine
 * registers. Even during a blocking Field load the mixer runs once per LCD
 * frame. The first call fills page 0 while the FIFO reads silent page 1. */
static void mix_scanline(void)
{
    if (s_primed) { gba_music_mix_frame(); }
}
