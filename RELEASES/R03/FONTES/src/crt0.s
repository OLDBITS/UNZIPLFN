; crt0 do UNZIPLFN (.COM em 0100h). Baseado em FERRAMENTAS\SDCC\crt0.s,
; com zeragem de _DATA (variaveis sem valor inicial nao ficam no arquivo).
	.module crt0
	.globl _main
	.globl l__INITIALIZER
	.globl s__INITIALIZED
	.globl s__INITIALIZER
	.globl l__DATA
	.globl s__DATA
	.area _HEADER (ABS)
	.org 0x0100
	call gsinit
	call _main
	ld b, e               ; codigo de erro (main devolve em DE); 0 = ok
	ld c, #0x62           ; _TERM do MSX-DOS 2 (ajuste 13c; antes "jp 0", do CP/M)
	call 5
	.area _HOME
	.area _CODE
	.area _INITIALIZER
	.area _GSINIT
	.area _GSFINAL
	.area _DATA
	.area _INITIALIZED
	.area _BSEG
	.area _BSS
	.area _HEAP
	.area _CODE2          ; regiao alta (P2 opcao a): pode passar de 8000h, ate C000h
	.area _GSINIT
gsinit::
	ld bc, #l__DATA
	ld a, b
	or a, c
	jr Z, gsinit_init
	ld hl, #s__DATA
	ld (hl), #0
	dec bc
	ld a, b
	or a, c
	jr Z, gsinit_init
	ld e, l
	ld d, h
	inc de
	ldir
gsinit_init:
	ld bc, #l__INITIALIZER
	ld a, b
	or a, c
	jr Z, gsinit_next
	ld de, #s__INITIALIZED
	ld hl, #s__INITIALIZER
	ldir
gsinit_next:
	.area _GSFINAL
	ret
	.area _HEAP
_image_end::
