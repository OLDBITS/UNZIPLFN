#include "fat16_lfn.h"

#include "dos2_api.h"

#include <string.h>

#define SECTOR_SIZE 512u
#define ENTRIES_PER_SECTOR 16u
#define FAT16_EOC_MIN 0xFFF8u

typedef struct {
    Fat16Directory directory;
    uint16_t cluster;
    uint32_t slot_in_cluster;
    uint32_t root_slot;
    uint32_t traversed_clusters;
} DirectoryIterator;

/* Buffer de setor na area de dados (regiao baixa). Em 2026-11-28 o defeito
   de leitura era a checagem de 55AA, nao o endereco (ver fat16_mount_nextor). */
static uint8_t sector_cache[SECTOR_SIZE];
void win_release(void);
static uint8_t sector_cache_valid;
static uint8_t sector_cache_drive;
static uint32_t sector_cache_number;

static uint16_t read16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint8_t read_sector(Fat16Volume *volume, uint32_t sector)
{
    win_release(); /* sector_cache esta na pagina 2 */
    if (sector_cache_valid && sector_cache_drive == volume->drive &&
        sector_cache_number == sector) return 1;
    if (dos_raw_read(1, volume->drive, sector, 1, sector_cache) != 0) {
        sector_cache_valid = 0;
        return 0;
    }
    sector_cache_number = sector;
    sector_cache_drive = volume->drive;
    sector_cache_valid = 1;
    return 1;
}

/* Coerencia com os buffers do DOS (ajuste 12, 2026-11-29; antes cada
   operacao fazia _FLUSH com descarte e o HD ficava 2x mais lento que o UNKAGO):
   - antes de LER setores direto: so se o DOS gravou algo (dos_dirty), um
     _FLUSH SEM descarte, e o nosso cache e jogado fora;
   - depois de GRAVAR setores direto: um _FLUSH COM descarte no fim da
     operacao (publish), para o DOS nao usar uma copia velha. */
static uint8_t sync_drive;
static uint8_t raw_written;
static uint8_t sync_dos(void)
{
    if (!dos_dirty) return 1;
    sector_cache_valid = 0;
    return (uint8_t)(dos_flush_only(sync_drive) == 0);
}
static void publish(void)
{
    if (!raw_written) return;
    raw_written = 0;
    dos_flush_buffers(sync_drive);
}

static uint8_t write_sector(Fat16Volume *volume, uint32_t sector)
{
    uint8_t result;
    result = dos_raw_write(volume->drive, sector, 1, sector_cache);
    raw_written = 1;
    if (result != 0) sector_cache_valid = 0;
    return result == 0;
}

uint8_t fat16_mount_nextor(Fat16Volume *volume, uint8_t drive)
{
    uint16_t bytes_per_sector, reserved, fat16_size, total16;
    uint32_t total32, root_bytes, data_sectors, fat_capacity;
    uint8_t spc, fats;

    if (!volume || drive > 7) return 0;
    volume->drive = drive;
    sync_drive = drive;
    sector_cache_valid = 0;
    if (!read_sector(volume, 0)) return 0;
    bytes_per_sector = read16(sector_cache + 11);
    spc = sector_cache[13];
    reserved = read16(sector_cache + 14);
    fats = sector_cache[16];
    volume->root_entries = read16(sector_cache + 17);
    total16 = read16(sector_cache + 19);
    fat16_size = read16(sector_cache + 22);
    total32 = read32(sector_cache + 32);
    /* Nao exigir 55h AAh: o setor de boot de particao criado pelo Nextor
       (medido no hd4gmsx.dsk, LBA 1) tem zeros em 510-511. Exige-se o salto
       inicial (EBh/E9h) e um BPB coerente. */
    if ((sector_cache[0] != 0xEB && sector_cache[0] != 0xE9) ||
        bytes_per_sector != SECTOR_SIZE || spc == 0 ||
        (spc & (uint8_t)(spc - 1)) != 0 || reserved == 0 ||
        fats == 0 || volume->root_entries == 0 || fat16_size == 0) return 0;
    if (total16 != 0) total32 = total16;
    if (total32 == 0) return 0;

    volume->drive = drive;
    volume->sectors_per_cluster = spc;
    volume->fat_count = fats;
    volume->total_sectors = total32;
    volume->fat_start = reserved;
    volume->fat_sectors = fat16_size;
    root_bytes = (uint32_t)volume->root_entries * 32UL;
    volume->root_sectors = (root_bytes + (SECTOR_SIZE - 1)) / SECTOR_SIZE;
    volume->root_start = volume->fat_start +
                         ((uint32_t)fats * volume->fat_sectors);
    volume->data_start = volume->root_start + volume->root_sectors;
    if (volume->data_start >= total32) return 0;
    data_sectors = total32 - volume->data_start;
    volume->cluster_count = data_sectors / spc;
    fat_capacity = (volume->fat_sectors * SECTOR_SIZE) / 2UL;
    if (volume->cluster_count < 4085UL || volume->cluster_count > 65524UL ||
        fat_capacity < volume->cluster_count + 2UL) return 0;
    return 1;
}

