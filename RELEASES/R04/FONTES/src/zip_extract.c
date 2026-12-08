#include "zip_extract.h"

#include "crc32.h"
#include "dos2_api.h"
#include "inflate.h"
#include "shortname.h"
#include "ui.h"
#include "vfat_lfn.h"
#include "zip_path.h"

#include <string.h>

#define DOS_PATH_CAPACITY ZX_PATH_CAPACITY

#ifdef UNZIP_DIAG
/* cronometros por fase (JIFFY), so na variante de diagnostico */
uint32_t zx_ph[8];
static uint16_t zx_t0;
#define PH_START() (zx_t0 = *(volatile uint16_t *)0xFC9E)
#define PH_END(n) (zx_ph[n] += (uint16_t)(*(volatile uint16_t *)0xFC9E - zx_t0))
#else
#define PH_START() ((void)0)
#define PH_END(n) ((void)0)
#endif
#define FIB_SIZE 64u
#define ATTR_DIRECTORY 0x10u

/* SDCC 4.6.4: passar *ponteiro como struct por valor gerou codigo errado
   (medido em 2026-11-28). Toda struct passada por valor sai de uma copia
   local. */

typedef struct {
    ZipTarget *target;
    Fat16Directory *directory;
    const char *parent_path;
} AliasContext;

/* ---- estado para a rotina de abort ---------------------------------------- */
static uint8_t ab_handle = 0xFF;
static char ab_path[DOS_PATH_CAPACITY];
static Fat16LfnReservation *ab_resv;
static ZipTarget *ab_target;

/* ajuste 14b: arquivos temporarios UNZ$TMP.nnn criados na pasta de destino
   para o DOS aumentar o diretorio (ver prepare_lfn_grow). */
static void tmp_release(void);
static uint8_t tmp_count;

void zip_extract_abort_cleanup(void)
{
    if (ab_handle != 0xFF) {
        uint8_t h = ab_handle;
        ab_handle = 0xFF;
        dos_close(h);
        dos_delete(ab_path);
        if (ab_resv && ab_target) fat16_cancel_lfn(&ab_target->volume, ab_resv);
    }
    ab_resv = 0;
    if (tmp_count) tmp_release();
}

/* ---- caminhos ----------------------------------------------------------- */
static uint8_t append_ascii(char *path, uint16_t *used, char ch)
{
    if (*used + 1 >= DOS_PATH_CAPACITY) return 0;
    path[(*used)++] = ch;
    path[*used] = 0;
    return 1;
}

static uint8_t short_to_ascii(const uint8_t name83[11], char *out,
                              uint8_t capacity)
{
    uint8_t base_length = 8, ext_length = 3, used = 0, i;
    while (base_length && name83[base_length - 1] == ' ') --base_length;
    while (ext_length && name83[8 + ext_length - 1] == ' ') --ext_length;
    if (base_length + (ext_length ? ext_length + 1 : 0) + 1 > capacity) return 0;
    for (i = 0; i < base_length; ++i) out[used++] = (char)name83[i];
    if (ext_length) {
        out[used++] = '.';
        for (i = 0; i < ext_length; ++i) out[used++] = (char)name83[8 + i];
    }
    out[used] = 0;
    return 1;
}

static uint8_t append_short_path(char *path, uint16_t *used,
                                 const uint8_t name83[11])
{
    char alias[16];
    uint8_t i;
    if (*used && path[*used - 1] != '\\')
        if (!append_ascii(path, used, '\\')) return 0;
    if (!short_to_ascii(name83, alias, sizeof(alias))) return 0;
    for (i = 0; alias[i]; ++i)
        if (!append_ascii(path, used, alias[i])) return 0;
    return 1;
}

static uint8_t make_full_path(const char *parent, const uint8_t name83[11],
                              char out[DOS_PATH_CAPACITY])
{
    uint16_t used = (uint16_t)strlen(parent);
    if (used >= DOS_PATH_CAPACITY) return 0;
    memcpy(out, parent, used + 1);
    return append_short_path(out, &used, name83);
}

