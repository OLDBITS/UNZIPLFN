#include "inflate.h"

#include "crc32.h"
#include "dos2_api.h"
#include "lowio.h"

void win_release(void);

#include <string.h>

#define IN_BUFFER_SIZE 512u
#define OUT_BUFFER_SIZE 512u
#define WINDOW_SIZE 32768u
#define MAX_HUFF_SYMBOLS 288u

enum {
    INF_OK = 0,
    INF_INPUT = 1,
    INF_OUTPUT = 2,
    INF_FORMAT = 3,
    INF_SIZE = 4,
    INF_CRC = 5,
    INF_ABORT = 6
};

typedef struct {
    uint16_t count[16];
    uint16_t symbol[MAX_HUFF_SYMBOLS];
} Huffman;

typedef struct {
    uint8_t handle;
    uint32_t remaining;
    uint32_t delivered;
    uint16_t length;
    uint16_t position;
    uint8_t bits;
    uint16_t bit_buffer;
} InflateInput;

static uint8_t input_buffer[IN_BUFFER_SIZE];
static uint8_t output_buffer[OUT_BUFFER_SIZE];
/* Janela de 32 KB em 2 segmentos da mapper (window.s). */
uint8_t win_back(uint16_t distance);
void win_emit(uint8_t value);
void win_reset(void);

static uint8_t code_lengths[288u + 32u];
static Huffman literal_tree;
static Huffman distance_tree;
static Huffman code_tree;
static InflateInput input_state;
static uint8_t output_handle_state;
static uint16_t output_position;
static uint32_t output_total;
static uint32_t output_limit;
static uint32_t crc_state;

static const uint16_t length_base[29] = {
    3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,
    31,35,43,51,59,67,83,99,115,131,163,195,227,258
};
static const uint8_t length_extra[29] = {
    0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,
    2,3,3,3,3,4,4,4,4,5,5,5,5,0
};
static const uint16_t distance_base[30] = {
    1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,
    193,257,385,513,769,1025,1537,2049,3073,4097,6145,
    8193,12289,16385,24577
};
static const uint8_t distance_extra[30] = {
    0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,
    6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
};
static const uint8_t code_order[19] = {
    16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
};

static uint8_t input_byte(uint8_t *value)
{
    uint16_t requested, got;
    uint8_t error = 0;
    if (input_state.position >= input_state.length) {
        if (input_state.remaining == 0) return 0;
        requested = (input_state.remaining > IN_BUFFER_SIZE)
                  ? IN_BUFFER_SIZE : (uint16_t)input_state.remaining;
        got = dos_read(input_state.handle, input_buffer, requested, &error);
        if (error != 0 || got != requested) return 0;
        input_state.remaining -= got;
        input_state.length = got;
        input_state.position = 0;
    }
    *value = input_buffer[input_state.position++];
    ++input_state.delivered;
    return 1;
}

static uint8_t input_bit(uint8_t *value)
{
    uint8_t next;
    if (input_state.bits == 0) {
        if (!input_byte(&next)) return 0;
        input_state.bit_buffer = next;
        input_state.bits = 8;
    }
    *value = (uint8_t)(input_state.bit_buffer & 1u);
    input_state.bit_buffer >>= 1;
    --input_state.bits;
    return 1;
}

static uint8_t input_bits(uint8_t count, uint16_t *value)
{
    uint8_t i, bit;
    uint16_t result = 0;
    for (i = 0; i < count; ++i) {
        if (!input_bit(&bit)) return 0;
        result |= (uint16_t)bit << i;
    }
    *value = result;
    return 1;
}

static uint8_t huffman_build(Huffman *tree, const uint8_t *lengths,
                             uint16_t symbols)
{
    uint16_t offsets[16];
    uint16_t symbol;
    uint8_t len;
    int32_t left = 1;

    memset(tree->count, 0, sizeof(tree->count));
    for (symbol = 0; symbol < symbols; ++symbol) {
        if (lengths[symbol] > 15) return 0;
        ++tree->count[lengths[symbol]];
    }
    tree->count[0] = 0;
    for (len = 1; len <= 15; ++len) {
        left = (left << 1) - (int32_t)tree->count[len];
        if (left < 0) return 0;
    }

    offsets[1] = 0;
    for (len = 1; len < 15; ++len)
        offsets[len + 1] = (uint16_t)(offsets[len] + tree->count[len]);
    for (symbol = 0; symbol < symbols; ++symbol)
        if (lengths[symbol] != 0)
            tree->symbol[offsets[lengths[symbol]]++] = symbol;
    return 1;
}