void fat16_root_directory(Fat16Directory *directory)
{
    if (!directory) return;
    directory->cluster = 0;
    directory->is_root = 1;
}

static uint8_t iterator_begin(Fat16Volume *volume, Fat16Directory directory,
                              DirectoryIterator *iterator)
{
    if (!volume || !iterator) return 0;
    iterator->directory = directory;
    iterator->cluster = directory.cluster;
    iterator->slot_in_cluster = 0;
    iterator->root_slot = 0;
    iterator->traversed_clusters = 0;
    if (!directory.is_root &&
        (directory.cluster < 2 || directory.cluster > volume->cluster_count + 1))
        return 0;
    return 1;
}

static uint8_t next_cluster(Fat16Volume *volume, uint16_t current,
                            uint16_t *next)
{
    uint32_t byte_offset = (uint32_t)current * 2UL;
    uint32_t sector = volume->fat_start + byte_offset / SECTOR_SIZE;
    uint16_t offset = (uint16_t)(byte_offset % SECTOR_SIZE);
    uint16_t value;
    if (current < 2 || current > volume->cluster_count + 1 ||
        !read_sector(volume, sector)) return 0;
    value = read16(sector_cache + offset);
    if (value >= FAT16_EOC_MIN) return 0;
    if (value < 2 || value > volume->cluster_count + 1) return 0;
    *next = value;
    return 1;
}

static uint8_t iterator_next(Fat16Volume *volume,
                             DirectoryIterator *iterator,
                             Fat16Slot *slot)
{
    uint32_t slots_per_cluster =
        (uint32_t)volume->sectors_per_cluster * ENTRIES_PER_SECTOR;
    uint16_t next;

    if (iterator->directory.is_root) {
        if (iterator->root_slot >= volume->root_entries) return 0;
        slot->sector = volume->root_start +
                       iterator->root_slot / ENTRIES_PER_SECTOR;
        slot->index = (uint8_t)(iterator->root_slot % ENTRIES_PER_SECTOR);
        ++iterator->root_slot;
        return 1;
    }

    if (iterator->slot_in_cluster >= slots_per_cluster) {
        if (++iterator->traversed_clusters > volume->cluster_count ||
            !next_cluster(volume, iterator->cluster, &next)) return 0;
        iterator->cluster = next;
        iterator->slot_in_cluster = 0;
    }
    slot->sector = volume->data_start +
                   ((uint32_t)iterator->cluster - 2UL) *
                       volume->sectors_per_cluster +
                   iterator->slot_in_cluster / ENTRIES_PER_SECTOR;
    slot->index = (uint8_t)(iterator->slot_in_cluster % ENTRIES_PER_SECTOR);
    ++iterator->slot_in_cluster;
    return 1;
}

static uint8_t read_slot(Fat16Volume *volume, Fat16Slot slot, uint8_t out[32])
{
    if (slot.index >= ENTRIES_PER_SECTOR || !read_sector(volume, slot.sector))
        return 0;
    memcpy(out, sector_cache + (uint16_t)slot.index * 32u, 32);
    return 1;
}

