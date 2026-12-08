#include "dos2_api.h"
#include "zip_extract.h"
#include "zip_reader.h"

#include <stdint.h>
#include <string.h>

static char archive_path[128];
static char output_drive_text[4];
static const char usage_text[] =
    "UNZIPLFN - ZIP extractor for MSX-DOS 2 / Nextor\r\n"
    "Usage: UNZIPLFN archive.zip [drive:]\r\n"
    "Output is extracted below the selected drive root.\r\n$";
static const char open_error_text[] = "Cannot open or read ZIP archive.\r\n$";
static const char nextor_lfn_text[] =
    "Nextor FAT16 detected: VFAT long names enabled.\r\n$";
static const char no_lfn_text[] =
    "No Nextor FAT16 raw-sector support: output names use 8.3 aliases.\r\n$";
static const char complete_text[] = "Extraction finished.\r\n$";
static const char errors_text[] = "Some ZIP entries could not be extracted.\r\n$";
static const char crlf_text[] = "\r\n$";
static const char no_mapper_text[] =
    "Needs 32 KB of free mapper memory (MSX-DOS 2 / Nextor).\r\n$";
static uint8_t name[ZIP_NAME_BUFFER_SIZE]; /* fora da pilha */

uint8_t win_init(void);
void win_done(void);

static uint8_t is_space(uint8_t c)
{
    return (uint8_t)(c == ' ' || c == '\t');
}

static uint8_t parse_argument(const uint8_t *tail, uint8_t length,
                              uint8_t *position, char *out,
                              uint8_t capacity)
{
    uint8_t used = 0, quoted = 0;
    while (*position < length && is_space(tail[*position])) ++*position;
    if (*position >= length) return 0;
    if (tail[*position] == '"') {
        quoted = 1;
        ++*position;
    }
    while (*position < length) {
        uint8_t c = tail[*position];
        if (quoted) {
            if (c == '"') {
                ++*position;
                break;
            }
        } else if (is_space(c)) {
            break;
        }
        if (used + 1 >= capacity || c == 0 || c < 0x20) return 0;
        out[used++] = (char)c;
        ++*position;
    }
    if (quoted && (*position == 0 || tail[*position - 1] != '"')) return 0;
    out[used] = 0;
    return used != 0;
}

static uint8_t read_command_line(void)
{
    volatile const uint8_t *command_tail = (volatile const uint8_t *)0x0080;
    uint8_t length = command_tail[0];
    uint8_t position = 0;
    const uint8_t *tail = (const uint8_t *)(command_tail + 1);

    if (length > 127 || !parse_argument(tail, length, &position,
                                        archive_path, sizeof(archive_path)))
        return 0;
    if (!parse_argument(tail, length, &position,
                        output_drive_text, sizeof(output_drive_text))) {
        output_drive_text[0] = 0;
        return 1;
    }
    while (position < length && is_space(tail[position])) ++position;
    return (uint8_t)(position == length);
}

static uint8_t parse_output_drive(uint8_t *drive)
{
    uint8_t length = (uint8_t)strlen(output_drive_text);
    uint8_t letter;
    if (length == 0) {
        *drive = dos_get_current_drive();
        return (uint8_t)(*drive <= 7);
    }
    if (length == 1) {
        letter = (uint8_t)output_drive_text[0];
    } else if (length == 2 && output_drive_text[1] == ':') {
        letter = (uint8_t)output_drive_text[0];
    } else {
        return 0;
    }
    if (letter >= 'a' && letter <= 'z') letter -= ('a' - 'A');
    if (letter < 'A' || letter > 'H') return 0;
    *drive = (uint8_t)(letter - 'A');
    return 1;
}

int main(void)
{
    ZipReader reader;
    ZipTarget target;
    ZipEntryInfo entry;
    uint8_t drive, next, had_errors = 0;

    if (!read_command_line() || !parse_output_drive(&drive)) {
        dos_print(usage_text);
        return 1;
    }
    dos_save_cwd(drive);
    if (win_init() != 0) {
        dos_print(no_mapper_text);
        return 1;
    }
    if (zip_reader_open(&reader, archive_path) != 0) {
        dos_print(open_error_text);
        win_done();
        return 1;
    }
    zip_target_init(&target, drive);
    dos_print(target.fat16_lfn ? nextor_lfn_text : no_lfn_text);

    for (;;) {
        next = zip_reader_next(&reader, &entry, name);
        if (next == 0) break;
        if (next != 1) {
            had_errors = 1;
            break;
        }
        {
            uint8_t code = zip_extract_entry(&reader, &target, &entry, name);
            if (code != 0) {
                uint16_t i;
                had_errors = 1;
                dos_print("Error $");
                dos_putc((uint8_t)('0' + code / 10));
                dos_putc((uint8_t)('0' + code % 10));
                dos_putc(':'); dos_putc(' ');
                for (i = 0; i < entry.name_length && i < 70; ++i)
                    dos_putc(name[i] >= 0x20 && name[i] < 0x7F ? name[i] : '?');
                dos_print(crlf_text);
            }
        }
    }
    dos_close(reader.handle);
    win_done();
    dos_restore_cwd();
    dos_print(had_errors ? errors_text : complete_text);
    return had_errors ? 1 : 0;
}
