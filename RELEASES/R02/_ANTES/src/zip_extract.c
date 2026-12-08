#include "zip_extract.h"

#include "crc32.h"
#include "dos2_api.h"
#include "inflate.h"
#include "shortname.h"
#include "vfat_lfn.h"
#include "zip_path.h"

#include <string.h>

#define DOS_PATH_CAPACITY 260u
#define FIB_SIZE 64u
#define ATTR_DIRECTORY 0x10u

typedef struct {
    ZipTarget *target;
    Fat16Directory *directory;
    const char *parent_path;
} AliasContext;

static uint8_t append_ascii(char *path, uint16_t *used, char ch)
{
    if (*used + 1 >= DOS_PATH_CAPACITY) return 0;
    path[(*used)++] = ch;
    path[*used] = 0;
    return 1;
}

static uint8_t short_to_ascii(const uint8_t name83[11], char *out,
                              uint8_t capacity, uint8_t trailing_slash)
{
    uint8_t base_length = 8, ext_length = 3, used = 0, i;
    while (base_length && name83[base_length - 1] == ' ') --base_length;
    while (ext_length && name83[8 + ext_length - 1] == ' ') --ext_length;
    if (base_length + (ext_length ? ext_length + 1 : 0) +
        trailing_slash + 1 > capacity) return 0;
    for (i = 0; i < base_length; ++i) out[used++] = (char)name83[i];
    if (ext_length) {
        out[used++] = '.';
        for (i = 0; i < ext_length; ++i) out[used++] = (char)name83[8 + i];
    }
    if (trailing_slash) out[used++] = '\\';
    out[used] = 0;
    return 1;
}

#ifdef UNZIP_DIAG
static void dhex(uint8_t v)
{
    static const char hx[] = "0123456789ABCDEF";
    dos_putc((uint8_t)hx[v >> 4]); dos_putc((uint8_t)hx[v & 15]);
}
static void d83(const char *tag, const uint8_t name83[11], uint8_t st)
{
    uint8_t i;
    dos_putc('['); while (*tag) dos_putc((uint8_t)*tag++); dos_putc(' ');
    for (i = 0; i < 11; ++i) dos_putc(name83[i]);
    dos_putc(' '); dhex(st); dos_putc(']');
}
static void dslot(const Fat16Slot *s)
{
    dos_putc('<'); dhex((uint8_t)(s->sector >> 16)); dhex((uint8_t)(s->sector >> 8));
    dhex((uint8_t)s->sector); dos_putc('.'); dhex(s->index); dos_putc('>');
}
#define DIAG83(t, n, s) d83(t, n, s)
#define DIAGSLOT(s) dslot(s)
#else
#define DIAG83(t, n, s) ((void)0)
#define DIAGSLOT(s) ((void)0)
#endif

/* Ajuste 05: sem espaco contiguo no diretorio para o nome longo, o item
   sai so com o nome 8.3 e o usuario e avisado. */
static void warn_short_only(const uint8_t name83[11])
{
    static const char head[] = "No room for long name, kept 8.3: $";
    static const char tail[] = "\r\n$";
    char text[16];
    uint8_t i;
    dos_print(head);
    if (short_to_ascii(name83, text, sizeof(text) - 1, 0)) {
        for (i = 0; text[i]; ++i) ;
        text[i] = '$';
        text[i + 1] = 0;
        dos_print(text);
    }
    dos_print(tail);
}

static uint8_t append_short_path(char *path, uint16_t *used,
                                 const uint8_t name83[11],
                                 uint8_t trailing_slash)
{
    char alias[16];
    uint8_t i;
    if (*used && path[*used - 1] != '\\' && path[*used - 1] != '/')
        if (!append_ascii(path, used, '\\')) return 0;
    if (!short_to_ascii(name83, alias, sizeof(alias), 0)) return 0;
    for (i = 0; alias[i]; ++i)
        if (!append_ascii(path, used, alias[i])) return 0;
    if (trailing_slash && !append_ascii(path, used, '\\')) return 0;
    return 1;
}

static uint8_t target_find_short(ZipTarget *target, Fat16Directory directory,
                                 const char *parent_path,
                                 const uint8_t name83[11],
                                 uint8_t out_entry[32], Fat16Slot *out_slot)
{
    if (target->fat16_lfn)
        return fat16_find_short(&target->volume, directory, name83,
                                out_entry, out_slot);
    if (parent_path) {
        char full_path[DOS_PATH_CAPACITY];
        uint16_t used = (uint16_t)strlen(parent_path);
        uint8_t fib[FIB_SIZE];
        if (used >= DOS_PATH_CAPACITY) return 2;
        memcpy(full_path, parent_path, used + 1);
        if (!append_short_path(full_path, &used, name83, 0)) return 2;
        if (dos_find_first(full_path, fib) == 0) {
            if (out_entry) {
                memset(out_entry, 0, 32);
                out_entry[11] = fib[14];
            }
            return 1;
        }
    }
    return 0;
}

