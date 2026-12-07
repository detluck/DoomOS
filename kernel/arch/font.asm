section .rodata
global font
font: incbin "kernel/arch/font.psf", 32, 4096   ; skip PSF2 header, 256 glyphs
section .note.GNU-stack noalloc noexec nowrite progbits