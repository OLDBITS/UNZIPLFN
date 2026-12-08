#ifndef ZIP_EXTRACT_H
#define ZIP_EXTRACT_H

#include "fat16_lfn.h"
#include "zip_reader.h"

#include <stdint.h>

#define ZX_PATH_CAPACITY 128u

typedef struct {
    uint8_t drive;
    uint8_t nextor;
    uint8_t fat16_lfn;
    uint8_t overwrite;              /* /O */
    Fat16Volume volume;
    char base_path[ZX_PATH_CAPACITY]; /* "B:\GAMES" sem barra final (raiz: "B:\") */
    Fat16Directory base_dir;
    /* do ultimo item, para a tela */
    char rel83[ZX_PATH_CAPACITY];   /* caminho 8.3 relativo ao destino */
    uint8_t last_lfn;               /* 1 = recebeu nome longo */
    uint8_t last_started;           /* 1 = a linha do item ja foi aberta */
    uint8_t last_fallback;          /* 1 = ajuste 05: sem espaco, ficou so 8.3 */
} ZipTarget;

/* Resultados de zip_extract_entry */
#define ZX_OK      0u
#define ZX_SKIP  100u  /* ja existe e nao ha /O */
#define ZX_BAD   101u  /* CRC errado: o arquivo foi apagado */
#define ZX_STOP  102u  /* ESC ou CTRL+STOP: o arquivo incompleto foi apagado */
/* 1..99 = erro (codigo mostrado como ERR nn) */

uint8_t zip_target_init(ZipTarget *target, uint8_t drive);
/* /D: "B:", "B:\TEST", "\TEMP", "TEMP\FILES" ou "" (diretorio atual).
   Cria o que faltar. 0 = ok. */
uint8_t zip_target_set_base(ZipTarget *target, const char *spec);

uint8_t zip_extract_entry(ZipReader *reader, ZipTarget *target,
                          const ZipEntryInfo *entry,
                          const uint8_t *name);

/* Rotina de abort (_DEFAB): fecha e apaga o arquivo incompleto e desfaz as
   entradas LFN reservadas. Pode ser chamada mais de uma vez. */
void zip_extract_abort_cleanup(void);

#endif
