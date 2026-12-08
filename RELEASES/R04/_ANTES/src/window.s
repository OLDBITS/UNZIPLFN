; window.s - janela de 32 KB do DEFLATE em 2 segmentos da mapper (MSX-DOS 2).
; Rotinas de mapper do DOS 2 (EXTBIO D=4 E=2), como no YMPLAY/UFTP.
;
;   uint8_t win_init(void)          0 = ok; 1 = sem rotinas de mapper; 2 = sem segmentos livres
;   void    win_reset(void)         posicao da janela = 0
;   void    win_emit(uint8_t v)     grava v na posicao atual e avanca (mod 32 KB)
;   uint8_t win_back(uint16_t d)    le o byte d posicoes antes da atual
;   void    win_release(void)       pagina 2 volta ao segmento do TPA (dos_call chama sempre)
;   void    win_done(void)          release + devolve os 2 segmentos
;
; Enquanto um segmento da janela esta na pagina 2 (8000h-BFFFh), o programa
; nao pode usar nada que esteja nessa pagina: imagem toda abaixo de 8000h e
; pilha acima de C000h (o build confere a imagem).

	.module window
	.globl _win_init
	.globl _win_reset
	.globl _win_emit
	.globl _win_back
	.globl _win_release
	.globl _win_done
	.globl _win_match
	.globl _wm_dist
	.globl _wm_len
	.globl _wm_dst

EXTBIO	= 0xFFCA
HOKVLD	= 0xFB20

	.area _CODE

_win_init::
	ld	a,(HOKVLD)
	and	a,#1
	jr	Z,wi_nomap
	push	ix
	push	iy
	xor	a,a
	ld	de,#0x0402
	ld	hl,#0
	ld	c,#0
	call	EXTBIO
	pop	iy
	pop	ix
	ld	a,h
	or	a,l
	jr	Z,wi_nomap
	ld	(jall+1),hl		; +00h ALL_SEG
	ld	de,#3
	add	hl,de
	ld	(jfre+1),hl		; +03h FRE_SEG
	ld	de,#0x21
	add	hl,de
	ld	(jput+1),hl		; +24h PUT_P2
	ld	de,#3
	add	hl,de
	ld	(jget+1),hl		; +27h GET_P2
	call	jget
	ld	(tpaseg),a
	ld	a,#0xFF
	ld	(curidx),a
	call	walloc
	jr	C,wi_noseg
	ld	(seg0),a
	call	walloc
	jr	C,wi_noseg1
	ld	(seg1),a
	ld	a,#1
	ld	(owned),a
	xor	a,a
	ld	h,a
	ld	l,a
	ld	(wpos),hl
	ret
wi_noseg1:
	ld	a,(seg0)
	call	wfree
wi_noseg:
	ld	a,#2
	ret
wi_nomap:
	ld	a,#1
	ret

walloc:					; CY = sem segmento
	push	ix
	push	iy
	xor	a,a			; segmento de usuario
	ld	b,a			; mapper primaria
	call	jall
	pop	iy
	pop	ix
	ret

wfree:					; A = segmento
	push	ix
	push	iy
	ld	b,#0
	call	jfre
	pop	iy
	pop	ix
	ret

_win_reset::
	ld	hl,#0
	ld	(wpos),hl
	ret

_win_emit::				; A = valor
	ld	c,a
	ld	hl,(wpos)
	push	hl
	call	wmap			; HL = endereco na pagina 2
	ld	(hl),c
	pop	hl
	inc	hl
	ld	a,h
	and	a,#0x7F
	ld	h,a
	ld	(wpos),hl
	ret

_win_back::				; HL = distancia; devolve A
	ex	de,hl
	ld	hl,(wpos)
	or	a,a
	sbc	hl,de
	ld	a,h
	and	a,#0x7F
	ld	h,a
	call	wmap
	ld	a,(hl)
	ret

; HL = posicao 0..7FFFh -> segmento certo na pagina 2, HL = 8000h + (pos & 3FFFh)
; preserva BC
wmap:
	ld	a,h
	rlca
	rlca
	and	a,#1			; bit 14 da posicao = qual segmento
	ld	e,a
	ld	a,(curidx)
	cp	a,e
	jr	Z,wm_ok
	ld	a,e
	ld	(curidx),a
	push	bc
	push	hl
	or	a,a
	ld	a,(seg0)
	jr	Z,wm_put
	ld	a,(seg1)
wm_put:
	call	jput
	pop	hl
	pop	bc
wm_ok:
	ld	a,h
	and	a,#0x3F
	or	a,#0x80
	ld	h,a
	ret

; win_match (ajuste 12b): copia _wm_len bytes que estao _wm_dist posicoes
; atras na janela, gravando cada byte na janela e em (_wm_dst)++.
; Quem chama garante _wm_len >= 1 e que cabe no buffer de saida.
_win_match::
wma_loop:
	ld	hl,(wpos)
	ld	de,(_wm_dist)
	or	a,a
	sbc	hl,de
	ld	a,h
	and	a,#0x7F
	ld	h,a
	call	wmap
	ld	c,(hl)			; byte de origem
	ld	hl,(wpos)
	push	hl
	call	wmap
	ld	(hl),c			; grava na janela
	pop	hl
	inc	hl
	ld	a,h
	and	a,#0x7F
	ld	h,a
	ld	(wpos),hl
	ld	hl,(_wm_dst)
	ld	(hl),c			; grava no buffer de saida
	inc	hl
	ld	(_wm_dst),hl
	ld	hl,(_wm_len)
	dec	hl
	ld	(_wm_len),hl
	ld	a,h
	or	a,l
	jr	NZ,wma_loop
	ret

_win_release::
	ld	a,(owned)		; antes do win_init: nada a fazer
	or	a,a
	ret	Z
	ld	a,(curidx)
	inc	a
	ret	Z			; ja esta no TPA
	push	bc
	push	de
	push	hl
	ld	a,#0xFF
	ld	(curidx),a
	ld	a,(tpaseg)
	call	jput
	pop	hl
	pop	de
	pop	bc
	ret

_win_done::
	call	_win_release
	ld	a,(owned)
	or	a,a
	ret	Z
	xor	a,a
	ld	(owned),a
	ld	a,(seg0)
	call	wfree
	ld	a,(seg1)
	jp	wfree

jall:	jp	0
jfre:	jp	0
jput:	jp	0
jget:	jp	0

	.area _DATA
_wm_dist::	.ds	2
_wm_len::	.ds	2
_wm_dst::	.ds	2
tpaseg:	.ds	1
seg0:	.ds	1
seg1:	.ds	1
curidx:	.ds	1
owned:	.ds	1
wpos:	.ds	2
