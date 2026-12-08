#ifndef CRC32_H
#define CRC32_H

#include <stdint.h>

uint32_t zip_crc32_begin(void);
uint32_t zip_crc32_update(uint32_t crc, const uint8_t *data, uint16_t length);
uint32_t zip_crc32_end(uint32_t crc);

#endif
