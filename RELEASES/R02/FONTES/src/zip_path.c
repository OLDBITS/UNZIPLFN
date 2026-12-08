#include "zip_path.h"

static uint8_t is_separator(uint8_t c)
{
    return (uint8_t)(c == '/' || c == '\\');
}

uint8_t zip_path_is_safe(const uint8_t *path, uint16_t length)
{
    uint16_t i, component_start = 0;

    if (!path || length == 0 || length > ZIP_PATH_MAX_BYTES) return 0;
    if (is_separator(path[0])) return 0;

    for (i = 0; i <= length; ++i) {
        uint8_t c = (i < length) ? path[i] : '/';
        if (i < length) {
            if (c == 0 || c < 0x20 || c == ':' || c == '"' || c == '*' ||
                c == '<' || c == '>' || c == '?' || c == '|') return 0;
        }
        if (i == length || is_separator(c)) {
            uint16_t component_length = (uint16_t)(i - component_start);
            if (component_length == 2 && path[component_start] == '.' &&
                path[component_start + 1] == '.') return 0;
            if (component_length != 0) {
                uint8_t last = path[i - 1];
                if (last == '.' || last == ' ') return 0;
            }
            component_start = (uint16_t)(i + 1);
        }
    }
    return 1;
}

uint8_t zip_path_is_directory(const uint8_t *path, uint16_t length)
{
    if (!path || length == 0) return 0;
    return is_separator(path[length - 1]);
}

uint8_t zip_path_next_component(const uint8_t *path, uint16_t length,
                                uint16_t *cursor, uint16_t *start,
                                uint16_t *component_length)
{
    uint16_t pos, begin;
    if (!path || !cursor || !start || !component_length || *cursor > length)
        return 2;
    pos = *cursor;
    while (pos < length && is_separator(path[pos])) ++pos;
    if (pos >= length) {
        *cursor = length;
        return 0;
    }
    begin = pos;
    while (pos < length && !is_separator(path[pos])) ++pos;
    *start = begin;
    *component_length = (uint16_t)(pos - begin);
    *cursor = pos;
    return 1;
}
