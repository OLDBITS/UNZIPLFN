#ifndef UI_H
#define UI_H

#include <stdint.h>
#include "zip_format.h"

/* Estados no fim da linha de cada item (layout aprovado em 2026-11-29). */
enum { UI_OK = 0, UI_SKIP, UI_BAD, UI_STOP, UI_ERR, UI_DIR_OK };

#define UI_HI_ON  0x0E  /* dentro de uma string: comeca o 2o par de cores */
#define UI_HI_OFF 0x0F

extern uint8_t ui_quiet, ui_verbose;

void ui_init(void);           /* cores (so TEXT2 80 colunas e saida no console) */
void ui_done(void);           /* limpa o amarelo e devolve R#12/R#13 */
void ui_putc(uint8_t c);
void ui_str(const char *s);
void ui_crlf(void);
void ui_spaces(uint8_t n);
uint8_t ui_num(uint32_t v, char *out);            /* com pontos de milhar */
void ui_num_right(uint32_t v, uint8_t width);
void ui_name(const uint8_t *name, uint16_t len, uint8_t utf8, uint8_t width);

/* Molduras de 79 colunas (o console pula de linha ao escrever a 80a). */
void ui_box_top(void);
void ui_box_text(const char *left, const char *right); /* right pode ser 0 */
void ui_box_bottom(void);

void ui_help(void);

/* Linha de um item. start: nome e tamanho, e (se for arquivo) a porcentagem. */
void ui_item_start(const ZipEntryInfo *e, const uint8_t *name, const char *path83,
                   uint8_t lfn, uint8_t with_progress);
void ui_item_end(const ZipEntryInfo *e, const uint8_t *name, uint8_t state,
                 uint8_t code);
uint8_t ui_item_open(void);

/* /L */
void ui_list_head(void);
void ui_list_row(const ZipEntryInfo *e, const uint8_t *name);
void ui_list_bottom(void);

void ui_time(uint32_t jiffies);

#endif
