#include "zip_reader.h"

#include "dos2_api.h"
#include "zip_path.h"

#include <string.h>

#define READ_BUFFER_SIZE 512u

static uint8_t scan_buffer[READ_BUFFER_SIZE];
static uint8_t eocd_record[ZIP_EOCD_MIN_SIZE];
static uint8_t central_header[ZIP_CENTRAL_FIXED_SIZE];
static uint8_t local_header[30];

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint8_t read_exact(uint8_t handle, void *buffer, uint16_t length)
{
    uint8_t error = 0;
    uint16_t actual = dos_read(handle, buffer, length, &error);
    return (uint8_t)(error == 0 && actual == length);
}

static uint8_t seek_absolute(uint8_t handle, uint32_t target,
                             uint32_t file_size)
{
    uint8_t method;
    uint32_t offset, actual;
    if (target > file_size) return 0;
    if (target <= 0x7FFFFFFFUL) {
        method = 0;
        offset = target;
    } else {
        uint32_t distance = file_size - target;
        if (distance > 0x7FFFFFFFUL) return 0;
        method = 2;
        offset = (uint32_t)(0UL - distance);
    }
    if (dos_seek(handle, method, offset, &actual) != 0) return 0;
    return (uint8_t)(actual == target);
}

static uint8_t read_eocd(uint8_t handle, uint32_t offset,
                         uint32_t file_size, ZipArchiveInfo *archive)
{
    if (!seek_absolute(handle, offset, file_size) ||
        !read_exact(handle, eocd_record, ZIP_EOCD_MIN_SIZE)) return 0;
    return zip_validate_eocd(eocd_record, offset, file_size, archive);
}

static uint8_t find_eocd(uint8_t handle, uint32_t file_size,
                         ZipArchiveInfo *archive)
{
    uint32_t earliest, end = file_size;
    uint8_t carry[3], carry_length = 0;
    uint32_t carry_offset = 0;

    if (file_size < ZIP_EOCD_MIN_SIZE) return 0;
    earliest = (file_size > ZIP_EOCD_MAX_SEARCH)
             ? file_size - ZIP_EOCD_MAX_SEARCH : 0;

    while (end > earliest) {
        uint32_t start;
        uint16_t length, i;
        uint16_t requested;
        uint8_t joined[READ_BUFFER_SIZE + 3];

        length = (uint16_t)((end - earliest > READ_BUFFER_SIZE)
                          ? READ_BUFFER_SIZE : (end - earliest));
        start = end - length;
        if (!seek_absolute(handle, start, file_size) ||
            !read_exact(handle, scan_buffer, length)) return 0;
        memcpy(joined, scan_buffer, length);
        if (carry_length && carry_offset == end) {
            memcpy(joined + length, carry, carry_length);
        } else {
            carry_length = 0;
        }
        requested = (uint16_t)(length + carry_length);
        if (requested >= 4) {
            i = (uint16_t)(requested - 4);
            for (;;) {
                if (joined[i] == 0x50 && joined[i + 1] == 0x4B &&
                    joined[i + 2] == 0x05 && joined[i + 3] == 0x06) {
                    uint32_t candidate = start + i;
                    if (candidate >= earliest &&
                        read_eocd(handle, candidate, file_size, archive))
                        return 1;
                }
                if (i == 0) break;
                --i;
            }
        }
        carry_length = (uint8_t)((length > 3) ? 3 : length);
        memcpy(carry, scan_buffer, carry_length);
        carry_offset = start;
        end = start;
    }
    return 0;
}

uint8_t zip_reader_open(ZipReader *reader, const char *path)
{
    uint8_t handle, error;
    uint32_t file_size;

    if (!reader || !path) return 1;
    error = dos_open(path, 1, &handle); /* bit 0: read-only */
    if (error != 0) return error;
    if (dos_seek(handle, 2, 0, &file_size) != 0 || file_size == 0 ||
        !find_eocd(handle, file_size, &reader->archive)) {
        dos_close(handle);
        return 2;
    }
    reader->handle = handle;
    reader->size = file_size;
    reader->central_cursor = reader->archive.central_offset;
    reader->central_end = reader->archive.central_offset +
                          reader->archive.central_size;
    reader->entries_left = reader->archive.entry_count;
    return 0;
}

