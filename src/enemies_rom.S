/* enemies_rom.S: Embed real Chrono Trigger enemy sprites + palettes (.rodata). */
    .section .rodata
    .align 4
    .global _bin_enemy_a_tiles
_bin_enemy_a_tiles:
    .incbin "build/enemies/enemy_a_tiles.bin"
    .align 4
    .global _bin_enemy_a_pal
_bin_enemy_a_pal:
    .incbin "build/enemies/enemy_a_pal.bin"
    .align 4
    .global _bin_enemy_b_tiles
_bin_enemy_b_tiles:
    .incbin "build/enemies/enemy_b_tiles.bin"
    .align 4
    .global _bin_enemy_b_pal
_bin_enemy_b_pal:
    .incbin "build/enemies/enemy_b_pal.bin"
    .align 4
    .global _bin_enemy_c_tiles
_bin_enemy_c_tiles:
    .incbin "build/enemies/enemy_c_tiles.bin"
    .align 4
    .global _bin_enemy_c_pal
_bin_enemy_c_pal:
    .incbin "build/enemies/enemy_c_pal.bin"
    .align 4
    .global _bin_enemy_d_tiles
_bin_enemy_d_tiles:
    .incbin "build/enemies/enemy_d_tiles.bin"
    .align 4
    .global _bin_enemy_d_pal
_bin_enemy_d_pal:
    .incbin "build/enemies/enemy_d_pal.bin"
