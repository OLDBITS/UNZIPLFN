#include "shortname.h"

#include <string.h>

static uint8_t legal_short(uint16_t ch)
{
    if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) return 1;
    switch (ch) {
    case '$': case '%': case '\'': case '-': case '_': case '@':
    case '~': case '`': case '!': case '(': case ')': case '{':
    case '}': case '^': case '#': case '&':
        return 1;
    default:
        return 0;
    }
}

static uint16_t upper_ascii(uint16_t ch)
{
    if (ch >= 'a' && ch <= 'z') return ch - ('a' - 'A');
    return ch;
}

static uint8_t reserved_device(const uint8_t *base, uint8_t length)
{
    static const char *const reserved[] = {
        "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4",
        "LPT1", "LPT2", "LPT3"
    };
    uint8_t i;
    for (i = 0; i < (uint8_t)(sizeof(reserved) / sizeof(reserved[0])); ++i) {
        const char *r = reserved[i];
        uint8_t j = 0;
        while (r[j] && j < length && base[j] == (uint8_t)r[j]) ++j;
        if (r[j] == 0 && j == length) return 1;
    }
    return 0;
}

static void fill_base(const uint16_t *component, uint16_t start,
                      uint16_t end, uint8_t *out, uint8_t limit,
                      uint8_t *used, uint8_t *changed)
{
    uint16_t i;
    *used = 0;
    for (i = start; i < end && *used < limit; ++i) {
        uint16_t ch = component[i];
        if (ch == ' ' || ch == '.') {
            *changed = 1;
            continue;
        }
        ch = upper_ascii(ch);
        if (ch > 0x7F || !legal_short(ch)) {
            ch = '_';
            *changed = 1;
        }
        out[(*used)++] = (uint8_t)ch;
    }
    if (i < end) *changed = 1;
}

uint8_t zip_make_short_name(const uint16_t *component, uint16_t units,
                            uint8_t is_directory,
                            ShortNameExists exists, void *context,
                            uint8_t out_name83[11])
{
    uint16_t dot = 0xFFFFu, i;
    uint16_t base_end, ext_start;
    uint8_t base[8], ext[3], base_len, ext_len, changed = 0;
    uint8_t candidate[11], tries;
    uint8_t natural_ok;

    if (!component || !out_name83 || units == 0) return 0;
    for (i = 0; i < units; ++i)
        if (component[i] == '.') dot = i;
    (void)is_directory;
    if (dot == 0 || dot == 0xFFFFu) dot = units;
    base_end = dot;
    ext_start = (dot < units) ? (uint16_t)(dot + 1) : units;

    memset(base, ' ', sizeof(base));
    memset(ext, ' ', sizeof(ext));
    fill_base(component, 0, base_end, base, sizeof(base), &base_len, &changed);
    if (ext_start < units)
        fill_base(component, ext_start, units, ext, sizeof(ext), &ext_len, &changed);
    else
        ext_len = 0;

    if (base_len == 0) {
        base[0] = 'F'; base[1] = 'I'; base[2] = 'L'; base[3] = 'E';
        base_len = 4;
        changed = 1;
    }
    if (reserved_device(base, base_len)) changed = 1;

    memset(candidate, ' ', sizeof(candidate));
    memcpy(candidate, base, base_len > 8 ? 8 : base_len);
    memcpy(candidate + 8, ext, ext_len > 3 ? 3 : ext_len);
    natural_ok = (uint8_t)(!changed && base_len <= 8 && ext_len <= 3);
    if (natural_ok && (!exists || exists(candidate, context) == 0)) {
        memcpy(out_name83, candidate, 11);
        return 1;
    }

    for (tries = 1; tries != 0; ++tries) {
        uint8_t suffix[3], suffix_len = 0, value = tries;
        uint8_t keep, p;
        do {
            suffix[suffix_len++] = (uint8_t)('0' + (value % 10));
            value = (uint8_t)(value / 10);
        } while (value && suffix_len < 3);
        if (value) break;
        keep = (uint8_t)(7 - suffix_len);
        if (keep > base_len) keep = base_len;
        memset(candidate, ' ', sizeof(candidate));
        for (p = 0; p < keep; ++p) candidate[p] = base[p];
        candidate[keep] = '~';
        for (p = 0; p < suffix_len; ++p)
            candidate[keep + 1 + p] = suffix[suffix_len - 1 - p];
        memcpy(candidate + 8, ext, ext_len > 3 ? 3 : ext_len);
        if (!exists || exists(candidate, context) == 0) {
            memcpy(out_name83, candidate, 11);
            return 1;
        }
    }
    return 0;
}

