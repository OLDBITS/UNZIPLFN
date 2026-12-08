#include "dos2_api.h"

volatile DosRegs dos_regs;
uint8_t dos_nextor;   /* 1 depois de dos_detect_nextor ter achado o Nextor */
uint8_t dos_dirty = 1; /* 1 = o DOS pode ter gravado algo desde o ultimo _FLUSH */

static void set_de(const void *pointer)
{
    uint16_t value = (uint16_t)pointer;
    dos_regs.in_e = (uint8_t)value;
    dos_regs.in_d = (uint8_t)(value >> 8);
}

static void set_hl(uint16_t value)
{
    dos_regs.in_l = (uint8_t)value;
    dos_regs.in_h = (uint8_t)(value >> 8);
}

static uint16_t get_hl(void)
{
    return (uint16_t)dos_regs.out_l | ((uint16_t)dos_regs.out_h << 8);
}

void dos_set_dta(void *address)
{
    dos_regs.in_c = 0x1A;
    set_de(address);
    dos_call();
}

/* Ajuste 13e: unidade padrao pelo _PARSE (5Bh) do MSX-DOS 2, em vez do
   _CURDRV (19h, do grupo compativel com CP/M). "Se o texto nao comeca com
   letra de unidade, C tem a unidade padrao" (1=A:). Devolve 0=A:. */
uint8_t dos_get_current_drive(void)
{
    static const char empty[1] = { 0 };
    dos_regs.in_c = 0x5B;
    dos_regs.in_b = 0;
    set_de(empty);
    dos_call();
    if (dos_regs.out_a != 0 || dos_regs.out_c == 0) return 0;
    return (uint8_t)(dos_regs.out_c - 1);
}

/* Ajuste 13a: saida padrao do MSX-DOS 2 (_WRITE no handle 1), usada so
   quando a saida nao e a tela (redirecionada). Na tela, lo_putc usa a BIOS. */
void dos_putc(uint8_t ch)
{
    uint8_t err;
    static uint8_t c;
    c = ch;
    dos_write(1, &c, 1, &err);
}

uint8_t dos_detect_nextor(uint8_t *major, uint8_t *secondary,
                          uint8_t *revision)
{
    dos_regs.in_c = 0x6F;
    dos_regs.in_b = 0x5A;
    dos_regs.in_a = 0;
    dos_regs.in_e = 0xCD;
    dos_regs.in_d = 0xAB;
    dos_regs.in_l = 0x34;
    dos_regs.in_h = 0x12;
    dos_regs.in_ix_l = 0;
    dos_regs.in_ix_h = 0;
    dos_call();
    if (dos_regs.out_a != 0 || dos_regs.out_ix_h != 1) return 0;
    dos_nextor = 1;
    if (major) *major = dos_regs.out_ix_l;
    if (secondary) *secondary = dos_regs.out_iy_h;
    if (revision) *revision = dos_regs.out_iy_l;
    return 1;
}

uint8_t dos_open(const char *path, uint8_t mode, uint8_t *handle)
{
    dos_regs.in_c = 0x43;
    dos_regs.in_a = mode;
    dos_regs.in_b = 0;
    set_de(path);
    dos_call();
    if (dos_regs.out_a == 0 && handle) *handle = dos_regs.out_b;
    return dos_regs.out_a;
}

uint8_t dos_create(const char *path, uint8_t mode, uint8_t attributes,
                   uint8_t create_new, uint8_t *handle)
{
    dos_dirty = 1;
    dos_regs.in_c = 0x44;
    dos_regs.in_a = mode;
    dos_regs.in_b = (uint8_t)(attributes | (create_new ? 0x80 : 0));
    set_de(path);
    dos_call();
    if (dos_regs.out_a == 0 && handle) *handle = dos_regs.out_b;
    return dos_regs.out_a;
}

uint8_t dos_close(uint8_t handle)
{
    dos_dirty = 1;
    dos_regs.in_c = 0x45;
    dos_regs.in_b = handle;
    dos_call();
    return dos_regs.out_a;
}

uint8_t dos_ensure(uint8_t handle)
{
    dos_regs.in_c = 0x46;
    dos_regs.in_b = handle;
    dos_call();
    return dos_regs.out_a;
}

