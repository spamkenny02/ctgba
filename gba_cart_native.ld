/* gba_cart_native.ld: Linker script routing large native/ct module BSS
 * (field_obj, battle_obj, btlgfx_obj, data_obj, sys_obj, menu_obj) to EWRAM (256 KB),
 * keeping fast IWRAM (32 KB) free for audio mixing and IRQ/stack.
 */
OUTPUT_FORMAT("elf32-littlearm", "elf32-bigarm", "elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(_start)

MEMORY {
    rom   : ORIGIN = 0x08000000, LENGTH = 32M
    iwram : ORIGIN = 0x03000000, LENGTH = 32K
    ewram : ORIGIN = 0x02000000, LENGTH = 256K
}

__text_start   = ORIGIN(rom);
__ewram_start  = ORIGIN(ewram);
__iwram_start  = ORIGIN(iwram);
__iwram_top    = ORIGIN(iwram) + LENGTH(iwram);
__sp_irq       = __iwram_top - 0x060;
__sp_usr       = __sp_irq - 0x0A0;

SECTIONS
{
    .crt0 : {
        KEEP(*(.crt0))
        . = ALIGN(4);
    } >rom = 0xff

    .init : {
        KEEP(*(SORT_NONE(.init)))
        . = ALIGN(4);
    } >rom = 0xff

    .text : {
        *(.text.unlikely .text.*_unlikely .text.unlikely.*)
        *(.text .stub .text.* .gnu.linkonce.t.*)
        . = ALIGN(4);
    } >rom = 0xff

    .fini : {
        KEEP(*(SORT_NONE(.fini)))
        . = ALIGN(4);
    } >rom = 0xff

    .rodata : {
        *(.rodata .rodata.* .gnu.linkonce.r.*)
        . = ALIGN(4);
    } >rom = 0xff

    .eh_frame : { KEEP(*(.eh_frame)) } >rom
    .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } >rom
    .ARM.exidx : { *(.ARM.exidx* .gnu.linkonce.armexidx.*) } >rom

    __ewram_lma = .;
    .ewram : AT(__ewram_lma) {
        __ewram_start__ = .;
        *(.ewram .ewram.*)
        . = ALIGN(4);
        __ewram_end__ = .;
    } >ewram = 0

    .ewram_bss (NOLOAD) : {
        __ewram_bss_start = .;
        *drv_effects.o(.bss .bss.* COMMON)
        *drv_songs.o(.bss .bss.* COMMON)
        *ct_game.o(.bss .bss.* COMMON)
        *ct_flow.o(.bss .bss.* COMMON)
        *gba_picture.o(.bss .bss.* COMMON)
        *gba_field_rom.o(.bss .bss.* COMMON)
        *field_obj/*.o(.bss .bss.* COMMON)
        *battle_obj/*.o(.bss .bss.* COMMON)
        *btlgfx_obj/*.o(.bss .bss.* COMMON)
        *data_obj/*.o(.bss .bss.* COMMON)
        *sys_obj/*.o(.bss .bss.* COMMON)
        *(.sbss .sbss.*)
        . = ALIGN(4);
        __ewram_bss_end = .;
    } >ewram

    __iwram_lma = __ewram_lma + SIZEOF(.ewram);
    .iwram : AT(__iwram_lma) {
        __iwram_start__ = .;
        *(.iwram .iwram.*)
        . = ALIGN(4);
        __iwram_end__ = .;
    } >iwram = 0

    __data_lma = __iwram_lma + SIZEOF(.iwram);
    .data : AT(__data_lma) {
        __data_start = .;
        *(.data .data.* .gnu.linkonce.d.*)
        . = ALIGN(4);
        __data_end = .;
    } >iwram = 0

    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } >iwram

    __bss_end__ = __bss_end;
    __end__ = __ewram_bss_end;
    PROVIDE(end = __end__);
}