static uint16_t lfn_unit(const uint8_t entry[32], uint8_t index)
{
    static const uint8_t offsets[13] = {
        1,3,5,7,9,14,16,18,20,22,24,28,30
    };
    uint8_t offset = offsets[index];
    return read16(entry + offset);
}

static uint16_t fold_lfn_unit(uint16_t ch)
{
    if (ch >= 'a' && ch <= 'z') return (uint16_t)(ch - ('a' - 'A'));
    return ch;
}

static uint8_t lfn_equals(const uint16_t *left, uint16_t left_length,
                          const uint16_t *right, uint16_t right_length)
{
    uint16_t i;
    if (left_length != right_length) return 0;
    for (i = 0; i < left_length; ++i)
        if (fold_lfn_unit(left[i]) != fold_lfn_unit(right[i])) return 0;
    return 1;
}

uint8_t fat16_find_long(Fat16Volume *volume, Fat16Directory directory,
                        const uint16_t *name, uint16_t name_units,
                        uint8_t out_entry[32], Fat16Slot *out_slot)
{
    DirectoryIterator iterator;
    Fat16Slot slot;
    uint8_t entry[32], active = 0, expected = 0, checksum = 0, count = 0;
    uint16_t assembled[VFAT_LFN_MAX_UNITS];

    if (!name || name_units == 0 || name_units > VFAT_LFN_MAX_UNITS ||
        !iterator_begin(volume, directory, &iterator)) return 2;
    if (!sync_dos()) return 2;
    while (iterator_next(volume, &iterator, &slot)) {
        uint8_t ordinal;
        if (!read_slot(volume, slot, entry)) return 2;
        if (entry[0] == 0) return 0;
        if (entry[0] == 0xE5) {
            active = 0;
            continue;
        }
        if (entry[11] == 0x0F) {
            ordinal = (uint8_t)(entry[0] & 0x1F);
            if (entry[12] != 0 || read16(entry + 26) != 0 ||
                ordinal == 0 || ordinal > VFAT_LFN_MAX_ENTRIES) {
                active = 0;
                continue;
            }
            if (entry[0] & 0x40) {
                active = 1;
                count = ordinal;
                expected = ordinal;
                checksum = entry[13];
            }
            if (!active || ordinal != expected || entry[13] != checksum) {
                active = 0;
                continue;
            }
            {
                uint8_t j;
                uint16_t base = (uint16_t)(ordinal - 1) * 13;
                for (j = 0; j < 13; ++j)
                    assembled[base + j] = lfn_unit(entry, j);
            }
            expected = (uint8_t)(ordinal - 1);
            continue;
        }

        if (active && expected == 0 &&
            checksum == vfat_short_name_checksum(entry)) {
            uint16_t max_units = (uint16_t)count * 13;
            uint16_t actual_units = max_units;
            uint16_t i;
            for (i = 0; i < max_units; ++i) {
                if (assembled[i] == 0 || assembled[i] == 0xFFFF) {
                    actual_units = i;
                    break;
                }
            }
            if (lfn_equals(assembled, actual_units, name, name_units)) {
                if (out_entry) memcpy(out_entry, entry, 32);
                if (out_slot) *out_slot = slot;
                return 1;
            }
        }
        active = 0;
    }
    return 0;
}

static uint8_t write_slot(Fat16Volume *volume, Fat16Slot slot,
                          const uint8_t entry[32])
{
    if (slot.index >= ENTRIES_PER_SECTOR || !read_sector(volume, slot.sector))
        return 0;
    memcpy(sector_cache + (uint16_t)slot.index * 32u, entry, 32);
    return write_sector(volume, slot.sector);
}

uint8_t fat16_find_short(Fat16Volume *volume, Fat16Directory directory,
                         const uint8_t name83[11], uint8_t out_entry[32],
                         Fat16Slot *out_slot)
{
    DirectoryIterator iterator;
    Fat16Slot slot;
    uint8_t entry[32];

    if (!name83 || !iterator_begin(volume, directory, &iterator)) return 2;
    if (!sync_dos()) return 2;
    while (iterator_next(volume, &iterator, &slot)) {
        if (!read_slot(volume, slot, entry)) return 2;
        if (entry[0] == 0) return 0;
        if (entry[0] == 0xE5 || entry[11] == 0x0F || (entry[11] & 0x08))
            continue;
        if (memcmp(entry, name83, 11) == 0) {
            if (out_entry) memcpy(out_entry, entry, 32);
            if (out_slot) *out_slot = slot;
            return 1;
        }
    }
    return 0;
}