uint8_t dos_flush_buffers(uint8_t drive)
{
    /* grava e descarta (D=FFh). A hipotese de que o descarte deixava a FAT2
       sem a liberacao foi DESCARTADA: o DEL do proprio Nextor faz o mesmo
       (medido em 2026-11-29). */
    dos_regs.in_c = 0x5F;
    dos_regs.in_b = (uint8_t)(drive + 1);
    dos_regs.in_d = 0xFF;
    dos_call();
    if (dos_regs.out_a == 0) dos_dirty = 0;
    return dos_regs.out_a;
}

uint8_t dos_flush_only(uint8_t drive)
{
    dos_regs.in_c = 0x5F;
    dos_regs.in_b = (uint8_t)(drive + 1);
    dos_regs.in_d = 0x00;
    dos_call();
    if (dos_regs.out_a == 0) dos_dirty = 0;
    return dos_regs.out_a;
}

/* Medido no openMSX (Nextor 2): o _FLUSH com descarte faz o DOS esquecer o
   diretorio atual. Guardar no inicio e restaurar no fim. */
static char saved_cwd[3 + 64];

void dos_save_cwd(uint8_t drive)
{
    saved_cwd[0] = (char)('A' + drive);
    saved_cwd[1] = ':';
    saved_cwd[2] = '\\';
    saved_cwd[3] = 0;
    dos_regs.in_c = 0x59; /* _GETCD */
    dos_regs.in_b = (uint8_t)(drive + 1);
    set_de(saved_cwd + 3);
    dos_call();
    if (dos_regs.out_a != 0) saved_cwd[3] = 0;
}

uint8_t dos_get_cwd(uint8_t drive_1based, char out[64])
{
    out[0] = 0;
    dos_regs.in_c = 0x59; /* _GETCD */
    dos_regs.in_b = drive_1based;
    set_de(out);
    dos_call();
    return dos_regs.out_a;
}

/* Ajuste 13d: _DSPACE (76h) do Nextor: "HL:DE = space in kilobytes",
   "BC = extra space in bytes". Sem Nextor, _ALLOC (1Bh). */
uint32_t dos_free_bytes(uint8_t drive)
{
    uint32_t per_cluster;
    if (dos_nextor) {
        dos_regs.in_c = 0x76;
        dos_regs.in_e = (uint8_t)(drive + 1);
        dos_regs.in_a = 0;              /* espaco livre */
        dos_call();
        if (dos_regs.out_a == 0) {
            uint32_t kb = ((uint32_t)get_hl() << 16) |
                          ((uint16_t)dos_regs.out_e | ((uint16_t)dos_regs.out_d << 8));
            return kb * 1024UL +
                   ((uint16_t)dos_regs.out_c | ((uint16_t)dos_regs.out_b << 8));
        }
    }
    dos_regs.in_c = 0x1B; /* _ALLOC: A=setores/cluster, BC=bytes/setor, HL=clusters livres */
    dos_regs.in_e = (uint8_t)(drive + 1);
    dos_call();
    if (dos_regs.out_a == 0xFF || dos_regs.out_a == 0) return 0;
    per_cluster = (uint32_t)dos_regs.out_a *
                  ((uint16_t)dos_regs.out_c | ((uint16_t)dos_regs.out_b << 8));
    return per_cluster * get_hl();
}

uint8_t dos_stdout_is_console(void)
{
    dos_regs.in_c = 0x4B; /* _IOCTL, A=0: estado do handle */
    dos_regs.in_a = 0;
    dos_regs.in_b = 1;    /* saida padrao */
    dos_call();
    if (dos_regs.out_a != 0) return 0;
    /* E: bit7 = dispositivo, bit1 = saida de console */
    return (uint8_t)((dos_regs.out_e & 0x82) == 0x82);
}

/* _GENV (6Bh): HL = nome, DE = buffer, B = tamanho. 0 = ok. */
uint8_t dos_get_env(const char *name, char *buf, uint8_t size)
{
    buf[0] = 0;
    dos_regs.in_c = 0x6B;
    set_hl((uint16_t)name);
    set_de(buf);
    dos_regs.in_b = size;
    dos_call();
    return dos_regs.out_a;
}

void dos_define_abort(void *routine)
{
    dos_regs.in_c = 0x63; /* _DEFAB */
    set_de(routine);
    dos_call();
}

