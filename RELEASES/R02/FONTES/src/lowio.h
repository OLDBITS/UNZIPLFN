#ifndef LOWIO_H
#define LOWIO_H

#include <stdint.h>

extern uint8_t lo_progress_on; /* 1 = mostrar porcentagem no campo de estado */
extern uint8_t lo_bios;        /* 1 = escrever pela BIOS em vez do DOS */
void lo_putc(uint8_t c);

uint8_t lo_key_abort(void);    /* 1 = ESC ou CTRL+STOP apertados */
void lo_progress_begin(uint32_t total);
void lo_progress(uint32_t done);

#endif