/* Modo 8.3 (sem FAT16/LFN): o DOS nao guarda o nome longo, entao a pasta
   criada para um componente do ZIP so e reconhecida nesta execucao por esta
   tabela (pasta-mae + componente -> alias). Sem ela cada arquivo criava
   uma pasta nova (medido no openMSX, 2026-11-28). */
#define DIR_MAP_SIZE 8u
typedef struct { uint32_t key; uint8_t name83[11]; } DirMapEntry;
static DirMapEntry dir_map[DIR_MAP_SIZE];
static uint8_t dir_map_next;

static uint32_t dir_map_key(const char *parent_path, const uint16_t *component,
                            uint16_t units)
{
    uint32_t crc = zip_crc32_begin();
    crc = zip_crc32_update(crc, (const uint8_t *)parent_path,
                           (uint16_t)strlen(parent_path));
    crc = zip_crc32_update(crc, (const uint8_t *)component,
                           (uint16_t)(units * 2u));
    return zip_crc32_end(crc) | 1u; /* 0 = livre */
}

static uint8_t dir_map_find(uint32_t key, uint8_t name83[11])
{
    uint8_t i;
    for (i = 0; i < DIR_MAP_SIZE; ++i)
        if (dir_map[i].key == key) {
            memcpy(name83, dir_map[i].name83, 11);
            return 1;
        }
    return 0;
}

static void dir_map_add(uint32_t key, const uint8_t name83[11])
{
    dir_map[dir_map_next].key = key;
    memcpy(dir_map[dir_map_next].name83, name83, 11);
    dir_map_next = (uint8_t)((dir_map_next + 1u) % DIR_MAP_SIZE);
}

static uint8_t alias_exists(const uint8_t name83[11], void *opaque)
{
    AliasContext *context = (AliasContext *)opaque;
    /* Copia local: passar *context->directory (struct por valor vinda de
       ponteiro) direto deu status 0 para um nome que existe (medido, SDCC 4.6.4). */
    Fat16Directory directory = *context->directory;
    uint8_t status = target_find_short(context->target, directory,
                                       context->parent_path, name83, 0, 0);
    DIAG83("ex", name83, status);
    return (uint8_t)(status != 0);
}

uint8_t zip_target_init(ZipTarget *target, uint8_t drive)
{
    uint8_t major, secondary, revision;
    if (!target || drive > 7) return 1;
    memset(target, 0, sizeof(*target));
    target->drive = drive;
    target->nextor = dos_detect_nextor(&major, &secondary, &revision);
    if (target->nextor && fat16_mount_nextor(&target->volume, drive))
        target->fat16_lfn = 1;
    return 0;
}

static uint8_t make_full_path(const char *parent, const uint8_t name83[11],
                              char out[DOS_PATH_CAPACITY])
{
    uint16_t used = (uint16_t)strlen(parent);
    if (used >= DOS_PATH_CAPACITY) return 0;
    memcpy(out, parent, used + 1);
    return append_short_path(out, &used, name83, 0);
}