uint8_t fat16_child_directory(const uint8_t entry[32],
                              Fat16Directory *child)
{
    uint16_t cluster;
    if (!entry || !child || !(entry[11] & 0x10) || entry[0] == 0 ||
        entry[0] == 0xE5) return 0;
    cluster = read16(entry + 26);
    if (cluster < 2) return 0;
    child->cluster = cluster;
    child->is_root = 0;
    return 1;
}

static uint8_t slot_is_free(const uint8_t entry[32], uint8_t after_end)
{
    return (uint8_t)(after_end || entry[0] == 0 || entry[0] == 0xE5);
}

static uint8_t fat16_prepare_lfn_raw(Fat16Volume *volume, Fat16Directory directory,
                          const uint8_t *lfn_entries, uint8_t count,
                          Fat16LfnReservation *reservation,
                          Fat16Slot *short_slot)
{
    DirectoryIterator iterator;
    Fat16Slot slot;
    uint8_t entry[32], after_end = 0, found = 0, i, written = 0;
    uint8_t needed;

    if (!volume || !lfn_entries || !reservation || !short_slot ||
        count == 0 || count > VFAT_LFN_MAX_ENTRIES ||
        !iterator_begin(volume, directory, &iterator)) return 0;
    if (!sync_dos()) return 0;
    memset(reservation, 0, sizeof(*reservation));
    needed = (uint8_t)(count + 1);

    /* Ajuste 14a: procura N+1 entradas livres CONSECUTIVAS a partir do primeiro
       buraco. Antes, o programa so olhava o primeiro buraco e, se o nome longo
       nao coubesse ali, caia no 8.3 (caso medido com HOLE, 2026-11-29). */
    while (!found) {
        uint8_t k, run_ok = 1;
        DirectoryIterator probe;
        if (!iterator_next(volume, &iterator, &slot)) return 0;
        if (!read_slot(volume, slot, entry)) return 0;
        if (entry[0] != 0 && entry[0] != 0xE5) continue;
        /* testa a sequencia a partir deste slot, numa copia do iterador */
        probe = iterator;
        reservation->slots[0] = slot;
        memcpy(reservation->original, entry, 32);
        after_end = (uint8_t)(entry[0] == 0);
        for (k = 1; k < needed; ++k) {
            if (!iterator_next(volume, &probe, &slot)) { run_ok = 0; break; }
            if (!read_slot(volume, slot, entry)) return 0;
            if (!slot_is_free(entry, after_end)) { run_ok = 0; break; }
            reservation->slots[k] = slot;
            if (k < count) memcpy(reservation->original + (uint16_t)k * 32u, entry, 32);
            if (entry[0] == 0) after_end = 1;
        }
        if (run_ok) { found = 1; iterator = probe; break; }
        /* sequencia curta: a procura continua depois deste slot */
    }

    reservation->count = count;
    reservation->active = 1;
    for (i = 0; i < count; ++i) {
        if (!write_slot(volume, reservation->slots[i],
                        lfn_entries + (uint16_t)i * 32u)) {
            written = (uint8_t)(i + 1);
            while (written != 0) {
                --written;
                write_slot(volume, reservation->slots[written],
                           reservation->original + (uint16_t)written * 32u);
            }
            reservation->active = 0;
            return 0;
        }
    }
    *short_slot = reservation->slots[count];
    return 1;
}

static void fat16_cancel_lfn_raw(Fat16Volume *volume,
                      Fat16LfnReservation *reservation)
{
    uint8_t i;
    if (!volume || !reservation || !reservation->active) return;
    sync_dos();
    /* Restaura o conteudo original (00h fica 00h: o que vem depois do fim do
       diretorio pode ter lixo antigo, que um E5h exporia). Quem chama TEM de
       apagar o arquivo (dos_delete) ANTES: se o 00h voltasse com a entrada
       8.3 ainda viva depois dele, ela ficaria escondida do DOS e os clusters
       perdidos (medido em 2026-11-29). */
    for (i = 0; i < reservation->count; ++i)
        write_slot(volume, reservation->slots[i],
                   reservation->original + (uint16_t)i * 32u);
    reservation->active = 0;
}

