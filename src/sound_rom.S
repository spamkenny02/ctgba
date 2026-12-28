/* sound_rom.S: Embed converted Chrono Trigger sound tables directly into ROM (.rodata). */
    .section .rodata
    .align 4
    .global _bin_sound_events
_bin_sound_events:
    .incbin "build/sound/sound_events.bin"

    .align 4
    .global _bin_sound_songs
_bin_sound_songs:
    .incbin "build/sound/sound_songs.bin"

    .align 4
    .global _bin_sound_effects
_bin_sound_effects:
    .incbin "build/sound/sound_effects.bin"

    .align 4
    .global _bin_sound_instruments
_bin_sound_instruments:
    .incbin "build/sound/sound_instruments.bin"

    .align 4
    .global _bin_sound_sample_values
_bin_sound_sample_values:
    .incbin "build/sound/sound_sample_values.bin"

    .align 2
    .global _bin_note_pitches
_bin_note_pitches:
    .incbin "build/sound/note_pitches.bin"

    .align 2
    .global _bin_vibrato_ranges
_bin_vibrato_ranges:
    .incbin "build/sound/vibrato_ranges.bin"

    .align 2
    .global _bin_sound_echo_filters
_bin_sound_echo_filters:
    .incbin "build/sound/sound_echo_filters.bin"

    .align 4
    .global _bin_short_song_requests
_bin_short_song_requests:
    .incbin "build/sound/short_song_requests.bin"
