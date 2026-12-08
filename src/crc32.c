/* crc32.c - REGIAO BAIXA. CRC-32 do ZIP por tabela (ajuste 12a).
   Antes: bit a bit em C, 8 voltas de 32 bits por byte = 115 s de 196 s no
   /T do TEST2.ZIP (medido em 2026-11-29). Agora: 4 tabelas de 256 bytes
   (byte 0, 1, 2 e 3 de cada valor), alinhadas em 256 para o asm indexar so
   com L; o laco faz 4 consultas e 4 XOR por byte. */
#include "crc32.h"

static uint8_t crc_area[1024 + 255];
static uint8_t *crc_tab;            /* inicio alinhado em 256 */
static uint8_t crc_ready;

uint32_t crc_g;                     /* interface com o asm */
const uint8_t *crc_ptr;
uint16_t crc_len;

static void crc_init(void)
{
    uint16_t n;
    uint8_t k;
    crc_tab = (uint8_t *)(((uint16_t)crc_area + 255u) & 0xFF00u);
    for (n = 0; n < 256; ++n) {
        uint32_t c = n;
        for (k = 0; k < 8; ++k) c = (c & 1u) ? ((c >> 1) ^ 0xEDB88320UL) : (c >> 1);
        crc_tab[n] = (uint8_t)c;
        crc_tab[256 + n] = (uint8_t)(c >> 8);
        crc_tab[512 + n] = (uint8_t)(c >> 16);
        crc_tab[768 + n] = (uint8_t)(c >> 24);
    }
    crc_ready = 1;
}

/* crc_g, crc_ptr, crc_len -> crc_g. Registradores: E,D,C,B = bytes 0..3 do
   CRC; IX = dados; HL = tabela; contador em memoria. */
static void crc_block(void) __naked
{
    __asm
        push    ix
        ld      hl,(_crc_len)
        ld      a,h
        or      a,l
        jr      Z,cb_out
        ld      (cb_count),hl
        ld      ix,(_crc_ptr)
        ld      hl,(_crc_g)
        ex      de,hl               ; E,D = bytes 0,1
        ld      hl,(_crc_g+2)
        ld      c,l                 ; C,B = bytes 2,3
        ld      b,h
        ld      a,(_crc_tab+1)
        ld      (cb_base),a
cb_loop:
        ld      a,(ix)
        inc     ix
        xor     a,e
        ld      l,a
        ld      a,(cb_base)
        ld      h,a
        ld      a,(hl)
        xor     a,d
        ld      e,a                 ; byte0 = byte1 ^ T0
        inc     h
        ld      a,(hl)
        xor     a,c
        ld      d,a                 ; byte1 = byte2 ^ T1
        inc     h
        ld      a,(hl)
        xor     a,b
        ld      c,a                 ; byte2 = byte3 ^ T2
        inc     h
        ld      b,(hl)              ; byte3 = T3
        ld      hl,(cb_count)
        dec     hl
        ld      (cb_count),hl
        ld      a,h
        or      a,l
        jr      NZ,cb_loop
        ex      de,hl
        ld      (_crc_g),hl
        ld      l,c
        ld      h,b
        ld      (_crc_g+2),hl
cb_out:
        pop     ix
        ret
cb_count:   .dw 0
cb_base:    .db 0
    __endasm;
}

uint32_t zip_crc32_begin(void)
{
    if (!crc_ready) crc_init();
    return 0xFFFFFFFFUL;
}

uint32_t zip_crc32_update(uint32_t crc, const uint8_t *data, uint16_t length)
{
    if (!crc_ready) crc_init();
    crc_g = crc; crc_ptr = data; crc_len = length;
    crc_block();
    return crc_g;
}

uint32_t zip_crc32_end(uint32_t crc)
{
    return crc ^ 0xFFFFFFFFUL;
}
