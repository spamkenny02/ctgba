/*
 * gba_music.c: Refined, 100% integer, 8-track Chrono Trigger music engine for GBA.
 *
 * Upgrades:
 *   - Linear interpolation between pcm[i] and pcm[i+1] (clean highs at 18,157 Hz)
 *   - Fractional 5.25 ms step timing at the Direct Sound sample rate
 *   - Fixed-point fades for volume, pan, and tempo
 *   - Pitch slides, vibrato, slur, envelope overrides (ADSR), and JUMP_ON_PASS
 *   - Rounded conversion to signed 8-bit Direct Sound samples
 */
#include "gba_platform.h"
#include "data/sound_tables.h"
#include "sound_counts.h"
#include <string.h>
#include <tonc.h>

#define MUSIC_BUF_SAMPLES  304u                     /* exact 280,896 / 924 */
#define MUSIC_TM0_RELOAD   ((u16)(65536u - 924u))   /* 18,157 Hz */
#define RATE_32K_TO_18K    7219u                    /* round(4096 * 32000 / 18157) */
#define STEP_PERIOD_M      95325                    /* round(16777216 / 924 * 5.25) */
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

typedef struct TrackLfo {
    s16 level, step, swing;
    u8 delay, delay_left, rate, timer, shape, growth;
} TrackLfo;

typedef struct MusicTrack {
    u32 event_idx;
    u16 ticks_left;
    u8  active;
    u8  percussion;
    bool echo_send;
    u8  slur;
    bool slurred;
    bool roll;
    u8  instrument;
    IntFade volume;
    IntFade pan;
    s16 pan_loop_level, pan_loop_step;
    u16 pan_loop_period, pan_loop_left;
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
    u16 slide_ticks, pending_slide_ticks;
    s8  pending_slide_way;
    s32 base_pitch_q8;
    TrackLfo vibrato, tremolo;
    u16 vibrato_range;
    s16 vib_offset;

    /* Synth voice state (all integer, Q12 phase & envelope) */
    const s16 *pcm;
    u32 len_samples;
    u32 loop_sample;
    u32 len_q12;
    u32 span_q12;
    u32 pos_q12;
    u32 step_q12;
    s32 env_q20;
    u8  env_phase;      /* 0=off, 1=attack, 2=decay, 3=sustain, 4=release */
    u16 tuning;
    u8  atk, dcy, sl, sr;
    s16 gain_l;         /* Q8 */
    s16 gain_r;         /* Q8 */
} MusicTrack;

static MusicTrack s_tracks[SONG_TRACKS];
static u8  s_song_id;
static u8 s_song_level;
static volatile u8 s_song_mark;

u8 gba_music_song_mark(void) { return s_song_mark; }
void gba_music_set_song_level(u8 level) { s_song_level = level; }
static u8  s_song_vol = 200;
static IntFade s_tempo;
static IntFade s_echo_volume, s_echo_feedback, s_echo_filter[ECHO_TAPS];

/* One signed 16-bit delay line shared by both output channels. */
enum { ECHO_MAX_SAMPLES = 4358 };
static EWRAM_BSS s16 s_echo_line[2][ECHO_MAX_SAMPLES + 4];
static u16 s_echo_length, s_echo_pos;
static bool s_echo_active;
static u8  s_tempo_acc;
static IntFade s_song_mix;
static IntFade s_tempo_ratio, s_pitch_ratio;
static u8 s_mix_steps_left;
enum { SONG_MIX_FADE_STEPS = 7 };
static volatile bool s_paused;
static volatile bool s_playing;
static s32 s_tick_acc;

typedef struct SavedSong {
    MusicTrack tracks[SONG_TRACKS];
    IntFade tempo, echo_volume, echo_feedback, echo_filter[ECHO_TAPS];
    s32 tick_acc;
    u8 id, level, mark, volume, tempo_acc;
    bool echo_active;
} SavedSong;
static EWRAM_BSS SavedSong s_saved_song;
static bool s_saved_song_valid;

void gba_music_keep_song(void)
{
    s_saved_song_valid = false;
    if (!s_playing || s_paused) { return; }
    bool has_tracks = false;
    for (unsigned i = 0; i < SONG_TRACKS; i++) {
        has_tracks |= s_tracks[i].active != 0;
    }
    if (!has_tracks) { return; }
    memcpy(s_saved_song.tracks, s_tracks, sizeof(s_tracks));
    s_saved_song.tempo = s_tempo;
    s_saved_song.echo_volume = s_echo_volume;
    s_saved_song.echo_feedback = s_echo_feedback;
    memcpy(s_saved_song.echo_filter, s_echo_filter, sizeof(s_echo_filter));
    s_saved_song.tick_acc = s_tick_acc;
    s_saved_song.id = s_song_id;
    s_saved_song.level = s_song_level;
    s_saved_song.mark = s_song_mark;
    s_saved_song.volume = s_song_vol;
    s_saved_song.tempo_acc = s_tempo_acc;
    s_saved_song.echo_active = s_echo_active;
    s_saved_song_valid = true;
}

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