/* Ajuste 11 (pastas): candidato n. n=0: o nome 8.3 natural, se o nome ja for
   8.3 valido; senao os 8 primeiros caracteres validos do nome inteiro
   (maiusculas, sem espacos nem pontos, invalido -> '_'), sem extensao.
   n=1..999: a mesma base com a extensao "001".."999". */
uint8_t zip_dir_short_candidate(const uint16_t *component, uint16_t units,
                                uint16_t n, uint8_t out_name83[11])
{
    uint8_t base[8], used = 0, changed = 0;
    if (!component || !out_name83 || units == 0 || n > 999) return 0;
    if (!zip_make_short_name(component, units, 1, 0, 0, out_name83) ||
        !zip_component_maps_to_short(component, units, out_name83)) {
        memset(base, ' ', sizeof(base));
        fill_base(component, 0, units, base, sizeof(base), &used, &changed);
        if (used == 0) {
            base[0] = 'D'; base[1] = 'I'; base[2] = 'R'; used = 3;
        }
        memset(out_name83, ' ', 11);
        memcpy(out_name83, base, used);
    }
    if (n) {
        out_name83[8] = (uint8_t)('0' + n / 100);
        out_name83[9] = (uint8_t)('0' + (n / 10) % 10);
        out_name83[10] = (uint8_t)('0' + n % 10);
    }
    return 1;
}

static uint8_t component_matches_short(const uint16_t *component,
                                       uint16_t units,
                                       const uint8_t name83[11],
                                       uint8_t require_upper)
{
    uint16_t dot = 0xFFFFu, i, base_end, ext_start;
    uint8_t base_length, ext_length, position;
    if (!component || !name83 || units == 0) return 0;
    for (i = 0; i < units; ++i)
        if (component[i] == '.') dot = i;
    if (dot == 0 || dot == 0xFFFFu) dot = units;
    base_end = dot;
    ext_start = (dot < units) ? (uint16_t)(dot + 1) : units;
    base_length = (uint8_t)base_end;
    ext_length = (uint8_t)(units - ext_start);
    if (base_length == 0 || base_length > 8 || ext_length > 3) return 0;
    if (dot < units && ext_length == 0) return 0;
    for (position = 0; position < 8; ++position) {
        uint8_t expected = (position < base_length)
                         ? (uint8_t)component[position] : ' ';
        if (position < base_length &&
            (component[position] > 0x7F || !legal_short(component[position]) ||
             (require_upper &&
              upper_ascii(component[position]) != component[position]))) return 0;
        if (position < base_length &&
            name83[position] != upper_ascii(component[position])) return 0;
        if (position >= base_length && name83[position] != expected) return 0;
    }
    for (position = 0; position < 3; ++position) {
        uint16_t at = (uint16_t)(ext_start + position);
        uint8_t expected = (position < ext_length) ? (uint8_t)component[at] : ' ';
        if (position < ext_length &&
            (component[at] > 0x7F || !legal_short(component[at]) ||
             (require_upper &&
              upper_ascii(component[at]) != component[at]))) return 0;
        if (position < ext_length &&
            name83[8 + position] != upper_ascii(component[at])) return 0;
        if (position >= ext_length && name83[8 + position] != expected) return 0;
    }
    return 1;
}

uint8_t zip_component_is_exact_short(const uint16_t *component,
                                     uint16_t units,
                                     const uint8_t name83[11])
{
    return component_matches_short(component, units, name83, 1);
}

uint8_t zip_component_maps_to_short(const uint16_t *component,
                                    uint16_t units,
                                    const uint8_t name83[11])
{
    return component_matches_short(component, units, name83, 0);
}
