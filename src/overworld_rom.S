/* overworld_rom.S: Embed COMPLETE 1536x1024 1000 AD overworld into ROM (.rodata). */
    .section .rodata
    .align 4
    .global _bin_ow_tiles
_bin_ow_tiles:
    .incbin "build/overworld/ow_tiles.bin"

    .align 4
    .global _bin_ow_bg0
_bin_ow_bg0:
    .incbin "build/overworld/ow_bg0.bin"

    .align 4
    .global _bin_ow_bg1
_bin_ow_bg1:
    .incbin "build/overworld/ow_bg1.bin"

    .align 4
    .global _bin_ow_pal
_bin_ow_pal:
    .incbin "build/overworld/ow_pal.bin"
