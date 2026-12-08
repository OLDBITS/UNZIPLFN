#include "crc32.h"

uint32_t zip_crc32_begin(void)
{
    return 0xFFFFFFFFUL;
}

uint32_t zip_crc32_update(uint32_t crc, const uint8_t *data, uint16_t length)
{
    uint16_t i;
    uint8_t bit;
    for (i = 0; i < length; ++i) {
        crc ^= data[i];
        for (bit = 0; bit < 8; ++bit)
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320UL) : (crc >> 1);
    }
    return crc;
}

uint32_t zip_crc32_end(uint32_t crc)
{
    return crc ^ 0xFFFFFFFFUL;
}
