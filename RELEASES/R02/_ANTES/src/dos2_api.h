#ifndef DOS2_API_H
#define DOS2_API_H

#include <stdint.h>

typedef struct {
    uint8_t in_c;
    uint8_t in_b;
    uint8_t in_a;
    uint8_t in_e;
    uint8_t in_d;
    uint8_t in_l;
    uint8_t in_h;
    uint8_t in_ix_l;
    uint8_t in_ix_h;
    uint8_t out_a;
    uint8_t out_b;
    uint8_t out_e;
    uint8_t out_d;
    uint8_t out_l;
    uint8_t out_h;
    uint8_t out_ix_l;
    uint8_t out_ix_h;
    uint8_t out_iy_l;
    uint8_t out_iy_h;
} DosRegs;

extern volatile DosRegs dos_regs;

/* Calls the MSX-DOS/Nextor function in C and transfers registers via dos_regs. */
void dos_call(void);

void dos_set_dta(void *address);
uint8_t dos_get_current_drive(void);
void dos_print(const char *dollar_terminated_string);
void dos_putc(uint8_t ch);
uint8_t dos_detect_nextor(uint8_t *major, uint8_t *secondary,
                          uint8_t *revision);
uint8_t dos_open(const char *path, uint8_t mode, uint8_t *handle);
uint8_t dos_create(const char *path, uint8_t mode, uint8_t attributes,
                   uint8_t create_new, uint8_t *handle);
uint8_t dos_close(uint8_t handle);
uint8_t dos_ensure(uint8_t handle);
uint8_t dos_flush_buffers(uint8_t drive);
void dos_save_cwd(uint8_t drive);
void dos_restore_cwd(void);
uint8_t dos_delete(const char *path);
uint8_t dos_find_first(const char *path, void *file_info_block);
uint16_t dos_read(uint8_t handle, void *buffer, uint16_t length,
                  uint8_t *error);
uint16_t dos_write(uint8_t handle, const void *buffer, uint16_t length,
                   uint8_t *error);
uint8_t dos_seek(uint8_t handle, uint8_t method, uint32_t offset,
                 uint32_t *new_position);
uint8_t dos_raw_read(uint8_t nextor_api, uint8_t drive, uint32_t sector,
                     uint8_t count, void *buffer);
uint8_t dos_raw_write(uint8_t drive, uint32_t sector, uint8_t count,
                      const void *buffer);

#endif
