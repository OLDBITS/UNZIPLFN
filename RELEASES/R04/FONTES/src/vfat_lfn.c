#include "vfat_lfn.h"

#include <string.h>

/* CP437 bytes 80h..FFh mapped to Unicode BMP code points. */
static const uint16_t cp437_high[128] = {
    0x00C7,0x00FC,0x00E9,0x00E2,0x00E4,0x00E0,0x00E5,0x00E7,
    0x00EA,0x00EB,0x00E8,0x00EF,0x00EE,0x00EC,0x00C4,0x00C5,
    0x00C9,0x00E6,0x00C6,0x00F4,0x00F6,0x00F2,0x00FB,0x00F9,
    0x00FF,0x00D6,0x00DC,0x00A2,0x00A3,0x00A5,0x20A7,0x0192,
    0x00E1,0x00ED,0x00F3,0x00FA,0x00F1,0x00D1,0x00AA,0x00BA,
    0x00BF,0x2310,0x00AC,0x00BD,0x00BC,0x00A1,0x00AB,0x00BB,
    0x2591,0x2592,0x2593,0x2502,0x2524,0x2561,0x2562,0x2556,
    0x2555,0x2563,0x2551,0x2557,0x255D,0x255C,0x255B,0x2510,
    0x2514,0x2534,0x252C,0x251C,0x2500,0x253C,0x255E,0x255F,
    0x255A,0x2554,0x2569,0x2566,0x2560,0x2550,0x256C,0x2567,
    0x2568,0x2564,0x2565,0x2559,0x2558,0x2552,0x2553,0x256B,
    0x256A,0x2518,0x250C,0x2588,0x2584,0x258C,0x2590,0x2580,
    0x03B1,0x00DF,0x0393,0x03C0,0x03A3,0x03C3,0x00B5,0x03C4,
    0x03A6,0x0398,0x03A9,0x03B4,0x221E,0x03C6,0x03B5,0x2229,
    0x2261,0x00B1,0x2265,0x2264,0x2320,0x2321,0x00F7,0x2248,
    0x00B0,0x2219,0x00B7,0x221A,0x207F,0x00B2,0x25A0,0x00A0
};

static uint8_t utf8_next(const uint8_t *s, uint16_t n, uint16_t *at,
                         uint32_t *codepoint)
{
    uint8_t a, b, c, d;
    uint32_t cp;

    if (*at >= n) return 0;
    a = s[(*at)++];
    if (a < 0x80) {
        cp = a;
    } else if (a >= 0xC2 && a <= 0xDF) {
        if (*at >= n) return 0;
        b = s[(*at)++];
        if ((b & 0xC0) != 0x80) return 0;
        cp = ((uint32_t)(a & 0x1F) << 6) | (b & 0x3F);
    } else if (a >= 0xE0 && a <= 0xEF) {
        if ((uint16_t)(n - *at) < 2) return 0;
        b = s[(*at)++]; c = s[(*at)++];
        if ((b & 0xC0) != 0x80 || (c & 0xC0) != 0x80) return 0;
        if ((a == 0xE0 && b < 0xA0) || (a == 0xED && b >= 0xA0)) return 0;
        cp = ((uint32_t)(a & 0x0F) << 12) |
             ((uint32_t)(b & 0x3F) << 6) | (c & 0x3F);
    } else if (a >= 0xF0 && a <= 0xF4) {
        if ((uint16_t)(n - *at) < 3) return 0;
        b = s[(*at)++]; c = s[(*at)++]; d = s[(*at)++];
        if ((b & 0xC0) != 0x80 || (c & 0xC0) != 0x80 ||
            (d & 0xC0) != 0x80) return 0;
        if ((a == 0xF0 && b < 0x90) || (a == 0xF4 && b >= 0x90)) return 0;
        cp = ((uint32_t)(a & 0x07) << 18) |
             ((uint32_t)(b & 0x3F) << 12) |
             ((uint32_t)(c & 0x3F) << 6) | (d & 0x3F);
        if (cp > 0x10FFFF) return 0;
    } else {
        return 0;
    }
    *codepoint = cp;
    return 1;
}

uint8_t vfat_decode_zip_name(const uint8_t *input, uint16_t input_length,
                             uint8_t utf8_flag, uint16_t *output,
                             uint16_t *out_units)
{
    uint16_t at = 0, used = 0;
    uint32_t cp;

    if (!input || !output || !out_units || input_length == 0) return 0;
    while (at < input_length) {
        if (utf8_flag) {
            if (!utf8_next(input, input_length, &at, &cp)) return 0;
        } else {
            uint8_t ch = input[at++];
            cp = (ch < 0x80) ? ch : cp437_high[ch - 0x80];
        }
        if (cp == 0) return 0;
        if (cp <= 0xFFFF) {
            if (used >= VFAT_LFN_MAX_UNITS) return 0;
            output[used++] = (uint16_t)cp;
        } else {
            if ((uint16_t)(used + 2) > VFAT_LFN_MAX_UNITS) return 0;
            cp -= 0x10000;
            output[used++] = (uint16_t)(0xD800 | (cp >> 10));
            output[used++] = (uint16_t)(0xDC00 | (cp & 0x3FF));
        }
    }
    *out_units = used;
    return used != 0;
}

uint8_t vfat_short_name_checksum(const uint8_t short_name[11])
{
    uint8_t sum = 0, i;
    for (i = 0; i < 11; ++i)
        sum = (uint8_t)(((sum & 1) ? 0x80 : 0) + (sum >> 1) + short_name[i]);
    return sum;
}

static void put_u16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

uint8_t vfat_build_lfn(const uint16_t *name, uint16_t name_units,
                       const uint8_t short_name[11], uint8_t *out_entries)
{
    uint8_t count, entry_index, checksum;
    uint16_t slot;

    if (!name || !short_name || !out_entries || name_units == 0 ||
        name_units > VFAT_LFN_MAX_UNITS) return 0;
    count = (uint8_t)((name_units + 12) / 13);
    if (count == 0 || count > VFAT_LFN_MAX_ENTRIES) return 0;
    checksum = vfat_short_name_checksum(short_name);

    for (entry_index = 0; entry_index < count; ++entry_index) {
        uint8_t ordinal = (uint8_t)(count - entry_index);
        uint8_t *entry = out_entries + ((uint16_t)entry_index * 32);
        uint8_t j;
        uint16_t base = (uint16_t)(ordinal - 1) * 13;
        static const uint8_t offsets[13] = {
            1,3,5,7,9,14,16,18,20,22,24,28,30
        };

        memset(entry, 0xFF, 32);
        entry[0] = ordinal;
        if (entry_index == 0) entry[0] |= 0x40;
        entry[11] = 0x0F;
        entry[12] = 0;
        entry[13] = checksum;
        entry[26] = 0;
        entry[27] = 0;
        for (j = 0; j < 13; ++j) {
            slot = (uint16_t)(base + j);
            if (slot < name_units) {
                put_u16(entry + offsets[j], name[slot]);
            } else if (slot == name_units && (name_units % 13) != 0) {
                put_u16(entry + offsets[j], 0x0000);
            } else {
                put_u16(entry + offsets[j], 0xFFFF);
            }
        }
    }
    return count;
}