static uint8_t create_directory_component(ZipTarget *target,
                                          Fat16Directory *parent_directory,
                                          const char *parent_path,
                                          const uint16_t *component,
                                          uint16_t component_units,
                                          const uint8_t name83[11],
                                          Fat16Directory *child_directory)
{
    char path[DOS_PATH_CAPACITY];
    uint8_t entry[32], status, handle = 0xFF;
    uint8_t lfn_entries[VFAT_LFN_MAX_ENTRIES * VFAT_DIR_ENTRY_SIZE];
    uint8_t lfn_count = 0, needs_lfn;
    Fat16LfnReservation reservation;
    Fat16Slot short_slot;
    /* copia local: ver alias_exists (SDCC errava com *ponteiro por valor) */
    Fat16Directory parent = *parent_directory;

    if (!make_full_path(parent_path, name83, path)) return 1;
    status = target_find_short(target, parent, parent_path,
                               name83, entry, &short_slot);
    if (status == 1) {
        if (!(entry[11] & ATTR_DIRECTORY)) return 2;
        if (target->fat16_lfn &&
            !fat16_child_directory(entry, child_directory)) return 2;
        return 0;
    }
    if (status == 2) return 3;

    needs_lfn = (uint8_t)(target->fat16_lfn &&
        !zip_component_is_exact_short(component, component_units, name83));
    if (needs_lfn) {
        lfn_count = vfat_build_lfn(component, component_units, name83,
                                   lfn_entries);
        if (!lfn_count) return 4;
        if (!fat16_prepare_lfn(&target->volume, parent,
                               lfn_entries, lfn_count, &reservation,
                               &short_slot)) {
            warn_short_only(name83);
            needs_lfn = 0;
        }
    }
    status = dos_create(path, 0, ATTR_DIRECTORY, 1, &handle);
    if (status != 0) {
        if (needs_lfn) fat16_cancel_lfn(&target->volume, &reservation);
        return 5;
    }
    if (target->fat16_lfn) {
        if (needs_lfn) {
            if (!fat16_slot_matches(&target->volume, short_slot, name83)) {
                Fat16Slot found;
                DIAG83("dir", name83, 0x66);
                DIAGSLOT(&short_slot);
                if (fat16_find_short(&target->volume, parent,
                                     name83, entry, &found) == 1) DIAGSLOT(&found);
                fat16_cancel_lfn(&target->volume, &reservation);
                dos_delete(path);
                return 6;
            }
        }
        status = fat16_find_short(&target->volume, parent,
                                  name83, entry, &short_slot);
        if (status != 1) {
            DIAG83("dir2", name83, status);
            if (needs_lfn) fat16_cancel_lfn(&target->volume, &reservation);
            dos_delete(path);
            return 6;
        }
        if (needs_lfn) {
            if (!fat16_rewrite_lfn(&target->volume, lfn_entries, &reservation,
                                   name83, short_slot)) {
                fat16_cancel_lfn(&target->volume, &reservation);
                dos_delete(path);
                return 7;
            }
            fat16_commit_lfn(&reservation);
        }
        status = fat16_find_short(&target->volume, parent,
                                  name83, entry, 0);
        if (status != 1 || !fat16_child_directory(entry, child_directory))
            return 8;
    }
    return 0;
}

static uint8_t extract_file(ZipReader *reader, ZipTarget *target,
                            const ZipEntryInfo *entry,
                            const uint8_t *name,
                            Fat16Directory parent_directory,
                            const char *parent_path,
                            const uint16_t *component,
                            uint16_t component_units,
                            const uint8_t name83[11])
{
    char output_path[DOS_PATH_CAPACITY];
    uint8_t lfn_entries[VFAT_LFN_MAX_ENTRIES * VFAT_DIR_ENTRY_SIZE];
    uint8_t lfn_count = 0, needs_lfn, output_handle, error, status;
    uint8_t existing[32];
    Fat16Slot short_slot;
    Fat16LfnReservation reservation;
    uint32_t actual_size, actual_crc;

    status = target_find_short(target, parent_directory, parent_path,
                               name83, existing, &short_slot);
    if (status != 0) {
        DIAG83("file", name83, status);
        return 1;
    }
    if (!zip_reader_open_data(reader, entry, name)) return 2;
    if (!make_full_path(parent_path, name83, output_path)) return 3;

    needs_lfn = (uint8_t)(target->fat16_lfn &&
        !zip_component_is_exact_short(component, component_units, name83));
    if (needs_lfn) {
        lfn_count = vfat_build_lfn(component, component_units, name83,
                                   lfn_entries);
        if (!lfn_count) return 4;
        if (!fat16_prepare_lfn(&target->volume, parent_directory,
                               lfn_entries, lfn_count, &reservation,
                               &short_slot)) {
            warn_short_only(name83);
            needs_lfn = 0;
        }
    }

    error = dos_create(output_path, 2, 0, 1, &output_handle);
    if (error != 0) {
        if (needs_lfn) fat16_cancel_lfn(&target->volume, &reservation);
        return 5;
    }
    if (target->fat16_lfn) {
        if (needs_lfn) {
            if (!fat16_slot_matches(&target->volume, short_slot, name83)) {
                dos_close(output_handle);
                fat16_cancel_lfn(&target->volume, &reservation);
                dos_delete(output_path);
                return 6;
            }
        } else {
            status = fat16_find_short(&target->volume, parent_directory,
                                      name83, existing, &short_slot);
            if (status != 1) {
                dos_close(output_handle);
                dos_delete(output_path);
                return 6;
            }
        }
    }

    if (entry->method == 0) {
        status = zip_copy_stored(reader->handle, entry->compressed_size,
                                 output_handle, entry->uncompressed_size,
                                 entry->crc32, &actual_size, &actual_crc);
    } else if (entry->method == 8) {
        status = zip_inflate_raw(reader->handle, entry->compressed_size,
                                 output_handle, entry->uncompressed_size,
                                 entry->crc32, &actual_size, &actual_crc);
    } else {
        status = 0xFF;
    }
    error = dos_close(output_handle);
    if (status != 0 || error != 0) {
        if (needs_lfn) fat16_cancel_lfn(&target->volume, &reservation);
        dos_delete(output_path);
        return 7;
    }
    if (target->fat16_lfn && needs_lfn) {
        if (!fat16_rewrite_lfn(&target->volume, lfn_entries, &reservation,
                               name83, short_slot)) {
            fat16_cancel_lfn(&target->volume, &reservation);
            dos_delete(output_path);
            return 8;
        }
        fat16_commit_lfn(&reservation);
    }
    return 0;
}

