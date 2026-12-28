/* field_rom.S: Embed converted Chrono Trigger Place 1 assets into ROM (.rodata). */
    .section .rodata
    .align 4
    .global _bin_field_tiles
_bin_field_tiles:
    .incbin "build/field/field_tiles.bin"

    .align 4
    .global _bin_field_bg1
_bin_field_bg1:
    .incbin "build/field/field_bg1.bin"

    .align 4
    .global _bin_field_bg2
_bin_field_bg2:
    .incbin "build/field/field_bg2.bin"

    .align 4
    .global _bin_field_pal
_bin_field_pal:
    .incbin "build/field/field_pal.bin"

    .align 4
    .global _bin_field_col
_bin_field_col:
    .incbin "build/field/field_col.bin"

    .align 4
    .global _bin_crono_tiles
_bin_crono_tiles:
    .incbin "build/crono/crono_tiles.bin"

    .align 4
    .global _bin_crono_pal
_bin_crono_pal:
    .incbin "build/crono/crono_pal.bin"
