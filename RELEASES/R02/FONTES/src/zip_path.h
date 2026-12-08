#ifndef ZIP_PATH_H
#define ZIP_PATH_H

#include <stdint.h>

#define ZIP_PATH_MAX_BYTES 1024u

/* Validate ZIP path bytes before any path is sent to DOS or a disk writer. */
uint8_t zip_path_is_safe(const uint8_t *path, uint16_t length);
uint8_t zip_path_is_directory(const uint8_t *path, uint16_t length);

/* Returns 1 with the next non-empty component, 0 at end, 2 on invalid state. */
uint8_t zip_path_next_component(const uint8_t *path, uint16_t length,
                                uint16_t *cursor, uint16_t *start,
                                uint16_t *component_length);

#endif
