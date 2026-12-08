#ifndef FAT16_LFN_H
#define FAT16_LFN_H

#include "vfat_lfn.h"

#include <stdint.h>

typedef struct {
    uint8_t drive;
    uint8_t sectors_per_cluster;
    uint8_t fat_count;
    uint16_t root_entries;
    uint32_t total_sectors;
    uint32_t fat_start;
    uint32_t fat_sectors;
    uint32_t root_start;
    uint32_t root_sectors;
    uint32_t data_start;
    uint32_t cluster_count;
} Fat16Volume;

typedef struct {
    uint16_t cluster;
    uint8_t is_root;
} Fat16Directory;

typedef struct {
    uint32_t sector;
    uint8_t index;
} Fat16Slot;

typedef struct {
    uint8_t count;
    uint8_t active;
    Fat16Slot slots[VFAT_LFN_MAX_ENTRIES + 1];
    uint8_t original[VFAT_LFN_MAX_ENTRIES * VFAT_DIR_ENTRY_SIZE];
} Fat16LfnReservation;

/* Only Nextor 2/3 FAT16 drives are accepted for directory writes. */
uint8_t fat16_mount_nextor(Fat16Volume *volume, uint8_t drive);
void fat16_root_directory(Fat16Directory *directory);

/* 1=found, 0=not found, 2=I/O or malformed directory error. */
uint8_t fat16_find_short(Fat16Volume *volume, Fat16Directory directory,
                         const uint8_t name83[11], uint8_t out_entry[32],
                         Fat16Slot *out_slot);
uint8_t fat16_find_long(Fat16Volume *volume, Fat16Directory directory,
                        const uint16_t *name, uint16_t name_units,
                        uint8_t out_entry[32], Fat16Slot *out_slot);
uint8_t fat16_child_directory(const uint8_t entry[32],
                              Fat16Directory *child);

/*
 * Write an LFN run at the first available directory positions. The DOS create
 * call must then place the short entry immediately after it. On failure,
 * restore with fat16_cancel_lfn; after confirming the short entry, call commit.
 */
uint8_t fat16_prepare_lfn(Fat16Volume *volume, Fat16Directory directory,
                          const uint8_t *lfn_entries, uint8_t count,
                          Fat16LfnReservation *reservation,
                          Fat16Slot *short_slot);
void fat16_cancel_lfn(Fat16Volume *volume,
                      Fat16LfnReservation *reservation);
uint8_t fat16_rewrite_lfn(Fat16Volume *volume,
                          const uint8_t *lfn_entries,
                          Fat16LfnReservation *reservation,
                          const uint8_t name83[11], Fat16Slot short_slot);
void fat16_commit_lfn(Fat16LfnReservation *reservation);
uint8_t fat16_erase_lfn_before(Fat16Volume *volume, Fat16Directory directory,
                               Fat16Slot short_slot);
uint8_t fat16_slot_matches(Fat16Volume *volume, Fat16Slot slot,
                           const uint8_t name83[11]);

#endif
