/* lowio.c - REGIAO BAIXA (abaixo de 8000h): roda durante o DEFLATE, com a
   janela da mapper na pagina 2. Nada aqui pode chamar codigo da regiao alta.

   lo_key_abort(): ESC, ou CTRL+STOP, lidos direto na matriz do teclado
   (PPI: porta AAh seleciona a linha nos bits 0-3, porta A9h le; 0 = apertada).
     linha 6 bit 1 = CTRL; linha 7 bit 2 = ESC; linha 7 bit 4 = STOP.

   Progresso: a linha do item ja foi escrita ate a coluna 71; o campo de estado
   (8 colunas) e reescrito com 8 backspaces. lo_progress_begin(total) mostra
   "0%"; lo_progress(feito) so reescreve quando a porcentagem muda. */
#include "lowio.h"
#include "dos2_api.h"

uint8_t lo_progress_on;
uint8_t lo_bios;   /* 1 = escrever pela BIOS (CHPUT): o DOS nao intercepta CTRL+STOP */

/* Caractere na tela. Pela BIOS (CALSLT 001Ch -> CHPUT 00A2h no slot da ROM
   principal, EXPTBL FCC1h) quando a saida e o console; senao _CONOUT (que
   respeita redirecionamento, mas faz o DOS encerrar o programa no
   CTRL+STOP: a FAT2 ficou diferente da FAT1 nesse caminho, 2026-11-29). */
void lo_putc(uint8_t c) __naked
{
    (void)c;
    __asm
        ld      c,a
        ld      a,(_lo_bios)
        or      a,a
        jr      Z,lp_dos
        push    ix
        push    iy
        ld      iy,(0xFCC0)     ; IYh = (FCC1h) = slot da ROM principal
        ld      ix,#0x00A2
        ld      a,c
        call    0x001C
        pop     iy
        pop     ix
        ret
lp_dos:
        ld      a,c
        jp      _dos_putc
    __endasm;
}
static uint32_t lo_total;
static uint8_t lo_last;

/* A matriz so mostra a tecla enquanto ela esta apertada, e a conferencia
   e feita a cada 512 bytes (mais de 1 s no openMSX, medido em 2026-11-29).
   Por isso tambem se olha o que a BIOS ja guardou na interrupcao:
   INTFLG (FC9Bh) = 03h depois de CTRL+STOP; ESC (1Bh) no buffer de teclas
   (FBF0h-FC17h, GETPNT F3FAh / PUTPNT F3F8h). */
#define INTFLG (*(volatile uint8_t *)0xFC9B)
#define PUTPNT (*(uint8_t *volatile *)0xF3F8)
#define GETPNT (*(uint8_t *volatile *)0xF3FA)
#define KEYBUF ((uint8_t *)0xFBF0)
#define KEYEND ((uint8_t *)0xFC18)

static uint8_t lo_matrix(void);

uint8_t lo_key_abort(void)
{
    uint8_t *p, hit = 0;
    if (lo_matrix() || INTFLG == 3) hit = 1;
    for (p = GETPNT; !hit && p != PUTPNT; ) {
        if (*p == 0x1B || *p == 0x03) hit = 1;
        if (++p >= KEYEND) p = KEYBUF;
    }
    if (hit) {
        /* consome a tecla: senao o DOS ve o CTRL+STOP/^C na saida do programa
           e mostra "Ctrl-C" depois do resumo (medido em 2026-11-29) */
        GETPNT = PUTPNT;
        INTFLG = 0;
    }
    return hit;
}

/* Ajuste 13g: matriz do teclado pela BIOS do MSX (SNSMAT 0141h, A = linha
   -> A = bits, 0 = apertada) via CALSLT, em vez do PPI direto.
   Linha 6 bit 1 = CTRL; linha 7 bit 2 = ESC, bit 4 = STOP. */
static uint8_t snsmat(uint8_t row) __naked
{
    (void)row;
    __asm
        push    ix
        push    iy
        ld      iy,(0xFCC0)     ; IYh = slot da ROM principal (EXPTBL)
        ld      ix,#0x0141      ; SNSMAT
        call    0x001C          ; CALSLT
        ei
        pop     iy
        pop     ix
        ret
    __endasm;
}

static uint8_t lo_matrix(void) __naked
{
    __asm
        ld      a,#7
        call    _snsmat
        push    af
        ld      a,#6
        call    _snsmat
        ld      e,a             ; linha 6
        pop     af
        ld      b,a             ; linha 7
        bit     2,b             ; ESC
        jr      Z,la_yes
        bit     4,b             ; STOP
        jr      NZ,la_no
        bit     1,e             ; CTRL
        jr      Z,la_yes
la_no:
        xor     a,a
        ret
la_yes:
        ld      a,#1
        ret
    __endasm;
}

static void field(uint8_t pct)
{
    /* "    37%" alinhado a direita em 8 colunas, depois de 8 backspaces */
    uint8_t i;
    for (i = 0; i < 8; ++i) lo_putc(8);
    for (i = 0; i < 4; ++i) lo_putc(' ');
    lo_putc(pct >= 100 ? '1' : ' ');
    lo_putc(pct >= 10 ? (uint8_t)('0' + (pct / 10) % 10) : ' ');
    lo_putc((uint8_t)('0' + pct % 10));
    lo_putc('%');
}

void lo_progress_begin(uint32_t total)
{
    uint8_t i;
    lo_total = total;
    lo_last = 0xFF;
    if (!lo_progress_on) return;
    for (i = 0; i < 8; ++i) lo_putc(' ');
    lo_progress(0);
}

void lo_progress(uint32_t done)
{
    uint8_t pct;
    if (!lo_progress_on) return;
    if (lo_total == 0 || done >= lo_total) pct = 100;
    else if (lo_total > 0x00FFFFFFUL) pct = (uint8_t)(done / (lo_total / 100));
    else pct = (uint8_t)((done * 100UL) / lo_total);
    if (pct > 100) pct = 100;
    if (pct == lo_last) return;
    lo_last = pct;
    field(pct);
}
