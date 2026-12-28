/* Route large game/driver BSS arrays into 256 KB EWRAM, keeping 32 KB IWRAM fast and free. */
SECTIONS {
    .ewram_bss (NOLOAD) : ALIGN(4) {
        __ewram_bss_start = .;
        *drv_effects.o(.bss .bss.* COMMON)
        *drv_songs.o(.bss .bss.* COMMON)
        *ct_game.o(.bss .bss.* COMMON)
        *ct_flow.o(.bss .bss.* COMMON)
        __ewram_bss_end = .;
    } > ewram
}
INSERT BEFORE .bss;