static uint8_t huffman_decode(const Huffman *tree, uint16_t *symbol)
{
    uint16_t code = 0, first = 0, index = 0;
    uint8_t len, bit;
    for (len = 1; len <= 15; ++len) {
        uint16_t count;
        if (!input_bit(&bit)) return 0;
        code |= bit;
        count = tree->count[len];
        if (code < (uint16_t)(first + count)) {
            uint16_t at = (uint16_t)(index + code - first);
            *symbol = tree->symbol[at];
            return 1;
        }
        index = (uint16_t)(index + count);
        first = (uint16_t)((first + count) << 1);
        code <<= 1;
    }
    return 0;
}

static uint8_t flush_output(void)
{
    uint16_t written;
    uint8_t error = 0;
    if (output_position == 0) return INF_OK;
    if (output_handle_state != INF_NO_OUTPUT) { /* /T: nao grava */
        written = dos_write(output_handle_state, output_buffer, output_position,
                            &error);
        if (error != 0 || written != output_position) return INF_OUTPUT;
    }
    crc_state = zip_crc32_update(crc_state, output_buffer, output_position);
    output_position = 0;
    lo_progress(output_total);
    if (lo_key_abort()) return INF_ABORT; /* ajuste 08: a cada 512 bytes */
    return INF_OK;
}

static uint8_t emit_byte(uint8_t value)
{
    uint8_t status;
    if (output_total >= output_limit) return INF_SIZE;
    win_emit(value);
    output_buffer[output_position++] = value;
    ++output_total;
    if (output_position == OUT_BUFFER_SIZE) {
        status = flush_output();
        if (status != INF_OK) return status;
    }
    return INF_OK;
}

static uint8_t emit_match(uint16_t distance, uint16_t length)
{
    uint16_t i;
    if (distance == 0 || distance > WINDOW_SIZE || distance > output_total)
        return INF_FORMAT;
    if ((uint32_t)length > output_limit - output_total) return INF_SIZE;
    for (i = 0; i < length; ++i) {
        uint8_t status = emit_byte(win_back(distance));
        if (status != INF_OK) return status;
    }
    return INF_OK;
}

static uint8_t build_fixed_trees(void)
{
    uint16_t i;
    for (i = 0; i <= 287; ++i) {
        if (i <= 143) code_lengths[i] = 8;
        else if (i <= 255) code_lengths[i] = 9;
        else if (i <= 279) code_lengths[i] = 7;
        else code_lengths[i] = 8;
    }
    if (!huffman_build(&literal_tree, code_lengths, 288)) return 0;
    for (i = 0; i < 32; ++i) code_lengths[i] = 5;
    return huffman_build(&distance_tree, code_lengths, 32);
}

static uint8_t build_dynamic_trees(void)
{
    uint16_t literal_count, distance_count, code_count;
    uint16_t i, total, symbol, repeat;
    uint16_t value;
    uint8_t lengths[19];

    if (!input_bits(5, &value)) return 0;
    literal_count = value + 257;
    if (!input_bits(5, &value)) return 0;
    distance_count = value + 1;
    if (!input_bits(4, &value)) return 0;
    code_count = value + 4;
    if (literal_count > 286 || distance_count > 32) return 0;

    memset(lengths, 0, sizeof(lengths));
    for (i = 0; i < code_count; ++i) {
        if (!input_bits(3, &value)) return 0;
        lengths[code_order[i]] = (uint8_t)value;
    }
    if (!huffman_build(&code_tree, lengths, 19)) return 0;

    total = (uint16_t)(literal_count + distance_count);
    i = 0;
    while (i < total) {
        if (!huffman_decode(&code_tree, &symbol)) return 0;
        if (symbol <= 15) {
            code_lengths[i++] = (uint8_t)symbol;
        } else if (symbol == 16) {
            if (i == 0 || !input_bits(2, &value)) return 0;
            repeat = (uint16_t)(value + 3);
            if ((uint16_t)(i + repeat) > total) return 0;
            while (repeat--) {
                code_lengths[i] = code_lengths[i - 1];
                ++i;
            }
        } else if (symbol == 17) {
            if (!input_bits(3, &value)) return 0;
            repeat = (uint16_t)(value + 3);
            if ((uint16_t)(i + repeat) > total) return 0;
            while (repeat--) code_lengths[i++] = 0;
        } else if (symbol == 18) {
            if (!input_bits(7, &value)) return 0;
            repeat = (uint16_t)(value + 11);
            if ((uint16_t)(i + repeat) > total) return 0;
            while (repeat--) code_lengths[i++] = 0;
        } else {
            return 0;
        }
    }
    if (code_lengths[256] == 0) return 0;
    if (!huffman_build(&literal_tree, code_lengths, literal_count)) return 0;
    if (!huffman_build(&distance_tree, code_lengths + literal_count,
                       distance_count)) return 0;
    return 1;
}