void dos_restore_cwd(void)
{
    if (saved_cwd[0] == 0) return;
    dos_regs.in_c = 0x5A; /* _CHDIR */
    set_de(saved_cwd);
    dos_call();
}

uint8_t dos_delete(const char *path)
{
    dos_dirty = 1;
    dos_regs.in_c = 0x4D;
    set_de(path);
    dos_call();
    return dos_regs.out_a;
}

uint8_t dos_find_first(const char *path, void *file_info_block)
{
    uint16_t value = (uint16_t)file_info_block;
    dos_regs.in_c = 0x40;
    dos_regs.in_b = 0x16; /* Include directory, hidden, and system entries. */
    dos_regs.in_e = (uint8_t)(uint16_t)path;
    dos_regs.in_d = (uint8_t)((uint16_t)path >> 8);
    dos_regs.in_ix_l = (uint8_t)value;
    dos_regs.in_ix_h = (uint8_t)(value >> 8);
    dos_call();
    return dos_regs.out_a;
}

uint16_t dos_read(uint8_t handle, void *buffer, uint16_t length,
                  uint8_t *error)
{
    dos_regs.in_c = 0x48;
    dos_regs.in_b = handle;
    dos_regs.in_a = 0;
    set_de(buffer);
    set_hl(length);
    dos_call();
    if (error) *error = dos_regs.out_a;
    return get_hl();
}

uint16_t dos_write(uint8_t handle, const void *buffer, uint16_t length,
                   uint8_t *error)
{
    dos_dirty = 1;
    dos_regs.in_c = 0x49;
    dos_regs.in_b = handle;
    dos_regs.in_a = 0;
    set_de(buffer);
    set_hl(length);
    dos_call();
    if (error) *error = dos_regs.out_a;
    return get_hl();
}

uint8_t dos_seek(uint8_t handle, uint8_t method, uint32_t offset,
                 uint32_t *new_position)
{
    dos_regs.in_c = 0x4A;
    dos_regs.in_b = handle;
    dos_regs.in_a = method;
    /* DE:HL = deslocamento de 32 bits: DE = parte alta, HL = parte baixa. */
    dos_regs.in_l = (uint8_t)offset;
    dos_regs.in_h = (uint8_t)(offset >> 8);
    dos_regs.in_e = (uint8_t)(offset >> 16);
    dos_regs.in_d = (uint8_t)(offset >> 24);
    dos_call();
    if (new_position) {
        *new_position = (uint32_t)dos_regs.out_l |
                        ((uint32_t)dos_regs.out_h << 8) |
                        ((uint32_t)dos_regs.out_e << 16) |
                        ((uint32_t)dos_regs.out_d << 24);
    }
    return dos_regs.out_a;
}

uint8_t dos_raw_read(uint8_t nextor_api, uint8_t drive, uint32_t sector,
                     uint8_t count, void *buffer)
{
    dos_set_dta(buffer);
    if (nextor_api) {
        dos_regs.in_c = 0x73;
        dos_regs.in_a = drive;
        dos_regs.in_b = count;
        dos_regs.in_e = (uint8_t)sector;
        dos_regs.in_d = (uint8_t)(sector >> 8);
        dos_regs.in_l = (uint8_t)(sector >> 16);
        dos_regs.in_h = (uint8_t)(sector >> 24);
    } else {
        if (sector > 0xFFFFUL) return 0xFF;
        dos_regs.in_c = 0x2F;
        dos_regs.in_e = (uint8_t)sector;
        dos_regs.in_d = (uint8_t)(sector >> 8);
        dos_regs.in_l = drive;
        dos_regs.in_h = count;
    }
    dos_call();
    return dos_regs.out_a;
}

uint8_t dos_raw_write(uint8_t drive, uint32_t sector, uint8_t count,
                      const void *buffer)
{
    dos_set_dta((void *)buffer);
    dos_regs.in_c = 0x74;
    dos_regs.in_a = drive;
    dos_regs.in_b = count;
    dos_regs.in_e = (uint8_t)sector;
    dos_regs.in_d = (uint8_t)(sector >> 8);
    dos_regs.in_l = (uint8_t)(sector >> 16);
    dos_regs.in_h = (uint8_t)(sector >> 24);
    dos_call();
    return dos_regs.out_a;
}