/* "PIXELRAC" ou "README.TXT" -> 11 bytes com espacos; 0 se nao for 8.3 valido */
static uint8_t text_to_83(const char *s, uint8_t len, uint8_t name83[11])
{
    uint8_t i, n = 0, ext = 0, c;
    memset(name83, ' ', 11);
    if (len == 0) return 0;
    for (i = 0; i < len; ++i) {
        c = (uint8_t)s[i];
        if (c == '.') {
            if (ext || n == 0) return 0;
            ext = 1; n = 0; continue;
        }
        if (c >= 'a' && c <= 'z') c = (uint8_t)(c - 32);
        if (c <= ' ' || c == '*' || c == '?' || c == '/' || c == ':') return 0;
        if (!ext) { if (n >= 8) return 0; name83[n++] = c; }
        else { if (n >= 3) return 0; name83[8 + n++] = c; }
    }
    return 1;
}

/* ---- busca de nomes ----------------------------------------------------- */
static uint8_t target_find_short(ZipTarget *target, const Fat16Directory *dirp,
                                 const char *parent_path,
                                 const uint8_t name83[11],
                                 uint8_t out_entry[32], Fat16Slot *out_slot)
{
    if (target->fat16_lfn) {
        Fat16Directory d = *dirp;
        return fat16_find_short(&target->volume, d, name83, out_entry, out_slot);
    }
    {
        char full_path[DOS_PATH_CAPACITY];
        uint8_t fib[FIB_SIZE];
        if (!make_full_path(parent_path, name83, full_path)) return 2;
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

static uint8_t alias_exists(const uint8_t name83[11], void *opaque)
{
    AliasContext *context = (AliasContext *)opaque;
    uint8_t status = target_find_short(context->target, context->directory,
                                       context->parent_path, name83, 0, 0);
    return (uint8_t)(status != 0);
}

/* ---- pastas desta execucao (ajuste 11 e modo 8.3) ------------------------- */
/* chave = pasta-mae + componente; guarda o alias escolhido e a pasta-mae, para
   que duas pastas do ZIP com os mesmos 8 caracteres nao caiam no mesmo alias. */
#define DIR_MAP_SIZE 16u   /* 32 -> 16 para caber o buffer de saida de 2 KB */
typedef struct { uint32_t key, parent; uint8_t name83[11]; } DirMapEntry;
static DirMapEntry dir_map[DIR_MAP_SIZE];
static uint8_t dir_map_next;

static uint32_t text_crc(const char *s)
{
    return zip_crc32_end(zip_crc32_update(zip_crc32_begin(), (const uint8_t *)s,
                                          (uint16_t)strlen(s))) | 1u;
}

static uint32_t dir_map_key(uint32_t parent, const uint16_t *component, uint16_t units)
{
    uint32_t crc = zip_crc32_update(zip_crc32_begin(), (const uint8_t *)&parent, 4);
    crc = zip_crc32_update(crc, (const uint8_t *)component, (uint16_t)(units * 2u));
    return zip_crc32_end(crc) | 1u;
}

static uint8_t dir_map_find(uint32_t key, uint8_t name83[11])
{
    uint8_t i;
    for (i = 0; i < DIR_MAP_SIZE; ++i)
        if (dir_map[i].key == key) { memcpy(name83, dir_map[i].name83, 11); return 1; }
    return 0;
}

static uint8_t dir_map_taken(uint32_t parent, uint32_t key, const uint8_t name83[11])
{
    uint8_t i;
    for (i = 0; i < DIR_MAP_SIZE; ++i)
        if (dir_map[i].key && dir_map[i].key != key && dir_map[i].parent == parent &&
            memcmp(dir_map[i].name83, name83, 11) == 0) return 1;
    return 0;
}

static void dir_map_add(uint32_t key, uint32_t parent, const uint8_t name83[11])
{
    dir_map[dir_map_next].key = key;
    dir_map[dir_map_next].parent = parent;
    memcpy(dir_map[dir_map_next].name83, name83, 11);
    dir_map_next = (uint8_t)((dir_map_next + 1u) % DIR_MAP_SIZE);
}

/* ---- destino ------------------------------------------------------------ */
uint8_t zip_target_init(ZipTarget *target, uint8_t drive)
{
    uint8_t major, secondary, revision;
    if (!target || drive > 7) return 1;
    memset(target, 0, sizeof(*target));
    target->drive = drive;
    target->nextor = dos_detect_nextor(&major, &secondary, &revision);
    if (target->nextor && fat16_mount_nextor(&target->volume, drive))
        target->fat16_lfn = 1;
    fat16_root_directory(&target->base_dir);
    target->base_path[0] = (char)('A' + drive);
    target->base_path[1] = ':';
    target->base_path[2] = '\\';
    target->base_path[3] = 0;
    return 0;
}

uint8_t zip_target_set_base(ZipTarget *target, const char *spec)
{
    char full[DOS_PATH_CAPACITY], cwd[64];
    uint16_t used = 3, i = 0, start;
    Fat16Directory dir;

    /* spec sem a unidade ("B:" ja foi tirado por quem chamou) */
    full[0] = (char)('A' + target->drive); full[1] = ':'; full[2] = '\\'; full[3] = 0;
    if (spec[0] != '\\') {           /* relativo: comeca no diretorio atual */
        if (dos_get_cwd((uint8_t)(target->drive + 1), cwd) != 0) return 1;
        for (i = 0; cwd[i]; ++i) if (!append_ascii(full, &used, cwd[i])) return 2;
        if (i && spec[0] && !append_ascii(full, &used, '\\')) return 2;
        i = 0;
    } else {
        i = 1;
    }
    for (; spec[i]; ++i) {
        if (spec[i] == '/') { if (!append_ascii(full, &used, '\\')) return 2; }
        else if (!append_ascii(full, &used, spec[i])) return 2;
    }
    while (used > 3 && full[used - 1] == '\\') full[--used] = 0;

    /* anda pelos componentes: cria o que faltar e acha o cluster (FAT16) */
    fat16_root_directory(&dir);
    start = 3;
    while (start < used) {
        uint16_t end = start;
        uint8_t name83[11], entry[32], fib[FIB_SIZE];
        char save;
        while (end < used && full[end] != '\\') ++end;
        if (end - start == 1 && full[start] == '.') return 3;
        if (end - start == 2 && full[start] == '.' && full[start + 1] == '.') return 3;
        if (!text_to_83(full + start, (uint8_t)(end - start), name83)) return 4;
        save = full[end]; full[end] = 0;
        if (dos_find_first(full, fib) != 0) {
            uint8_t h;
            if (dos_create(full, 0, ATTR_DIRECTORY, 1, &h) != 0) return 5;
        } else if (!(fib[14] & ATTR_DIRECTORY)) {
            return 6;
        }
        full[end] = save;
        if (target->fat16_lfn) {
            Fat16Directory d = dir;
            if (fat16_find_short(&target->volume, d, name83, entry, 0) != 1 ||
                !fat16_child_directory(entry, &dir)) return 7;
        }
        start = (uint16_t)(end + 1);
    }
    memcpy(target->base_path, full, used + 1);
    target->base_dir = dir;
    return 0;
}

/* ---- criacao ------------------------------------------------------------ */
static void warn_short_only(ZipTarget *target)
{
    target->last_fallback = 1;
    /* Ajuste 05: sem espaco contiguo no diretorio: so o 8.3. A linha do item
       mostra "8.3" no /V; o resumo final conta. */
}

/* Ajuste 14b. Sem sequencia de entradas livres no diretorio, cria arquivos
   temporarios UNZ$TMP.nnn na pasta de destino: quando o cluster do diretorio
   enche, o DOS aloca outro e a sequencia aparece. Os temporarios ficam vivos
   ate o DOS criar o 8.3 do item (que cai logo depois do LFN reservado) e so
   entao sao apagados por tmp_release. Limite: TMP_MAX arquivos. */
#define TMP_MAX 128u
static char tmp_dir[DOS_PATH_CAPACITY];

static void tmp_name(uint8_t k, uint8_t name83[11])
{
    memcpy(name83, "UNZ$TMP    ", 11);
    name83[8] = (uint8_t)('0' + k / 100);
    name83[9] = (uint8_t)('0' + (k / 10) % 10);
    name83[10] = (uint8_t)('0' + k % 10);
}

static void tmp_release(void)
{
    uint8_t k, n83[11];
    char path[DOS_PATH_CAPACITY];
    for (k = 0; k < tmp_count; ++k) {
        tmp_name(k, n83);
        if (make_full_path(tmp_dir, n83, path)) dos_delete(path);
    }
    tmp_count = 0;
}

static uint8_t prepare_lfn_grow(ZipTarget *target, const Fat16Directory *dirp,
                                const char *parent_path,
                                const uint8_t *lfn_entries, uint8_t count,
                                Fat16LfnReservation *reservation,
                                Fat16Slot *short_slot)
{
    Fat16Directory parent = *dirp;
    uint8_t k, n83[11], h;
    char path[DOS_PATH_CAPACITY];

    if (fat16_prepare_lfn(&target->volume, parent, lfn_entries, count,
                          reservation, short_slot)) return 1;
    if (!parent_path || strlen(parent_path) + 1 > DOS_PATH_CAPACITY) return 0;
    strcpy(tmp_dir, parent_path);
    tmp_count = 0;
    for (k = 0; k < TMP_MAX; ++k) {
        tmp_name(k, n83);
        if (!make_full_path(parent_path, n83, path)) break;
        if (dos_create(path, 0, 0, 1, &h) != 0) break;
        dos_close(h);
        tmp_count = (uint8_t)(k + 1);
        if (fat16_prepare_lfn(&target->volume, parent, lfn_entries, count,
                              reservation, short_slot)) return 1;
    }
    tmp_release();
    return 0;
}

static uint8_t create_directory_component(ZipTarget *target,
                                          const Fat16Directory *parent_dirp,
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
    Fat16Directory parent = *parent_dirp;

    if (!make_full_path(parent_path, name83, path)) return 1;
    needs_lfn = (uint8_t)(target->fat16_lfn &&
        !zip_component_is_exact_short(component, component_units, name83));
    if (needs_lfn) {
        lfn_count = vfat_build_lfn(component, component_units, name83, lfn_entries);
        if (!lfn_count) return 4;
        if (!prepare_lfn_grow(target, parent_dirp, parent_path, lfn_entries, lfn_count,
                              &reservation, &short_slot)) {
            warn_short_only(target);
            needs_lfn = 0;
        }
    }
    status = dos_create(path, 0, ATTR_DIRECTORY, 1, &handle);
    tmp_release();
    if (status != 0) {
        if (needs_lfn) fat16_cancel_lfn(&target->volume, &reservation);
        return 5;
    }
    target->last_lfn = needs_lfn;
    if (target->fat16_lfn) {
        if (needs_lfn && !fat16_slot_matches(&target->volume, short_slot, name83)) {
            dos_delete(path);
            fat16_cancel_lfn(&target->volume, &reservation);
            return 6;
        }
        status = fat16_find_short(&target->volume, parent, name83, entry, &short_slot);
        if (status != 1) {
            dos_delete(path);
            if (needs_lfn) fat16_cancel_lfn(&target->volume, &reservation);
            return 6;
        }
        if (needs_lfn) {
            if (!fat16_rewrite_lfn(&target->volume, lfn_entries, &reservation,
                                   name83, short_slot)) {
                dos_delete(path);
                fat16_cancel_lfn(&target->volume, &reservation);
                return 7;
            }
            fat16_commit_lfn(&reservation);
        }
        status = fat16_find_short(&target->volume, parent, name83, entry, 0);
        if (status != 1 || !fat16_child_directory(entry, child_directory)) return 8;
    }
    return 0;
}

/* /O: apaga o arquivo existente (e, na FAT16, as entradas LFN dele) */
static uint8_t remove_existing(ZipTarget *target, const Fat16Directory *dirp,
                               const char *parent_path, const uint8_t name83[11],
                               const Fat16Slot *slotp, uint8_t have_slot)
{
    char path[DOS_PATH_CAPACITY];
    if (!make_full_path(parent_path, name83, path)) return 0;
    if (target->fat16_lfn && have_slot) {
        Fat16Directory d = *dirp;
        Fat16Slot s = *slotp;
        fat16_erase_lfn_before(&target->volume, d, s);
    }
    return (uint8_t)(dos_delete(path) == 0);
}

static void rel_path(ZipTarget *target, const char *current_path,
                     const uint8_t name83[11])
{
    uint16_t blen = (uint16_t)strlen(target->base_path), used;
    const char *p = current_path + blen;
    while (*p == '\\') ++p;
    used = (uint16_t)strlen(p);
    if (used >= DOS_PATH_CAPACITY) used = 0;
    memcpy(target->rel83, p, used);
    target->rel83[used] = 0;
    if (name83) {
        if (used && !append_ascii(target->rel83, &used, '\\')) return;
        append_short_path(target->rel83, &used, name83);
    }
}

static uint8_t extract_file(ZipReader *reader, ZipTarget *target,
                            const ZipEntryInfo *entry, const uint8_t *name,
                            const Fat16Directory *dirp, const char *parent_path,
                            const uint16_t *component, uint16_t component_units,
                            const uint8_t name83[11])
{
    char output_path[DOS_PATH_CAPACITY];
    uint8_t lfn_entries[VFAT_LFN_MAX_ENTRIES * VFAT_DIR_ENTRY_SIZE];
    uint8_t lfn_count = 0, needs_lfn, output_handle, error, status;
    uint8_t existing[32];
    Fat16Slot short_slot;
    Fat16LfnReservation reservation;
    uint32_t actual_size, actual_crc;
    Fat16Directory parent = *dirp;

    PH_START();
    status = target_find_short(target, dirp, parent_path, name83, existing, &short_slot);
    PH_END(0);
    if (status == 2) return 1;
    if (status == 1) {
        if (!target->overwrite || (existing[11] & ATTR_DIRECTORY)) return ZX_SKIP;
        if (!remove_existing(target, dirp, parent_path, name83, &short_slot, 1)) return 2;
    }
    if (!zip_reader_open_data(reader, entry, name)) return 3;
    if (!make_full_path(parent_path, name83, output_path)) return 3;

    needs_lfn = (uint8_t)(target->fat16_lfn &&
        !zip_component_is_exact_short(component, component_units, name83));
    if (needs_lfn) {
        lfn_count = vfat_build_lfn(component, component_units, name83, lfn_entries);
        if (!lfn_count) return 4;
        PH_START();
        if (!prepare_lfn_grow(target, dirp, parent_path, lfn_entries, lfn_count,
                              &reservation, &short_slot)) {
            warn_short_only(target);
            needs_lfn = 0;
        }
        PH_END(1);
    }

    PH_START();
    error = dos_create(output_path, 2, 0, 1, &output_handle);
    tmp_release();
    PH_END(2);
    if (error != 0) {
        if (needs_lfn) fat16_cancel_lfn(&target->volume, &reservation);
        return 5;
    }
    if (target->fat16_lfn) {
        if (needs_lfn) {
            if (!fat16_slot_matches(&target->volume, short_slot, name83)) {
                dos_close(output_handle);
                dos_delete(output_path);
                fat16_cancel_lfn(&target->volume, &reservation);
                return 6;
            }
        } else {
            status = fat16_find_short(&target->volume, parent, name83, existing, &short_slot);
            if (status != 1) {
                dos_close(output_handle);
                dos_delete(output_path);
                return 6;
            }
        }
    }

    /* daqui ate o fim dos dados, a rotina de abort sabe limpar */
    memcpy(ab_path, output_path, sizeof(ab_path));
    ab_resv = needs_lfn ? &reservation : 0;
    ab_target = target;
    ab_handle = output_handle;

    target->last_lfn = needs_lfn;
    rel_path(target, parent_path, name83);
    ui_item_start(entry, name, target->rel83, needs_lfn, 1);
    target->last_started = 1;

    PH_START();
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
    PH_END(3);
    ab_handle = 0xFF;
    PH_START();
    error = dos_close(output_handle);
    PH_END(4);
    if (status != 0 || error != 0) {
        dos_delete(output_path);
        if (needs_lfn) fat16_cancel_lfn(&target->volume, &reservation);
        ab_resv = 0;
        if (status == INF_RESULT_CRC) return ZX_BAD;
        if (status == INF_RESULT_ABORT) return ZX_STOP;
        return 7;
    }
    /* nao interrompe aqui: termina o nome longo antes de parar */
    PH_START();
    if (target->fat16_lfn && needs_lfn) {
        if (!fat16_rewrite_lfn(&target->volume, lfn_entries, &reservation,
                               name83, short_slot)) {
            dos_delete(output_path);
            fat16_cancel_lfn(&target->volume, &reservation);
            ab_resv = 0;
            return 8;
        }
        fat16_commit_lfn(&reservation);
    }
    PH_END(5);
    ab_resv = 0;
    return ZX_OK;
}

uint8_t zip_extract_entry(ZipReader *reader, ZipTarget *target,
                          const ZipEntryInfo *entry, const uint8_t *name)
{
    uint16_t cursor = 0, start, component_length, units;
    uint16_t component[VFAT_LFN_MAX_UNITS];
    Fat16Directory directory;
    char current_path[DOS_PATH_CAPACITY];
    uint16_t path_used;
    uint8_t is_directory;

    target->last_lfn = 0;
    target->last_fallback = 0;
    target->last_started = 0;
    target->rel83[0] = 0;
    if (!reader || !target || !entry || !name ||
        !zip_path_is_safe(name, entry->name_length)) return 1;
    is_directory = (uint8_t)(entry->is_directory ||
                             zip_path_is_directory(name, entry->name_length));
    path_used = (uint16_t)strlen(target->base_path);
    memcpy(current_path, target->base_path, path_used + 1);
    directory = target->base_dir;

    for (;;) {
        uint8_t next, is_last, component_is_directory;
        uint16_t lookahead, n;
        uint32_t parent_key, map_key;
        uint8_t status, name83[11], existing[32];
        Fat16Slot existing_slot;
        Fat16Directory child;
        AliasContext alias_context;

        next = zip_path_next_component(name, entry->name_length, &cursor,
                                       &start, &component_length);
        if (next == 0) return 2;
        if (next != 1 ||
            !vfat_decode_zip_name(name + start, component_length,
                                  entry->utf8_name, component, &units)) return 3;
        lookahead = cursor;
        while (lookahead < entry->name_length &&
               (name[lookahead] == '/' || name[lookahead] == '\\')) ++lookahead;
        is_last = (uint8_t)(lookahead >= entry->name_length);
        component_is_directory = (uint8_t)(!is_last || is_directory);
        parent_key = text_crc(current_path);
        map_key = dir_map_key(parent_key, component, units);

        /* 1) ja existe com este nome longo (FAT16) */
        if (target->fat16_lfn) {
            Fat16Directory d = directory;
            PH_START();
            status = fat16_find_long(&target->volume, d, component, units,
                                     existing, &existing_slot);
            PH_END(6);
            if (status == 2) return 4;
            if (status == 1) {
                memcpy(name83, existing, 11);
                if (component_is_directory) {
                    if (!fat16_child_directory(existing, &child)) return 5;
                    if (!append_short_path(current_path, &path_used, name83)) return 6;
                    directory = child;
                    if (is_last) { target->last_lfn = 1; rel_path(target, current_path, 0); return ZX_OK; }
                    continue;
                }
                if (!target->overwrite) return ZX_SKIP;
                if (!remove_existing(target, &directory, current_path, name83,
                                     &existing_slot, 1)) return 7;
                /* segue e grava de novo */
            }
        }

        /* 2) pasta ja escolhida nesta execucao */
        if (component_is_directory && dir_map_find(map_key, name83)) {
            if (target->fat16_lfn) {
                Fat16Directory d = directory;
                if (fat16_find_short(&target->volume, d, name83, existing, 0) != 1 ||
                    !fat16_child_directory(existing, &child)) return 10;
                directory = child;
            }
            if (!append_short_path(current_path, &path_used, name83)) return 11;
            if (is_last) { rel_path(target, current_path, 0); return ZX_OK; }
            continue;
        }

        if (component_is_directory) {
            /* 3) ajuste 11: nome truncado em 8; colisao -> extensao 001..999 */
            uint8_t reuse = 0;
            for (n = 0; n <= 999; ++n) {
                if (!zip_dir_short_candidate(component, units, n, name83)) return 12;
                if (dir_map_taken(parent_key, map_key, name83)) continue;
                status = target_find_short(target, &directory, current_path,
                                           name83, existing, &existing_slot);
                if (status == 2) return 8;
                if (status == 0) break;
                /* existe: no modo 8.3 uma pasta com esse nome e reaproveitada;
                   na FAT16 ela pertence a outro nome longo (o passo 1 falhou),
                   a nao ser que o nome do ZIP ja seja 8.3 exato */
                if ((existing[11] & ATTR_DIRECTORY) &&
                    (!target->fat16_lfn ||
                     zip_component_is_exact_short(component, units, name83))) {
                    reuse = 1;
                    break;
                }
            }
            if (n > 999) return 13;
            if (reuse) {
                if (target->fat16_lfn && !fat16_child_directory(existing, &child)) return 10;
            } else {
                status = create_directory_component(target, &directory, current_path,
                                                    component, units, name83, &child);
                if (status != 0) return (uint8_t)(20 + status);
            }
            dir_map_add(map_key, parent_key, name83);
            if (!append_short_path(current_path, &path_used, name83)) return 31;
            if (target->fat16_lfn) directory = child;
            if (is_last) { rel_path(target, current_path, 0); return ZX_OK; }
            continue;
        }

        /* 4) arquivo: nome 8.3 natural ou ~n */
        if (zip_make_short_name(component, units, 0, 0, 0, name83) &&
            zip_component_maps_to_short(component, units, name83)) {
            status = target_find_short(target, &directory, current_path,
                                       name83, existing, &existing_slot);
            if (status == 2) return 8;
            if (status == 1) {
                if (existing[11] & ATTR_DIRECTORY) return 9;
                return extract_file(reader, target, entry, name, &directory,
                                    current_path, component, units, name83);
            }
        }
        alias_context.target = target;
        alias_context.directory = &directory;
        alias_context.parent_path = current_path;
        PH_START();
        if (!zip_make_short_name(component, units, 0, alias_exists,
                                 &alias_context, name83)) return 12;
        PH_END(7);
        return extract_file(reader, target, entry, name, &directory,
                            current_path, component, units, name83);
    }
}