static uint8_t inflate_codes(void)
{
    uint16_t symbol, value, length, distance, distance_symbol;
    uint8_t status;

    for (;;) {
        if (!huffman_decode(&literal_tree, &symbol)) return INF_FORMAT;
        if (symbol < 256) {
            status = emit_byte((uint8_t)symbol);
            if (status != INF_OK) return status;
        } else if (symbol == 256) {
            return INF_OK;
        } else {
            uint16_t index;
            if (symbol < 257 || symbol > 285) return INF_FORMAT;
            index = (uint16_t)(symbol - 257);
            length = length_base[index];
            if (length_extra[index]) {
                if (!input_bits(length_extra[index], &value)) return INF_INPUT;
                length = (uint16_t)(length + value);
            }
            if (!huffman_decode(&distance_tree, &distance_symbol) ||
                distance_symbol > 29) return INF_FORMAT;
            distance = distance_base[distance_symbol];
            if (distance_extra[distance_symbol]) {
                if (!input_bits(distance_extra[distance_symbol], &value))
                    return INF_INPUT;
                distance = (uint16_t)(distance + value);
            }
            status = emit_match(distance, length);
            if (status != INF_OK) return status;
        }
    }
}

static uint8_t inflate_stored_block(void)
{
    uint8_t a, b, value;
    uint16_t length, complement, i;
    uint8_t status;

    input_state.bits = 0;
    if (!input_byte(&a) || !input_byte(&b)) return INF_INPUT;
    length = (uint16_t)a | ((uint16_t)b << 8);
    if (!input_byte(&a) || !input_byte(&b)) return INF_INPUT;
    complement = (uint16_t)a | ((uint16_t)b << 8);
    if ((uint16_t)(length ^ 0xFFFFu) != complement) return INF_FORMAT;
    if ((uint32_t)length > output_limit - output_total) return INF_SIZE;
    for (i = 0; i < length; ++i) {
        if (!input_byte(&value)) return INF_INPUT;
        status = emit_byte(value);
        if (status != INF_OK) return status;
    }
    return INF_OK;
}

uint8_t zip_inflate_raw(uint8_t input_handle, uint32_t compressed_size,
                        uint8_t output_handle, uint32_t expected_size,
                        uint32_t expected_crc, uint32_t *actual_size,
                        uint32_t *actual_crc)
{
    uint8_t final_block = 0, status = INF_OK, bit, block_type;
    uint16_t value;
    uint32_t final_crc;

    memset(&input_state, 0, sizeof(input_state));
    input_state.handle = input_handle;
    input_state.remaining = compressed_size;
    output_handle_state = output_handle;
    output_limit = expected_size;
    output_total = 0;
    output_position = 0;
    win_reset();
    crc_state = zip_crc32_begin();

    while (!final_block) {
        if (!input_bit(&final_block) || !input_bits(2, &value)) {
            status = INF_INPUT;
            break;
        }
        block_type = (uint8_t)value;
        if (block_type == 0) {
            status = inflate_stored_block();
        } else if (block_type == 1) {
            if (!build_fixed_trees()) status = INF_FORMAT;
            else status = inflate_codes();
        } else if (block_type == 2) {
            if (!build_dynamic_trees()) status = INF_FORMAT;
            else status = inflate_codes();
        } else {
            status = INF_FORMAT;
        }
        if (status != INF_OK) break;
    }

    if (status == INF_OK && input_state.delivered != compressed_size)
        status = INF_FORMAT;
    if (status == INF_OK && output_total != expected_size) status = INF_SIZE;
    if (status == INF_OK) status = flush_output();
    final_crc = zip_crc32_end(crc_state);
    if (status == INF_OK && final_crc != expected_crc) status = INF_CRC;
    if (actual_size) *actual_size = output_total;
    if (actual_crc) *actual_crc = final_crc;
    win_release(); /* quem chamou pode estar na pagina 2 (regiao alta) */
    return status;
}

uint8_t zip_copy_stored(uint8_t input_handle, uint32_t size,
                        uint8_t output_handle, uint32_t expected_size,
                        uint32_t expected_crc, uint32_t *actual_size,
                        uint32_t *actual_crc)
{
    uint32_t copied = 0, crc = zip_crc32_begin();
    uint16_t requested, got, written;
    uint8_t error = 0;

    if (size != expected_size) return INF_SIZE;
    while (copied < size) {
        uint32_t left = size - copied;
        requested = (left > IN_BUFFER_SIZE) ? IN_BUFFER_SIZE : (uint16_t)left;
        got = dos_read(input_handle, input_buffer, requested, &error);
        if (error != 0 || got != requested) return INF_INPUT;
        if (output_handle != INF_NO_OUTPUT) {
            written = dos_write(output_handle, input_buffer, got, &error);
            if (error != 0 || written != got) return INF_OUTPUT;
        }
        crc = zip_crc32_update(crc, input_buffer, got);
        copied += got;
        lo_progress(copied);
        if (lo_key_abort()) return INF_ABORT;
    }
    crc = zip_crc32_end(crc);
    if (actual_size) *actual_size = copied;
    if (actual_crc) *actual_crc = crc;
    return (crc == expected_crc) ? INF_OK : INF_CRC;
}