void zip_reader_rewind(ZipReader *reader)
{
    reader->central_cursor = reader->archive.central_offset;
    reader->entries_left = reader->archive.entry_count;
}

uint8_t zip_reader_next(ZipReader *reader, ZipEntryInfo *entry,
                        uint8_t name[ZIP_NAME_BUFFER_SIZE])
{
    uint32_t record_length;
    uint32_t next_cursor;
    if (!reader || !entry || !name) return 2;
    if (reader->entries_left == 0) return 0;
    if (reader->central_cursor > reader->central_end ||
        reader->central_end - reader->central_cursor < ZIP_CENTRAL_FIXED_SIZE ||
        !seek_absolute(reader->handle, reader->central_cursor, reader->size) ||
        !read_exact(reader->handle, central_header, ZIP_CENTRAL_FIXED_SIZE))
        return 2;
    if (!zip_parse_central_header(central_header, ZIP_CENTRAL_FIXED_SIZE,
                                  entry, &record_length)) return 2;
    if (entry->name_length == 0 || entry->name_length > ZIP_NAME_BUFFER_SIZE ||
        record_length > reader->central_end - reader->central_cursor)
        return 2;
    if (!read_exact(reader->handle, name, entry->name_length)) return 2;
    entry->is_directory = (uint8_t)(name[entry->name_length - 1] == '/' ||
                                    name[entry->name_length - 1] == '\\');
    if (!zip_path_is_safe(name, entry->name_length)) return 2;
    next_cursor = reader->central_cursor + record_length;
    if (next_cursor < reader->central_cursor || next_cursor > reader->central_end)
        return 2;
    reader->central_cursor = next_cursor;
    --reader->entries_left;
    return 1;
}

uint8_t zip_reader_open_data(ZipReader *reader, const ZipEntryInfo *entry,
                             const uint8_t *central_name)
{
    uint32_t data_offset, data_end;
    uint16_t name_length, extra_length;

    if (!reader || !entry || !central_name ||
        entry->local_header_offset > reader->size ||
        !seek_absolute(reader->handle, entry->local_header_offset, reader->size) ||
        !read_exact(reader->handle, local_header, sizeof(local_header))) return 0;
    if (local_header[0] != 0x50 || local_header[1] != 0x4B ||
        local_header[2] != 0x03 || local_header[3] != 0x04) return 0;
    if (get16(local_header + 6) != entry->flags ||
        get16(local_header + 8) != entry->method) return 0;
    name_length = get16(local_header + 26);
    extra_length = get16(local_header + 28);
    if (name_length != entry->name_length || name_length > ZIP_NAME_BUFFER_SIZE)
        return 0;
    {   /* compara o nome local com o central em pedacos (sem buffer proprio) */
        uint16_t done = 0;
        while (done < name_length) {
            uint16_t n = (uint16_t)(name_length - done);
            if (n > READ_BUFFER_SIZE) n = READ_BUFFER_SIZE;
            if (!read_exact(reader->handle, scan_buffer, n) ||
                memcmp(scan_buffer, central_name + done, n) != 0) return 0;
            done = (uint16_t)(done + n);
        }
    }
    if (!(entry->flags & 0x0008u) &&
        (get32(local_header + 14) != entry->crc32 ||
         get32(local_header + 18) != entry->compressed_size ||
         get32(local_header + 22) != entry->uncompressed_size)) return 0;
    data_offset = entry->local_header_offset + 30UL + name_length + extra_length;
    if (data_offset < entry->local_header_offset) return 0;
    data_end = data_offset + entry->compressed_size;
    if (data_end < data_offset || data_end > reader->archive.central_offset)
        return 0;
    return seek_absolute(reader->handle, data_offset, reader->size);
}
