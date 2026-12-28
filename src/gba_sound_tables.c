/*
 * gba_sound_tables.c: Binds native/ct's sound table pointers directly to the
 * ROM-embedded binary tables produced by tools/convert_gba_sound.py (zero malloc).
 */
#include "data/sound_tables.h"
#include "sound_counts.h"

extern const u8 _bin_sound_events[];
extern const u8 _bin_sound_songs[];
extern const u8 _bin_sound_effects[];
extern const u8 _bin_sound_instruments[];
extern const u8 _bin_sound_sample_values[];
extern const u8 _bin_note_pitches[];
extern const u8 _bin_vibrato_ranges[];
extern const u8 _bin_sound_echo_filters[];
extern const u8 _bin_short_song_requests[];

const SoundEvent *sound_events = (const SoundEvent *)_bin_sound_events;
const SoundSong *sound_songs = (const SoundSong *)_bin_sound_songs;
u32 sound_song_count = GBA_SOUND_SONG_COUNT;
const SoundEffect (*sound_effects)[SOUND_EFFECTS] = (const SoundEffect (*)[SOUND_EFFECTS])_bin_sound_effects;
const SoundInstrument *sound_instruments = (const SoundInstrument *)_bin_sound_instruments;
const s16 *sound_sample_values = (const s16 *)_bin_sound_sample_values;
const u16 *note_pitches = (const u16 *)_bin_note_pitches;
const u8 *vibrato_ranges = _bin_vibrato_ranges;
const s8 (*sound_echo_filters)[ECHO_TAPS] = (const s8 (*)[ECHO_TAPS])_bin_sound_echo_filters;
const SoundRequestData *short_song_requests = (const SoundRequestData *)_bin_short_song_requests;
