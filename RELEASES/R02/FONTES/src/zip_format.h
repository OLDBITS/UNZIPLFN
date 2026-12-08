#ifndef ZIP_FORMAT_H
#define ZIP_FORMAT_H

#include <stdint.h>

#define ZIP_EOCD_MIN_SIZE 22u
#define ZIP_EOCD_MAX_SEARCH 65557u
#define ZIP_CENTRAL_FIXED_SIZE 46u

typedef struct {
    uint16_t entry_count;
    uint32_t central_size;
    uint32_t central_offset;
    uint32_t eocd_offset;
} ZipArchiveInfo;

typedef struct {
    uint16_t flags;
    uint16_t method;
    uint32_t crc32;
    uint32_t compressed_size;
    uint32_t uncompressed_size;
    uint16_t name_length;
    uint16_t extra_length;
    uint16_t comment_length;
    uint32_t local_header_offset;
    uint8_t is_directory;
    uint8_t utf8_name;
    uint16_t dos_time; /* formato DOS, do diretorio central */
    uint16_t dos_date;
} ZipEntryInfo;

/* Validate one candidate EOCD record while the caller scans the file in chunks. */
uint8_t zip_validate_eocd(const uint8_t record[ZIP_EOCD_MIN_SIZE],
                          uint32_t record_offset, uint32_t archive_size,
                          ZipArchiveInfo *out);

/* Parse only the fixed 46-byte prefix; the caller streams the variable fields. */
uint8_t zip_parse_central_header(const uint8_t *header,
                                 uint16_t header_length,
                                 ZipEntryInfo *out,
                                 uint32_t *record_length);

#endif