/* DMA sources increment even when FIFO requests read ahead of playback.
 * Give each channel one FIFO of zero padding before unrelated IWRAM. */
enum { MUSIC_FIFO_PADDING = 32 };
__attribute__((aligned(4)))
static s8 s_buf_l[2 * MUSIC_BUF_SAMPLES + MUSIC_FIFO_PADDING];
__attribute__((aligned(4)))
static s8 s_buf_r[2 * MUSIC_BUF_SAMPLES + MUSIC_FIFO_PADDING];
static volatile u8 s_half;
static s32 s_quant_error_l, s_quant_error_r;
static volatile bool s_primed;
static void mix_scanline(void);

static void fade_set(IntFade *f, s32 value)
{
    f->level = value * 256;
    f->step = 0;
    f->ticks_left = 0;
}

static void fade_start(IntFade *f, s32 target, u8 ticks)
{
    if (ticks == 0u) {
        fade_set(f, target);
        return;
    }
    s32 difference = target - (f->level >> 8);
    f->step = difference * 256 / (s32)ticks;
    f->ticks_left = difference ? ticks : 0;
}

static bool fade_tick(IntFade *f)
{
    if (f->ticks_left == 0u) {
        return false;
    }
    s32 before = f->level >> 8;
    f->level += f->step;
    f->ticks_left--;
    return (f->level >> 8) != before;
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

/* Seed all four fields as soon as the instrument is selected so that
 * an individual override before the next note cannot inherit stale fields. */
static void select_instrument(MusicTrack *t, u8 number)
{
    t->instrument = number;
    const SoundInstrument *inst = resolve_instrument(number);
    if (!inst) { return; }
    t->tuning = inst->tuning;
    t->atk = inst->attack;
    t->dcy = inst->decay;
    t->sl = inst->sustain_level;
    t->sr = inst->sustain_rate;
}

static void update_track_gains(MusicTrack *t)
{
    s32 v = fade_val(&t->volume);
    if (v < 0)   { v = 0; }
    if (v > 127) { v = 127; }
    v += (2 * (t->tremolo.level >> 8) * v) >> 8;

    s32 vol = (v * fade_val(&s_song_mix)) >> 8;
    vol = (vol * (s32)t->expression) >> 8;
    vol = (vol * (s32)s_song_vol) >> 8;

    s32 right = fade_val(&t->pan) + (t->pan_loop_level >> 8);
    if (right < 0)   { right = 0; }
    if (right > 255) { right = 255; }
    s32 left = 255 - right;

    t->gain_l = (s8)((vol * left) >> 8);
    t->gain_r = (s8)((vol * right) >> 8);
}

static void refresh_song_gains(void)
{
    for (unsigned i = 0; i < SONG_TRACKS; i++) {
        update_track_gains(&s_tracks[i]);
    }
}

void gba_music_fade_song(u8 ticks, u8 volume)
{
    s_song_mix.level = fade_val(&s_song_mix) * 256;
    fade_start(&s_song_mix, volume, ticks);
    if (!ticks) { refresh_song_gains(); }
}

enum { LFO_SHAPE_DOWN = 1, LFO_SHAPE_BOTH = 2 };

static void restart_lfo(TrackLfo *lfo)
{
    lfo->level = 0;
    lfo->delay_left = lfo->delay;
    lfo->timer = lfo->rate;
    lfo->growth = lfo->delay ? 7 : 0;
    s32 swing = lfo->delay ? lfo->step / 4 : lfo->step;
    lfo->swing = (s16)(lfo->shape == LFO_SHAPE_DOWN ? -swing : swing);
}

static void set_lfo(TrackLfo *lfo, const SoundEvent *event)
{
    unsigned steps = event->rate ? event->rate : 256u;
    unsigned quarter = event->value * 64u / steps;
    lfo->delay = event->ticks;
    lfo->rate = event->rate;
    lfo->shape = event->shape;
    lfo->step = event->value ? (s16)(4u * (quarter ? quarter : 1u)) : 0;
    restart_lfo(lfo);
}

static inline __attribute__((always_inline)) bool step_lfo(TrackLfo *lfo)
{
    if (!lfo->step) { return false; }
    if (lfo->delay_left && --lfo->delay_left) { return false; }
    s32 before = lfo->level >> 8;
    lfo->level = (s16)(lfo->level + lfo->swing);
    if (--lfo->timer == 0) {
        lfo->timer = lfo->rate;
        s32 next = -lfo->swing;
        if (lfo->growth) {
            lfo->growth--;
            if (lfo->shape == LFO_SHAPE_BOTH || (next < 0) == (lfo->shape == LFO_SHAPE_DOWN)) {
                next += next < 0 ? -lfo->step / 4 : lfo->step / 4;
            }
        }
        lfo->swing = (s16)next;
    }
    return (lfo->level >> 8) != before;
}

static u32 pitch_to_step_q12(s32 pitch)
{
    /* The DSP pitch register wraps at 14 bits. */
    return (((u32)pitch & 0x3FFFu) * RATE_32K_TO_18K) >> 12;
}

static s32 compute_base_pitch(const MusicTrack *t, u8 note)
{
    int base   = (int)note_pitches[note % SEMITONES];
    int octave = note / SEMITONES;
    int coarse = (((int)t->tuning >> 8) + (int)t->detune) & 0xFF;
    int fine   = (int)(t->tuning & 0xFF);
    int pitch  = (coarse * base) >> 8;
    pitch += ((pitch >> 8) * fine) >> 8;
    if (coarse < 0x80) {
        pitch += base;
    }
    if (octave > 4) {
        pitch = (u16)((u32)pitch << (octave - 4));
    } else if (octave < 4) {
        pitch >>= (4 - octave);
    }
    return pitch;
}

static void update_track_pitch(MusicTrack *t)
{
    s32 p = (u16)((t->base_pitch_q8 >> 8) + t->vib_offset);
    s32 ratio = fade_val(&s_pitch_ratio);
    if (ratio > 0) { p += 2 * ((p * ratio) >> 8); }
    if (ratio < 0) { p = (p * (256 + ratio)) >> 8; }
    t->step_q12 = pitch_to_step_q12(p);
}

static void refresh_song_pitches(void)
{
    for (unsigned i = 0; i < SONG_TRACKS; i++) {
        if (s_tracks[i].active) { update_track_pitch(&s_tracks[i]); }
    }
}

void gba_music_set_ratio(u8 ticks, s8 ratio, bool apply_tempo, bool apply_pitch)
{
    if (apply_tempo) {
        s_tempo_ratio.level = fade_val(&s_tempo_ratio) * 256;
        fade_start(&s_tempo_ratio, ratio, ticks);
    }
    if (apply_pitch) {
        s_pitch_ratio.level = fade_val(&s_pitch_ratio) * 256;
        fade_start(&s_pitch_ratio, ratio, ticks);
        if (!ticks) { refresh_song_pitches(); }
    }
}

__attribute__((noinline))
static void step_global_mix_fades(void)
{
    s_mix_steps_left = SONG_MIX_FADE_STEPS;
    if (fade_tick(&s_song_mix)) { refresh_song_gains(); }
    fade_tick(&s_tempo_ratio);
    if (fade_tick(&s_pitch_ratio)) { refresh_song_pitches(); }
}

static void start_pending_slide(MusicTrack *t)
{
    if (!t->pending_slide_way) { return; }
    t->note = (u8)(t->note + t->pending_slide_way);
    s32 target_q8 = compute_base_pitch(t, t->note) << 8;
    t->base_pitch_q8 &= ~255;
    t->slide_ticks = t->pending_slide_ticks;
    t->slide_step_q8 = (target_q8 - t->base_pitch_q8) / (s32)t->slide_ticks;
    t->pending_slide_way = 0;
}

static void key_on_track(MusicTrack *t)
{
    bool retrigger = t->roll || !t->slur || !t->slurred || t->env_phase == 0 ||
                     t->env_phase == 4 || !t->pcm;
    if (!t->roll) { t->slurred = t->slur != 0; }
    const SoundInstrument *inst = resolve_instrument(t->instrument);
    if (inst == NULL || inst->length == 0u) {
        t->env_phase = 0;
        t->pcm = NULL;
        return;
    }
    if (retrigger) {
        t->pcm         = sound_sample_values + inst->start;
        t->len_samples = inst->length;
        t->loop_sample = inst->loop;
        t->len_q12     = inst->length << 12;
        t->span_q12    = (inst->loop < inst->length) ? ((inst->length - inst->loop) << 12) : 0u;
    }
    t->base_pitch_q8 = compute_base_pitch(t, t->note) << 8;
    u32 pitch = (u32)t->base_pitch_q8 >> 8;
    unsigned reach = vibrato_ranges[0]; /* Song vibrato spans one semitone. */
    t->vibrato_range = (u16)(reach ? (pitch * reach) >> 8 : pitch);
    restart_lfo(&t->vibrato);
    t->vib_offset = 0;
    restart_lfo(&t->tremolo);
    update_track_pitch(t);

    if (retrigger) {
        t->pos_q12 = 0u;
        t->env_q20 = 0;
        t->env_phase = 1;
    }
    update_track_gains(t);
}

static void step_track_modulation(MusicTrack *t)
{
    bool vol_dirty = fade_tick(&t->volume) | fade_tick(&t->pan);
    if (t->env_phase) { vol_dirty |= step_lfo(&t->tremolo); }
    if (t->pan_loop_left) {
        s32 before = t->pan_loop_level >> 8;
        t->pan_loop_level = (s16)(t->pan_loop_level + t->pan_loop_step);
        vol_dirty |= (t->pan_loop_level >> 8) != before;
        if (--t->pan_loop_left == 0) {
            t->pan_loop_left = t->pan_loop_period;
            t->pan_loop_step = (s16)-t->pan_loop_step;
        }
    }
    if (vol_dirty) {
        update_track_gains(t);
    }

    bool pitch_dirty = false;
    if (t->slide_ticks > 0u) {
        t->base_pitch_q8 += t->slide_step_q8;
        t->slide_ticks--;
        pitch_dirty = true;
    }

    if (t->env_phase && step_lfo(&t->vibrato)) {
        s32 part = (s16)(t->vibrato.level * 2) >> 8;
        t->vib_offset = (s16)((t->vibrato_range * part) >> 8);
        pitch_dirty = true;
    }

    if (pitch_dirty) {
        update_track_pitch(t);
    }
}

/* Share the branch rules between playback and non-mutating lookahead. */
static void follow_track_flow(const SoundEvent *e, u32 *index, MusicLoop *loops, u8 *depth)
{
    switch ((SoundEventKind)e->kind) {
    case EVENT_LOOP_START:
        if ((*depth) < TRACK_LOOP_STACK) {
            loops[(*depth)].start = (*index);
            loops[(*depth)].passes_left = e->value;
            loops[(*depth)].pass = 1;
            (*depth)++;
        }
        break;
    case EVENT_LOOP_END:
        if ((*depth) > 0u) {
            MusicLoop *lp = &loops[(*depth) - 1u];
            lp->pass++;
            if (lp->passes_left == 0u) {
                (*index) = lp->start;
            } else if (--lp->passes_left > 0u) {
                (*index) = lp->start;
            } else {
                (*depth)--;
            }
        }
        break;
    case EVENT_JUMP_ON_PASS:
        if (*depth > 0u) {
            const MusicLoop *loop = &loops[*depth - 1u];
            if (loop->pass == e->value) {
                /* An alternate ending on the last pass leaves the loop. */
                if (loop->passes_left == 1u) { --*depth; }
                *index = e->target;
            }
        }
        break;
    case EVENT_JUMP:
    case EVENT_EFFECT_TRACK:
        (*index) = e->target;
        break;
    case EVENT_JUMP_AT_LEVEL:
        if (s_song_level >= e->value) { *index = e->target; }
        break;
    default: break;
    }
}

static bool holds_next_note(const MusicTrack *t)
{
    u32 index = t->event_idx;
    u8 depth = t->loop_depth;
    MusicLoop loops[TRACK_LOOP_STACK];
    memcpy(loops, t->loops, sizeof(loops));
    bool hold = t->slur || t->roll;
    for (unsigned guard = 0; guard < 64 && index != NO_TRACK; guard++) {
        const SoundEvent *e = &sound_events[index++];
        switch ((SoundEventKind)e->kind) {
        case EVENT_TIE: return true;
        case EVENT_NOTE: return hold;
        case EVENT_REST:
        case EVENT_END:
        case EVENT_INSTRUMENT: return false;
        case EVENT_SLUR_ON:
        case EVENT_SLUR_OFF:
        case EVENT_ROLL_ON:
        case EVENT_ROLL_OFF: hold = false; break;
        default: follow_track_flow(e, &index, loops, &depth); break;
        }
    }
    return false;
}

static void advance_track_events(MusicTrack *t)
{
    if (t->ticks_left > 0u) {
        t->ticks_left--;
        if (t->ticks_left > 0u) {
            if (t->ticks_left == 2u && t->env_phase &&
                t->env_phase != 4u && !holds_next_note(t)) {
                t->env_phase = 4;
            }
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
            u8 raw_note = (u8)(t->octave + e->value);
            if (t->percussion) {
                u8 d = e->value;
                if (d < SONG_DRUMS) {
                    const SoundDrum *drum = &sound_songs[s_song_id].drums[d];
                    select_instrument(t, drum->instrument);
                    raw_note = drum->note;
                    if (drum->placed) {
                        fade_set(&t->pan, drum->pan);
                    }
                }
            }
            /* A slide on a later tie uses this already transposed note. */
            t->note = (u8)(raw_note + t->transpose - 10);
            key_on_track(t);
            t->slide_ticks = 0;
            start_pending_slide(t);
            t->ticks_left = dur ? dur : 1u;
            return;
        }
        case EVENT_TIE: {
            u8 dur = t->fixed_length ? t->fixed_length : e->ticks;
            t->fixed_length = 0;
            start_pending_slide(t);
            t->ticks_left = dur ? dur : 1u;
            return;
        }
        case EVENT_REST: {
            u8 dur = t->fixed_length ? t->fixed_length : e->ticks;
            t->fixed_length = 0;
            t->slur = 0;
            t->roll = false;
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
        case EVENT_PAN_LOOP: {
            s32 depth = (s8)e->value;
            unsigned period = ((unsigned)e->ticks + 1u) & ~1u;
            if (!period) { period = 2; }
            s32 distance = depth < 0 ? -depth - 1 : depth;
            s32 step = period == 256 ? distance : distance * 256 / (s32)(period / 2);
            if (!step && period != 256) { step = 1; }
            t->pan_loop_level = 0;
            t->pan_loop_step = (s16)(depth < 0 ? -step : step);
            t->pan_loop_period = (u16)period;
            t->pan_loop_left = depth ? (u16)(period / 2) : 0;
            update_track_gains(t);
            break;
        }
        case EVENT_PAN_LOOP_OFF:
            t->pan_loop_left = 0;
            t->pan_loop_level = 0;
            update_track_gains(t);
            break;
        case EVENT_SLIDE:
            /* Apply to the next note or tie, after its base pitch is set. */
            t->pending_slide_way = (s8)e->value;
            t->pending_slide_ticks = (u16)e->ticks + 1u;
            break;
        case EVENT_VIBRATO:
            set_lfo(&t->vibrato, e);
            t->vib_offset = 0;
            update_track_pitch(t);
            break;
        case EVENT_VIBRATO_OFF:
            t->vibrato.step = 0;
            t->vibrato.level = 0;
            t->vib_offset = 0;
            update_track_pitch(t);
            break;
        case EVENT_TREMOLO:
            set_lfo(&t->tremolo, e);
            update_track_gains(t);
            break;
        case EVENT_TREMOLO_OFF:
            t->tremolo.step = 0;
            t->tremolo.level = 0;
            update_track_gains(t);
            break;
        case EVENT_ATTACK:
            t->atk = e->value & 0x0Fu;
            break;
        case EVENT_DECAY:
            t->dcy = e->value & 0x07u;
            break;
        case EVENT_SUSTAIN_LEVEL:
            t->sl = e->value & 0x07u;
            break;
        case EVENT_SUSTAIN_RATE:
            t->sr = e->value & 0x1Fu;
            break;
        case EVENT_ENVELOPE_RESET:
            select_instrument(t, t->instrument);
            break;
        case EVENT_SLUR_ON:
            t->slur = 1;
            t->slurred = false;
            break;
        case EVENT_SLUR_OFF:
            t->slur = 0;
            break;
        case EVENT_ROLL_ON:
            t->roll = true;
            break;
        case EVENT_ROLL_OFF:
            t->roll = false;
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
            select_instrument(t, e->value);
            break;
        case EVENT_LENGTH:
            t->fixed_length = e->ticks;
            break;
        case EVENT_PERCUSSION:
            t->percussion = e->value;
            break;
        case EVENT_TEMPO:
            fade_set(&s_tempo, e->value);
            break;
        case EVENT_MARK:
            s_song_mark = e->value;
            break;
        case EVENT_TEMPO_FADE:
            fade_start(&s_tempo, e->value, e->ticks);
            break;
        case EVENT_SONG_VOLUME:
            s_song_vol = e->value;
            for (u32 i = 0; i < SONG_TRACKS; i++) {
                update_track_gains(&s_tracks[i]);
            }
            break;
        case EVENT_ECHO:
            t->echo_send = e->value != 0;
            s_echo_active |= t->echo_send;
            break;
        case EVENT_ECHO_VOLUME:
        case EVENT_ECHO_VOLUME_FADE:
            fade_start(&s_echo_volume, (s8)e->value, e->ticks);
            break;
        case EVENT_ECHO_FEEDBACK: {
            s32 fraction = s_echo_feedback.level & 255;
            fade_start(&s_echo_feedback, (s8)e->value, e->ticks);
            if (!e->ticks) { s_echo_feedback.level += fraction; }
            break;
        }
        case EVENT_ECHO_FILTER:
            if (e->value < ECHO_FILTERS) {
                for (u32 tap = 0; tap < ECHO_TAPS; tap++) {
                    IntFade *fade = &s_echo_filter[tap];
                    fade_set(fade, fade_val(fade));
                    fade_start(fade, sound_echo_filters[e->value][tap], e->ticks);
                }
            }
            break;
        case EVENT_LOOP_START:
        case EVENT_LOOP_END:
        case EVENT_JUMP_ON_PASS:
        case EVENT_JUMP:
        case EVENT_EFFECT_TRACK:
        case EVENT_JUMP_AT_LEVEL:
            follow_track_flow(e, &t->event_idx, t->loops, &t->loop_depth);
            break;
        default:
            break;
        }
    }
}

/* Keep the tick interpreter and modulation in ROM, outside the hot mix loop. */
__attribute__((noinline))
static void advance_track(MusicTrack *t)
{
    advance_track_events(t);
    /* Commands for this tick take effect before fades, slides and pan move. */
    if (t->active) { step_track_modulation(t); }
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

/* Stop DMA before a transition that can miss multiple producer frames.
 * The next mix primes half 0 before restarting the timer and DMA. */
void gba_music_suspend_output(void)
{
    REG_TM0CNT = 0;
    REG_DMA1CNT = 0;
    REG_DMA2CNT = 0;
    REG_SNDDSCNT = SDS_A100 | SDS_AL | SDS_ATMR0 | SDS_ARESET |
                   SDS_B100 | SDS_BR | SDS_BTMR0 | SDS_BRESET;
    s_half = 0;
}

void gba_music_init(void)
{
    REG_TM0CNT = 0;
    REG_DMA1CNT = REG_DMA2CNT = 0;
    s_primed = false;
    memset(s_tracks, 0, sizeof(s_tracks));
    memset(s_buf_l, 0, sizeof(s_buf_l));
    memset(s_buf_r, 0, sizeof(s_buf_r));
    s_quant_error_l = s_quant_error_r = 0;
    s_tick_acc = 0;
    s_paused = false;
    s_playing = false;
    s_saved_song_valid = false;
    fade_set(&s_song_mix, 255);
    fade_set(&s_tempo_ratio, 0);
    fade_set(&s_pitch_ratio, 0);
    s_mix_steps_left = SONG_MIX_FADE_STEPS;
    fade_set(&s_tempo, 94);

    REG_SNDSTAT  = SSTAT_ENABLE;
    gba_music_suspend_output();
    REG_TM0D   = MUSIC_TM0_RELOAD;
    irq_add(II_VBLANK, gba_music_vblank);
    REG_DISPSTAT = (REG_DISPSTAT & ~DSTAT_VCT_MASK) | DSTAT_VCT(178);
    irq_add(II_VCOUNT, mix_scanline);
}

void gba_music_play_part(u8 song_id, bool second_part)
{
    if (song_id >= sound_song_count) {
        return;
    }
    s_playing = false;
    __asm__ volatile("" ::: "memory");
    memset(s_tracks, 0, sizeof(s_tracks));
    s_song_id   = song_id;
    s_song_level = 0;
    s_song_mark = 0u;
    s_song_vol  = sound_songs[song_id].volume;
    u32 delay = sound_songs[song_id].echo_length & 15u;
    s_echo_length = delay ? (u16)((delay * 268435u + 462u) / 924u) : 1u;
    /* Retain the four preceding samples in the delay ring itself. */
    s_echo_length += 4;
    s_echo_pos = 0;
    s_echo_active = false;
    memset(s_echo_line[0], 0, s_echo_length * sizeof(s16));
    memset(s_echo_line[1], 0, s_echo_length * sizeof(s16));
    fade_set(&s_echo_volume, 0);
    fade_set(&s_echo_feedback, 0);
    memset(s_echo_filter, 0, sizeof(s_echo_filter));
    if (s_saved_song_valid && s_saved_song.id == song_id) {
        s_saved_song_valid = false;
        memcpy(s_tracks, s_saved_song.tracks, sizeof(s_tracks));
        s_song_level = s_saved_song.level;
        s_song_mark = s_saved_song.mark;
        s_song_vol = s_saved_song.volume;
        s_tempo = s_saved_song.tempo;
        s_tempo_acc = s_saved_song.tempo_acc;
        s_tick_acc = s_saved_song.tick_acc;
        s_echo_volume = s_saved_song.echo_volume;
        s_echo_feedback = s_saved_song.echo_feedback;
        memcpy(s_echo_filter, s_saved_song.echo_filter, sizeof(s_echo_filter));
        s_echo_active = s_saved_song.echo_active;
        for (unsigned i = 0; i < SONG_TRACKS; i++) {
            MusicTrack *track = &s_tracks[i];
            if (!track->active) { continue; }
            /* The reference resumes mid-tick and strikes held notes again. */
            if (track->ticks_left < 65535u) { track->ticks_left++; }
            if (track->pcm && track->env_phase > 0 && track->env_phase < 4) {
                track->pos_q12 = 0;
                track->env_q20 = 0;
                track->env_phase = 1;
            } else {
                track->env_phase = 0;
            }
        }
        gba_music_fade_song(0, 16);
        gba_music_fade_song(16, 255);
        refresh_song_pitches();
        s_paused = false;
        s_playing = true;
        return;
    }
    fade_set(&s_tempo, 94);
    s_tempo_acc = 0u;
    s_tick_acc  = 0u;
    s_paused    = false;

    for (u32 i = 0; i < SONG_TRACKS; i++) {
        u32 start = sound_songs[song_id].tracks[second_part ? 1 : 0][i];
        MusicTrack *t = &s_tracks[i];
        t->event_idx  = start;
        /* Event zero is a valid start; only NO_TRACK denotes absence. */
        t->active     = start != NO_TRACK;
        fade_set(&t->volume, 100);
        fade_set(&t->pan, 128);
        t->expression = 255u;
        t->octave     = 48u;
        select_instrument(t, 0);
        update_track_gains(t);
    }
    __asm__ volatile("" ::: "memory");
    s_playing = true;
}

void gba_music_play(u8 song_id)
{
    gba_music_play_part(song_id, false);
}

void gba_music_pause(bool pause)
{
    s_paused = pause;
}

static inline s8 quantize_sample(s32 accumulator, s32 *error)
{
    /* A 16-bit PCM voice at unity gain spans the 8-bit FIFO range.
     * Round around zero to avoid the DC bias of a signed truncating shift. */
    accumulator += *error;
    s32 x = (accumulator + 128 - (accumulator < 0)) >> 8;
    if (x > 127) {
        *error = 0;
        return 127;
    }
    if (x < -128) {
        *error = 0;
        return -128;
    }
    *error = accumulator - x * 256;
    return (s8)x;
}


/* Mix between sequencer ticks in small IWRAM chunks. This keeps the original
 * tick boundaries, sample arithmetic and stereo sums, with only 512 bytes
 * of scratch and fewer track-state loads than the sample/voice nested loop. */
enum { MUSIC_CHUNK_SAMPLES = 32 };
/* The reference releases full scale in 256 samples at 32 kHz (8 ms).
 * In Q20 at the GBA timer rate, round the decrement to 7219 per sample. */
enum { MUSIC_ENV_FULL = 1048576, MUSIC_RELEASE_Q20 = 7219 };
static s32 s_mix_l[MUSIC_CHUNK_SAMPLES], s_mix_r[MUSIC_CHUNK_SAMPLES];
static s32 s_echo_send[2][MUSIC_CHUNK_SAMPLES];

/* Q20 rise per 18,157 Hz sample for each SPC attack rate.
 * The maximum setting rises by half scale per 32 kHz sample. */
static const u32 music_attack_q20[16] = {
    14, 23, 38, 56, 90, 150, 226, 361, 602, 902, 1444, 2406, 3609, 5775, 9625, 924011
};

/* Q20 fall coefficients at the GBA sample rate, indexed by SPC rate. */
static const u16 music_fall_q20[32] = {
    0, 4, 5, 6, 7, 9, 11, 14, 19, 23, 28, 38, 45, 56, 75, 90,
    113, 150, 180, 226, 301, 361, 451, 602, 722, 902, 1203, 1444,
    1805, 2406, 3609, 7219
};

static inline s32 envelope_fall(s32 level, s32 rate)
{
    return (((level >> 4) + 4096) * rate) >> 16;
}

IWRAM_CODE __attribute__((target("arm"), noinline))
static void mix_voice(MusicTrack *t, u32 count)
{
    if (!t->env_phase || !t->pcm) { return; }
    u32 pos = t->pos_q12, step = t->step_q12, length = t->len_q12, span = t->span_q12;
    u32 samples = t->len_samples, loop = t->loop_sample;
    const s16 *pcm = t->pcm;
    s32 env = t->env_q20;
    unsigned phase = t->env_phase;
    s32 gain_l = t->gain_l, gain_r = t->gain_r;
    s32 *out_l = t->echo_send ? s_echo_send[0] : s_mix_l;
    s32 *out_r = t->echo_send ? s_echo_send[1] : s_mix_r;
    s32 attack = music_attack_q20[t->atk & 15u];
    s32 decay = music_fall_q20[16u + (t->dcy & 7u) * 2u];
    s32 sustain = (t->sl + 1u) * 131072u;
    s32 held = music_fall_q20[t->sr & 31u];
    /* Skip per-sample state/bounds dispatch only when neither can change
     * anywhere in this chunk. The fallback handles every crossing. */
    s32 delta = 0;
    bool linear = false;
    switch (phase) {
    case 1: delta = attack; linear = env + delta * (s32)count < MUSIC_ENV_FULL; break;
    case 2: delta = -envelope_fall(env, decay); linear = env + delta * (s32)count > sustain; break;
    case 3: delta = -envelope_fall(env, held); linear = env + delta * (s32)count > 0; break;
    case 4: delta = -MUSIC_RELEASE_Q20; linear = env + delta * (s32)count > 0; break;
    }
    if (linear && pos < length && length - pos > 4096 && step * count <= length - pos - 4096) {
        for (u32 n = 0; n < count; n++) {
            env += delta;
            u32 idx = pos >> 12;
            s32 s0 = pcm[idx], s1 = pcm[idx + 1];
            s32 sample = s0 + (((s1 - s0) * (s32)(pos & 4095)) >> 12);
            pos += step;
            s32 shaped = (sample * (env >> 8)) >> 12;
            s32 left = (shaped * gain_l) >> 8;
            s32 right = (shaped * gain_r) >> 8;
            out_l[n] += left;
            out_r[n] += right;
        }
    } else {
        for (u32 n = 0; n < count; n++) {
            switch (phase) {
            case 1:
                env += attack;
                if (env >= MUSIC_ENV_FULL) { env = MUSIC_ENV_FULL; phase = 2; }
                break;
            case 2:
                if (env > sustain) {
                    env -= envelope_fall(env, decay);
                    break;
                }
                phase = 3;
                /* fall through */
            case 3:
                env -= envelope_fall(env, held);
                if (env < 0) { env = 0; }
                break;
            case 4:
                env -= MUSIC_RELEASE_Q20;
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
            s32 shaped = (sample * (env >> 8)) >> 12;
            s32 left = (shaped * gain_l) >> 8;
            s32 right = (shaped * gain_r) >> 8;
            out_l[n] += left;
            out_r[n] += right;
        }
    }
    t->pos_q12 = pos; t->env_q20 = env; t->env_phase = (u8)phase;
}

IWRAM_CODE __attribute__((target("arm"), noinline))
static void mix_echo(u32 count)
{
    s32 volume = fade_val(&s_echo_volume), feedback = fade_val(&s_echo_feedback);
    unsigned pos = s_echo_pos, length = s_echo_length;
    /* Map the eight 32 kHz taps onto the nearest 18 kHz sample delays. */
    s32 tap0 = fade_val(&s_echo_filter[7]);
    s32 tap1 = fade_val(&s_echo_filter[6]) + fade_val(&s_echo_filter[5]);
    s32 tap2 = fade_val(&s_echo_filter[4]) + fade_val(&s_echo_filter[3]);
    s32 tap3 = fade_val(&s_echo_filter[2]) + fade_val(&s_echo_filter[1]);
    s32 tap4 = fade_val(&s_echo_filter[0]);
    bool oldest_only = !(tap0 | tap1 | tap2 | tap3);
    for (unsigned side = 0; side < 2; side++) {
        s16 *line = s_echo_line[side];
        s32 *mix = side == 0 ? s_mix_l : s_mix_r;
        pos = s_echo_pos;
        for (u32 n = 0; n < count; n++) {
            /* The oldest tap is the slot about to be overwritten. For the
             * single-tap filter this is the only delay read per channel. */
            s32 filtered = line[pos] * tap4;
            if (!oldest_only) {
                unsigned read = pos;
                if (++read == length) { read = 0; }
                filtered += line[read] * tap3;
                if (++read == length) { read = 0; }
                filtered += line[read] * tap2;
                if (++read == length) { read = 0; }
                filtered += line[read] * tap1;
                if (++read == length) { read = 0; }
                filtered += line[read] * tap0;
            }
            filtered >>= 7;
            if (filtered > 32767) { filtered = 32767; }
            if (filtered < -32768) { filtered = -32768; }
            s32 next = s_echo_send[side][n] + ((filtered * feedback) >> 7);
            if (next > 32767) { next = 32767; }
            if (next < -32768) { next = -32768; }
            line[pos] = (s16)next;
            if (++pos == length) { pos = 0; }
            s32 wet = (filtered * volume) >> 7;
            mix[n] += s_echo_send[side][n] + wet;
        }
    }
    s_echo_pos = (u16)pos;
}

/* Once per sequencer step, outside the per-sample IWRAM loop. */
static __attribute__((noinline)) void advance_music_clock(void)
{
    s_tick_acc += STEP_PERIOD_M;
    if (--s_mix_steps_left == 0) { step_global_mix_fades(); }
    s32 tempo = (u8)fade_val(&s_tempo);
    s32 ratio = fade_val(&s_tempo_ratio);
    if (ratio > 0) {
        tempo += 2 * ((tempo * ratio) >> 8);
        if (tempo > 255) { tempo = 255; }
    } else if (ratio < 0) {
        tempo = (tempo * (256 + ratio)) >> 8;
        if (!tempo) { tempo = 1; }
    }
    u16 sum = (u16)(s_tempo_acc + tempo);
    s_tempo_acc = (u8)sum;
    if (sum > 255) {
        for (u32 i = 0; i < SONG_TRACKS; i++) {
            if (s_tracks[i].active) { advance_track(&s_tracks[i]); }
        }
        fade_tick(&s_tempo);
        fade_tick(&s_echo_volume);
        fade_tick(&s_echo_feedback);
        for (u32 tap = 0; tap < ECHO_TAPS; tap++) { fade_tick(&s_echo_filter[tap]); }
    }
}

IWRAM_CODE __attribute__((target("arm")))
void gba_music_mix_frame(void)
{
    s8 *out_l = &s_buf_l[s_half * MUSIC_BUF_SAMPLES];
    s8 *out_r = &s_buf_r[s_half * MUSIC_BUF_SAMPLES];
    if (!s_playing || s_paused) {
        s_quant_error_l = s_quant_error_r = 0;
        memset(out_l, 0, MUSIC_BUF_SAMPLES);
        memset(out_r, 0, MUSIC_BUF_SAMPLES);
        s_half ^= 1u;
        return;
    }
    u32 offset = 0;
    while (offset < MUSIC_BUF_SAMPLES) {
        if (s_tick_acc <= 0) {
            advance_music_clock();
        }
        /* Carry the fractional overshoot into the next tick. */
        u32 count = ((u32)s_tick_acc + 999u) / 1000u;
        if (count > MUSIC_BUF_SAMPLES - offset) { count = MUSIC_BUF_SAMPLES - offset; }
        if (count > MUSIC_CHUNK_SAMPLES) { count = MUSIC_CHUNK_SAMPLES; }
        memset(s_mix_l, 0, count * sizeof(s32));
        memset(s_mix_r, 0, count * sizeof(s32));
        if (s_echo_active) {
            memset(s_echo_send[0], 0, count * sizeof(s32));
            memset(s_echo_send[1], 0, count * sizeof(s32));
        }
        for (u32 i = 0; i < SONG_TRACKS; i++) { mix_voice(&s_tracks[i], count); }
        if (s_echo_active) { mix_echo(count); }
        for (u32 n = 0; n < count; n++) {
            s32 acc_l = s_mix_l[n], acc_r = s_mix_r[n];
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
                acc_l += sv * 256;
                acc_r += sv * 256;
            }

            out_l[offset + n] = quantize_sample(acc_l, &s_quant_error_l);
            out_r[offset + n] = quantize_sample(acc_r, &s_quant_error_r);
        }
        offset += count;
        s_tick_acc -= (s32)(count * 1000u);
    }
    s_half ^= 1u;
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

/* Leave the first 18 VBlank lines for OAM, palettes and affine
 * registers. Even during a blocking Field load the mixer runs once per LCD
 * frame. The first call fills page 0 while the FIFO reads silent page 1. */
static void mix_scanline(void)
{
    if (s_primed) { gba_music_mix_frame(); }
}