static uint8_t fat16_rewrite_lfn_raw(Fat16Volume *volume, const uint8_t *lfn_entries,
                          Fat16LfnReservation *reservation,
                          const uint8_t name83[11], Fat16Slot short_slot)
{
    uint8_t i;
    if (!volume || !lfn_entries || !reservation || !reservation->active ||
        !name83 || !fat16_slot_matches(volume, short_slot, name83)) return 0;
    if (!sync_dos()) return 0;
    for (i = 0; i < reservation->count; ++i) {
        if (!write_slot(volume, reservation->slots[i],
                        lfn_entries + (uint16_t)i * 32u)) return 0;
    }
    return fat16_slot_matches(volume, short_slot, name83);
}

void fat16_commit_lfn(Fat16LfnReservation *reservation)
{
    if (reservation) reservation->active = 0;
}

/* /O: marca E5 nas entradas LFN que ficam logo antes da entrada 8.3 em
   short_slot (antes de o DOS apagar o arquivo pelo nome 8.3). */
static uint8_t fat16_erase_lfn_before_raw(Fat16Volume *volume, Fat16Directory directory,
                               Fat16Slot short_slot)
{
    DirectoryIterator iterator;
    Fat16Slot slot, run[VFAT_LFN_MAX_ENTRIES];
    uint8_t entry[32], n = 0, i;

    if (!iterator_begin(volume, directory, &iterator)) return 0;
    if (!sync_dos()) return 0;
    while (iterator_next(volume, &iterator, &slot)) {
        if (!read_slot(volume, slot, entry)) return 0;
        if (entry[0] == 0) return 0;
        if (slot.sector == short_slot.sector && slot.index == short_slot.index) {
            for (i = 0; i < n; ++i) {
                if (!read_slot(volume, run[i], entry)) return 0;
                entry[0] = 0xE5;
                if (!write_slot(volume, run[i], entry)) return 0;
            }
            return 1;
        }
        if (entry[0] != 0xE5 && entry[11] == 0x0F) {
            if (n < VFAT_LFN_MAX_ENTRIES) run[n++] = slot;
        } else {
            n = 0;
        }
    }
    return 0;
}

uint8_t fat16_slot_matches(Fat16Volume *volume, Fat16Slot slot,
                           const uint8_t name83[11])
{
    uint8_t entry[32];
    if (!sync_dos()) return 0;
    if (!name83 || !read_slot(volume, slot, entry)) return 0;
    return (uint8_t)(memcmp(entry, name83, 11) == 0);
}

/* versoes publicas: gravam e depois publicam para o DOS (um _FLUSH so) */
uint8_t fat16_prepare_lfn(Fat16Volume *volume, Fat16Directory directory,
                          const uint8_t *lfn_entries, uint8_t count,
                          Fat16LfnReservation *reservation, Fat16Slot *short_slot)
{
    uint8_t r = fat16_prepare_lfn_raw(volume, directory, lfn_entries, count,
                                      reservation, short_slot);
    publish();
    return r;
}

void fat16_cancel_lfn(Fat16Volume *volume, Fat16LfnReservation *reservation)
{
    fat16_cancel_lfn_raw(volume, reservation);
    publish();
}

uint8_t fat16_rewrite_lfn(Fat16Volume *volume, const uint8_t *lfn_entries,
                          Fat16LfnReservation *reservation,
                          const uint8_t name83[11], Fat16Slot short_slot)
{
    uint8_t r = fat16_rewrite_lfn_raw(volume, lfn_entries, reservation, name83, short_slot);
    publish();
    return r;
}

uint8_t fat16_erase_lfn_before(Fat16Volume *volume, Fat16Directory directory,
                               Fat16Slot short_slot)
{
    uint8_t r = fat16_erase_lfn_before_raw(volume, directory, short_slot);
    publish();
    return r;
}