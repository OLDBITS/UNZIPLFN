#ifndef VFAT_LFN_H
#define VFAT_LFN_H

#include <stdint.h>

#define VFAT_LFN_MAX_UNITS 255u
#define VFAT_LFN_MAX_ENTRIES 20u
#define VFAT_DIR_ENTRY_SIZE 32u

/*
 * Decode one ZIP path component into UTF-16 code units. With utf8_flag set,
 * input is UTF-8. Otherwise bytes use CP437. Returns 0 on invalid/too-long
 * input and stores the unit count through out_units on success.
 */
uint8_t vfat_decode_zip_name(const uint8_t *input, uint16_t input_length,
                             uint8_t utf8_flag, uint16_t *output,
                             uint16_t *out_units);

/*
 * Build a VFAT LFN sequence in on-disk order (highest ordinal first).
 * short_name is the 11-byte padded 8.3 name. out_entries must hold
 * VFAT_LFN_MAX_ENTRIES * VFAT_DIR_ENTRY_SIZE bytes.
 * Returns the number of entries, or 0 for an invalid name.
 */
uint8_t vfat_build_lfn(const uint16_t *name, uint16_t name_units,
                       const uint8_t short_name[11], uint8_t *out_entries);

uint8_t vfat_short_name_checksum(const uint8_t short_name[11]);

#endif
