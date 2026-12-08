#ifndef SHORTNAME_H
#define SHORTNAME_H

#include <stdint.h>

typedef uint8_t (*ShortNameExists)(const uint8_t name83[11], void *context);

/* Return 1 and fill an 11-byte padded 8.3 alias; return 0 on collision error. */
uint8_t zip_make_short_name(const uint16_t *component, uint16_t units,
                            uint8_t is_directory,
                            ShortNameExists exists, void *context,
                            uint8_t out_name83[11]);

/* Ajuste 11: nome 8.3 de PASTA, candidato n (0 = sem extensao; 1..999 = .001..). */
uint8_t zip_dir_short_candidate(const uint16_t *component, uint16_t units,
                                uint16_t n, uint8_t out_name83[11]);
/* True only when the component is already an uppercase, exact 8.3 spelling. */
uint8_t zip_component_is_exact_short(const uint16_t *component,
                                     uint16_t units,
                                     const uint8_t name83[11]);

/* True when ASCII case folding maps the component to a natural 8.3 alias. */
uint8_t zip_component_maps_to_short(const uint16_t *component,
                                    uint16_t units,
                                    const uint8_t name83[11]);

#endif
