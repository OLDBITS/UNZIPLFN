#ifndef ZIP_READER_H
#define ZIP_READER_H

#include "zip_format.h"

#include <stdint.h>

#define ZIP_NAME_BUFFER_SIZE 512u /* ajuste 03: era 1024 */

typedef struct {
    uint8_t handle;
    uint32_t size;
    uint32_t central_cursor;
    uint32_t central_end;
    uint16_t entries_left;
    ZipArchiveInfo archive;
} ZipReader;

/* 0=success, nonzero=invalid/unsupported archive or DOS I/O error. */
uint8_t zip_reader_open(ZipReader *reader, const char *path);

/* Volta ao primeiro item do diretorio central. */
void zip_reader_rewind(ZipReader *reader);
/* 1=entry returned, 0=end, 2=bad record/I/O error. */
uint8_t zip_reader_next(ZipReader *reader, ZipEntryInfo *entry,
                        uint8_t name[ZIP_NAME_BUFFER_SIZE]);

/* Seek the open archive to the compressed data for the current entry. */
uint8_t zip_reader_open_data(ZipReader *reader, const ZipEntryInfo *entry,
                             const uint8_t *central_name);

#endif
