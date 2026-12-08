#ifndef INFLATE_H
#define INFLATE_H

#include <stdint.h>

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
