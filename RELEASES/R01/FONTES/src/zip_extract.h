#ifndef ZIP_EXTRACT_H
#define ZIP_EXTRACT_H

#include "fat16_lfn.h"
#include "zip_reader.h"

#include <stdint.h>

typedef struct {
    uint8_t drive;
    uint8_t nextor;
    uint8_t fat16_lfn;
    Fat16Volume volume;
} ZipTarget;

/* drive is 0=A:, 1=B:, ... 7=H:. Output is written below that drive's root. */
uint8_t zip_target_init(ZipTarget *target, uint8_t drive);

/* 0=success; any nonzero value means this entry was rejected or failed. */
uint8_t zip_extract_entry(ZipReader *reader, ZipTarget *target,
                          const ZipEntryInfo *entry,
                          const uint8_t *name);

#endif
