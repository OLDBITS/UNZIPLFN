#include "zip_format.h"

#define SIG_EOCD_0 0x50
#define SIG_EOCD_1 0x4B
#define SIG_EOCD_2 0x05
#define SIG_EOCD_3 0x06
#define SIG_CENTRAL_0 0x50
#define SIG_CENTRAL_1 0x4B
#define SIG_CENTRAL_2 0x01
#define SIG_CENTRAL_3 0x02

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint8_t zip_validate_eocd(const uint8_t *p, uint32_t record_offset,
                          uint32_t archive_size, ZipArchiveInfo *out)
{
    uint16_t comment_length, entries_disk, entries_total;
    uint32_t central_size, central_offset;

    if (!p || !out || record_offset > archive_size ||
        archive_size - record_offset < ZIP_EOCD_MIN_SIZE) return 0;
    if (p[0] != SIG_EOCD_0 || p[1] != SIG_EOCD_1 ||
        p[2] != SIG_EOCD_2 || p[3] != SIG_EOCD_3) return 0;
    comment_length = le16(p + 20);
    if ((uint32_t)comment_length != archive_size - record_offset -
                                    ZIP_EOCD_MIN_SIZE) return 0;

    /* Classic single-volume ZIP only; ZIP64 sentinels are rejected. */
    if (le16(p + 4) != 0 || le16(p + 6) != 0) return 0;
    entries_disk = le16(p + 8);
    entries_total = le16(p + 10);
    if (entries_disk != entries_total || entries_total == 0xFFFFu) return 0;
    central_size = le32(p + 12);
    central_offset = le32(p + 16);
    if (central_size == 0xFFFFFFFFUL || central_offset == 0xFFFFFFFFUL)
        return 0;
    if (central_offset > record_offset ||
        central_size > record_offset - central_offset) return 0;

    out->entry_count = entries_total;
    out->central_size = central_size;
    out->central_offset = central_offset;
    out->eocd_offset = record_offset;
    return 1;
}

uint8_t zip_parse_central_header(const uint8_t *h,
                                 uint16_t header_length,
                                 ZipEntryInfo *out,
                                 uint32_t *record_length)
{
    uint16_t flags, method, name_length, extra_length, comment_length;
    uint16_t disk_start;
    uint32_t compressed_size, uncompressed_size, local_offset;
    uint32_t total_length;

    if (!h || !out || !record_length ||
        header_length < ZIP_CENTRAL_FIXED_SIZE) return 0;
    if (h[0] != SIG_CENTRAL_0 || h[1] != SIG_CENTRAL_1 ||
        h[2] != SIG_CENTRAL_2 || h[3] != SIG_CENTRAL_3) return 0;

    flags = le16(h + 8);
    method = le16(h + 10);
    compressed_size = le32(h + 20);
    uncompressed_size = le32(h + 24);
    name_length = le16(h + 28);
    extra_length = le16(h + 30);
    comment_length = le16(h + 32);
    disk_start = le16(h + 34);
    local_offset = le32(h + 42);

    if (disk_start != 0 || compressed_size == 0xFFFFFFFFUL ||
        uncompressed_size == 0xFFFFFFFFUL ||
        local_offset == 0xFFFFFFFFUL) return 0;
    if (method != 0 && method != 8) return 0;

    /* Reject encryption, patched data, strong encryption and masked headers. */
    if (flags & 0x2061u) return 0;
    /* Only STORE/DEFLATE options, data-descriptor, and UTF-8 are accepted. */
    if (method == 0 && (flags & (uint16_t)~0x0808u)) return 0;
    if (method == 8 && (flags & (uint16_t)~0x080Eu)) return 0;

    total_length = (uint32_t)ZIP_CENTRAL_FIXED_SIZE + name_length +
                   extra_length + comment_length;
    out->flags = flags;
    out->method = method;
    out->crc32 = le32(h + 16);
    out->compressed_size = compressed_size;
    out->uncompressed_size = uncompressed_size;
    out->name_length = name_length;
    out->extra_length = extra_length;
    out->comment_length = comment_length;
    out->local_header_offset = local_offset;
    out->is_directory = 0;
    out->utf8_name = ((flags & 0x0800u) != 0);
    out->dos_time = le16(h + 12);
    out->dos_date = le16(h + 14);
    *record_length = total_length;
    return 1;
}