uint8_t zip_extract_entry(ZipReader *reader, ZipTarget *target,
                          const ZipEntryInfo *entry,
                          const uint8_t *name)
{
    uint16_t cursor = 0, start, component_length, units;
    uint16_t component[VFAT_LFN_MAX_UNITS];
    Fat16Directory directory;
    char current_path[DOS_PATH_CAPACITY];
    uint16_t path_used = 0;
    uint8_t is_directory;

    if (!reader || !target || !entry || !name ||
        !zip_path_is_safe(name, entry->name_length)) return 1;
    is_directory = (uint8_t)(entry->is_directory ||
                             zip_path_is_directory(name, entry->name_length));
    current_path[0] = (char)('A' + target->drive);
    current_path[1] = ':';
    current_path[2] = '\\';
    current_path[3] = 0;
    path_used = 3;
    fat16_root_directory(&directory);

    for (;;) {
        uint8_t next, is_last, component_is_directory;
        uint16_t lookahead;
        uint32_t map_key = 0;
        uint8_t found = 0, status, name83[11], existing[32];
        Fat16Slot existing_slot;
        Fat16Directory child;
        AliasContext alias_context;

        next = zip_path_next_component(name, entry->name_length, &cursor,
                                       &start, &component_length);
        if (next == 0) return 2;
        if (next != 1 ||
            !vfat_decode_zip_name(name + start, component_length,
                                  entry->utf8_name, component, &units)) return 3;
        lookahead = cursor; /* depois do componente atual (era antes: o ultimo virava pasta) */
        while (lookahead < entry->name_length &&
               (name[lookahead] == '/' || name[lookahead] == '\\')) ++lookahead;
        is_last = (uint8_t)(lookahead >= entry->name_length);
        component_is_directory = (uint8_t)(!is_last || is_directory);

        if (target->fat16_lfn) {
            status = fat16_find_long(&target->volume, directory, component,
                                     units, existing, &existing_slot);
            if (status == 2) return 4;
            if (status == 1) {
                if (component_is_directory) {
                    if (!fat16_child_directory(existing, &child)) return 5;
                    memcpy(name83, existing, 11);
                    if (!append_short_path(current_path, &path_used,
                                           name83, 1)) return 6;
                    directory = child;
                    if (is_last) return 0;
                    continue;
                }
                return 7; /* Never overwrite a prior long-name entry. */
            }
        }

        if (zip_make_short_name(component, units, component_is_directory,
                                0, 0, name83) &&
            zip_component_maps_to_short(component, units, name83)) {
            status = target_find_short(target, directory, current_path,
                                       name83, existing, &existing_slot);
            if (status == 2) return 8;
            if (status == 1) {
                if (!component_is_directory ||
                    !(existing[11] & ATTR_DIRECTORY)) return 9;
                if (target->fat16_lfn &&
                    !fat16_child_directory(existing, &child)) return 10;
                if (!append_short_path(current_path, &path_used, name83, 1))
                    return 11;
                if (target->fat16_lfn) directory = child;
                if (is_last) return 0;
                continue;
            }
        }

        if (!target->fat16_lfn && component_is_directory) {
            map_key = dir_map_key(current_path, component, units);
            if (dir_map_find(map_key, name83)) {
                if (!append_short_path(current_path, &path_used, name83, 1))
                    return 11;
                if (is_last) return 0;
                continue;
            }
        }

        alias_context.target = target;
        alias_context.directory = &directory;
        alias_context.parent_path = current_path;
        if (!zip_make_short_name(component, units, component_is_directory,
                                 alias_exists, &alias_context, name83)) return 12;

        if (component_is_directory) {
            status = create_directory_component(target, &directory,
                        current_path, component, units, name83, &child);
            if (status != 0) return (uint8_t)(20 + status);
            if (!target->fat16_lfn) dir_map_add(map_key, name83);
            if (!append_short_path(current_path, &path_used, name83, 1))
                return 31;
            if (target->fat16_lfn) directory = child;
            if (is_last) return 0;
        } else {
            return extract_file(reader, target, entry, name, directory,
                                current_path, component, units, name83);
        }
    }
}
