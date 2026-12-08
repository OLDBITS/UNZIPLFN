#ifndef INFLATE_H
#define INFLATE_H

#include <stdint.h>

/* REGIAO BAIXA: inflate.c roda com a janela da mapper na pagina 2. */

#define INF_NO_OUTPUT 0xFFu  /* handle de saida "nenhum": /T so confere o CRC */
#define INF_RESULT_CRC 5u    /* CRC diferente do diretorio central */
#define INF_RESULT_ABORT 6u  /* ESC ou CTRL+STOP */

/* Return 0 on success; otherwise the caller should discard the output file. */
uint8_t zip_inflate_raw(uint8_t input_handle, uint32_t compressed_size,
                        uint8_t output_handle, uint32_t expected_size,
                        uint32_t expected_crc, uint32_t *actual_size,
                        uint32_t *actual_crc);
uint8_t zip_copy_stored(uint8_t input_handle, uint32_t size,
                        uint8_t output_handle, uint32_t expected_size,
                        uint32_t expected_crc, uint32_t *actual_size,
                        uint32_t *actual_crc);

#endif
