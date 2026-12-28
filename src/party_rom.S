/* party_rom.S: Embed Crono, Marle, and Lucca 32x64 sprites + palettes (.rodata). */
    .section .rodata
    .align 4
    .global _bin_crono_tiles
_bin_crono_tiles:
    .incbin "build/party/crono_tiles.bin"
    .align 4
    .global _bin_crono_pal
_bin_crono_pal:
    .incbin "build/party/crono_pal.bin"
    .align 4
    .global _bin_marle_tiles
_bin_marle_tiles:
    .incbin "build/party/marle_tiles.bin"
    .align 4
    .global _bin_marle_pal
_bin_marle_pal:
    .incbin "build/party/marle_pal.bin"
    .align 4
    .global _bin_lucca_tiles
_bin_lucca_tiles:
    .incbin "build/party/lucca_tiles.bin"
    .align 4
    .global _bin_lucca_pal
_bin_lucca_pal:
    .incbin "build/party/lucca_pal.bin"
