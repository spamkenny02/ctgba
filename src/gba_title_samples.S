/* Local user-ROM derivative produced by tools/build_title_samples.py. */
.section .rodata.gba_title_samples,"a"
.balign 4
.global gba_title_samples
gba_title_samples:
.incbin "build/title_sampled/title_sampled.bin"
