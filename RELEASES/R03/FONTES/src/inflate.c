/* inflate.c - DEFLATE (RFC 1951). REGIAO BAIXA: roda com a janela de 32 KB
   da mapper na pagina 2 (window.s). Ajuste 12b (2026-11-29), para ficar
   mais rapido que a R02 (que lia bit a bit, com uma chamada por bit):
   - bits num buffer de 16 bits, completado de 8 em 8;
   - Huffman por tabela de 9 bits ("fast"); codigos de 10 a 15 bits (raros)
     vao pelo caminho canonico;
   - repeticoes copiadas em asm (win_match), direto na janela e no buffer
     de saida;
   - contagens de 32 bits so a cada 512 bytes de saida. */
#include "inflate.h"

#include "crc32.h"
#include "dos2_api.h"
#include "lowio.h"

#include <string.h>

void win_release(void);
void win_emit(uint8_t value);
void win_reset(void);
void win_match(void);
extern uint16_t wm_dist, wm_len;
extern uint8_t *wm_dst;

#define IN_BUFFER_SIZE 512u
#define OUT_BUFFER_SIZE 2048u   /* 512 -> 2048: menos chamadas _WRITE (HD 239 s -> 203 s, medido) */
#define WINDOW_SIZE 32768u
#define FAST_BITS 9u
#define FAST_SIZE (1u << FAST_BITS)

enum { INF_OK = 0, INF_INPUT = 1, INF_OUTPUT = 2, INF_FORMAT = 3, INF_SIZE = 4,
       INF_CRC = 5, INF_ABORT = 6 };

typedef struct {
    uint16_t count[16];
    uint16_t symbol[288];
    uint16_t *fast;             /* (comprimento << 9) | simbolo; 0 = nao esta */
    uint8_t fbits;              /* 9 para literais, 7 para distancias/comprimentos */
} Huffman;
static uint16_t lit_fast[1u << 9];
static uint16_t dist_fast[1u << 7];

static uint8_t input_buffer[IN_BUFFER_SIZE];
static uint8_t output_buffer[OUT_BUFFER_SIZE];

/* O buffer de saida fica livre fora do DEFLATE: main usa para ler a linha de
   comando (PARAMETERS) antes de qualquer extracao, sem gastar outros 256 B. */
uint8_t *inf_scratch(void) { return output_buffer; }
static uint8_t code_lengths[288u + 32u];
static Huffman literal_tree, distance_tree;

static uint8_t in_handle;
static uint32_t in_remaining, in_delivered;
static uint16_t in_pos, in_len;
static uint16_t bitbuf;
static uint8_t bitcnt;

static uint8_t out_handle;
static uint16_t out_pos;
static uint32_t out_total;      /* bytes ja passados pelo flush */
static uint32_t out_limit;
static uint32_t crc_state;

static const uint16_t length_base[29] = {
    3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
static const uint8_t length_extra[29] = {
    0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
static const uint16_t distance_base[30] = {
    1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,
    4097,6145,8193,12289,16385,24577 };
static const uint8_t distance_extra[30] = {
    0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
static const uint8_t code_order[19] = {
    16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };

/* ---- entrada ----------------------------------------------------------- */
static uint8_t in_fail;

static uint8_t next_byte(void)
{
    if (in_pos >= in_len) {
        uint16_t got, req;
        uint8_t err = 0;
        if (in_remaining == 0) { in_fail = 1; return 0; }   /* fim: completa com 0 */
        req = in_remaining > IN_BUFFER_SIZE ? IN_BUFFER_SIZE : (uint16_t)in_remaining;
        got = dos_read(in_handle, input_buffer, req, &err);
        if (err != 0 || got != req) { in_fail = 2; return 0; }
        in_remaining -= got;
        in_delivered += got;
        in_len = got;
        in_pos = 0;
    }
    return input_buffer[in_pos++];
}

/* garante pelo menos 9 bits no buffer (bitcnt <= 8 antes de cada byte) */
#define NEED9() while (bitcnt < 9) { bitbuf |= (uint16_t)next_byte() << bitcnt; bitcnt += 8; }

static uint16_t getbits(uint8_t n)      /* n <= 8 */
{
    uint16_t v;
    if (bitcnt < n) { bitbuf |= (uint16_t)next_byte() << bitcnt; bitcnt += 8; }
    v = bitbuf & (uint16_t)((1u << n) - 1u);
    bitbuf >>= n;
    bitcnt -= n;
    return v;
}

static uint16_t getbits16(uint8_t n)    /* n <= 13 */
{
    uint16_t lo;
    if (n <= 8) return getbits(n);
    lo = getbits(8);
    return (uint16_t)(lo | (getbits((uint8_t)(n - 8)) << 8));
}

/* ---- Huffman ------------------------------------------------------------- */
static uint8_t huffman_build(Huffman *t, const uint8_t *lengths, uint16_t n)
{
    uint16_t offs[16], next_code[16], code = 0, s, i;
    uint8_t len;
    int16_t left = 1;

    memset(t->count, 0, sizeof(t->count));
    memset(t->fast, 0, (uint16_t)(2u << t->fbits));
    for (s = 0; s < n; ++s) { if (lengths[s] > 15) return 0; ++t->count[lengths[s]]; }
    t->count[0] = 0;
    for (len = 1; len <= 15; ++len) {
        left = (int16_t)((left << 1) - (int16_t)t->count[len]);
        if (left < 0) return 0;
    }
    offs[1] = 0;
    for (len = 1; len < 15; ++len) offs[len + 1] = (uint16_t)(offs[len] + t->count[len]);
    for (s = 0; s < n; ++s) if (lengths[s]) t->symbol[offs[lengths[s]]++] = s;

    /* codigos canonicos (MSB primeiro) -> tabela por bits invertidos */
    for (len = 1; len <= 15; ++len) {
        code = (uint16_t)((code + (len > 1 ? t->count[len - 1] : 0)) << 1);
        next_code[len] = code;
    }
    for (s = 0; s < n; ++s) {
        uint16_t c, r = 0;
        uint8_t b;
        len = lengths[s];
        if (len == 0 || len > t->fbits) { if (len) ++next_code[len]; continue; }
        c = next_code[len]++;
        for (b = 0; b < len; ++b) { r = (uint16_t)((r << 1) | (c & 1u)); c >>= 1; }
        for (i = r; i < (uint16_t)(1u << t->fbits); i = (uint16_t)(i + (1u << len)))
            t->fast[i] = (uint16_t)(((uint16_t)len << 9) | s);
    }
    return 1;
}

static uint16_t huffman_decode(const Huffman *t)    /* 0xFFFF = erro */
{
    uint16_t e, code = 0, first = 0, index = 0, count;
    uint8_t len;
    NEED9();
    e = t->fast[bitbuf & (uint16_t)((1u << t->fbits) - 1u)];
    if (e) {
        len = (uint8_t)(e >> 9);
        bitbuf >>= len;
        bitcnt -= len;
        return (uint16_t)(e & 511u);
    }
    /* caminho lento, bit a bit (MSB do codigo primeiro) */
    for (len = 1; len <= 15; ++len) {
        code |= getbits(1);
        count = t->count[len];
        if (code < (uint16_t)(first + count)) return t->symbol[index + code - first];
        index = (uint16_t)(index + count);
        first = (uint16_t)((first + count) << 1);
        code <<= 1;
    }
    return 0xFFFF;
}

/* ---- saida --------------------------------------------------------------- */
static uint8_t flush_output(void)
{
    uint16_t written;
    uint8_t error = 0;
    if (out_pos == 0) return INF_OK;
    if (out_handle != INF_NO_OUTPUT) {             /* /T: nao grava */
        written = dos_write(out_handle, output_buffer, out_pos, &error);
        if (error != 0 || written != out_pos) return INF_OUTPUT;
    }
    crc_state = zip_crc32_update(crc_state, output_buffer, out_pos);
    out_total += out_pos;
    out_pos = 0;
    if (out_total > out_limit) return INF_SIZE;
    lo_progress(out_total);
    if (lo_key_abort()) return INF_ABORT;          /* ajuste 08 */
    return INF_OK;
}

#define PUT(v) do { uint8_t _v = (v); win_emit(_v); output_buffer[out_pos++] = _v; \
    if (out_pos == OUT_BUFFER_SIZE && (st = flush_output()) != INF_OK) return st; } while (0)

static uint8_t emit_match(uint16_t distance, uint16_t length)
{
    uint8_t st;
    if (distance == 0 || distance > WINDOW_SIZE ||
        (uint32_t)distance > out_total + out_pos) return INF_FORMAT;
    while (length) {
        uint16_t room = (uint16_t)(OUT_BUFFER_SIZE - out_pos);
        uint16_t n = length < room ? length : room;
        wm_dist = distance;
        wm_len = n;
        wm_dst = output_buffer + out_pos;
        win_match();
        out_pos = (uint16_t)(out_pos + n);
        length = (uint16_t)(length - n);
        if (out_pos == OUT_BUFFER_SIZE && (st = flush_output()) != INF_OK) return st;
    }
    return INF_OK;
}

/* ---- blocos ---------------------------------------------------------------- */
static uint8_t build_fixed_trees(void)
{
    uint16_t i;
    for (i = 0; i <= 287; ++i)
        code_lengths[i] = (uint8_t)(i <= 143 ? 8 : i <= 255 ? 9 : i <= 279 ? 7 : 8);
    if (!huffman_build(&literal_tree, code_lengths, 288)) return 0;
    for (i = 0; i < 32; ++i) code_lengths[i] = 5;
    return huffman_build(&distance_tree, code_lengths, 32);
}

static uint8_t build_dynamic_trees(void)
{
    uint16_t hlit, hdist, hclen, i, total, sym, rep;
    uint8_t lengths[19];

    hlit = (uint16_t)(getbits(5) + 257);
    hdist = (uint16_t)(getbits(5) + 1);
    hclen = (uint16_t)(getbits(4) + 4);
    if (hlit > 286 || hdist > 32) return 0;
    memset(lengths, 0, sizeof(lengths));
    for (i = 0; i < hclen; ++i) lengths[code_order[i]] = (uint8_t)getbits(3);
    /* a arvore dos comprimentos usa a mesma estrutura da de distancias */
    if (!huffman_build(&distance_tree, lengths, 19)) return 0;
    total = (uint16_t)(hlit + hdist);
    i = 0;
    while (i < total) {
        sym = huffman_decode(&distance_tree);
        if (sym <= 15) { code_lengths[i++] = (uint8_t)sym; continue; }
        if (sym == 16) {
            if (i == 0) return 0;
            rep = (uint16_t)(getbits(2) + 3);
            if ((uint16_t)(i + rep) > total) return 0;
            while (rep--) { code_lengths[i] = code_lengths[i - 1]; ++i; }
        } else if (sym == 17 || sym == 18) {
            rep = sym == 17 ? (uint16_t)(getbits(3) + 3) : (uint16_t)(getbits(7) + 11);
            if ((uint16_t)(i + rep) > total) return 0;
            while (rep--) code_lengths[i++] = 0;
        } else {
            return 0;
        }
    }
    if (code_lengths[256] == 0) return 0;
    if (!huffman_build(&literal_tree, code_lengths, hlit)) return 0;
    return huffman_build(&distance_tree, code_lengths + hlit, hdist);
}

static uint8_t inflate_codes(void)
{
    uint16_t sym, length, distance;
    uint8_t st;
    for (;;) {
        sym = huffman_decode(&literal_tree);
        if (sym < 256) { PUT((uint8_t)sym); continue; }
        if (sym == 256) return INF_OK;
        if (sym > 285) return INF_FORMAT;
        sym = (uint16_t)(sym - 257);
        length = (uint16_t)(length_base[sym] + getbits(length_extra[sym]));
        sym = huffman_decode(&distance_tree);
        if (sym > 29) return INF_FORMAT;
        distance = (uint16_t)(distance_base[sym] + getbits16(distance_extra[sym]));
        st = emit_match(distance, length);
        if (st != INF_OK) return st;
        if (in_fail == 2) return INF_INPUT;
    }
}

/* depois de alinhar no byte, o buffer de bits pode ainda ter 1 byte inteiro
   ja lido: ele vem antes dos proximos do arquivo */
static uint8_t aligned_byte(void)
{
    uint8_t v;
    if (bitcnt >= 8) { v = (uint8_t)bitbuf; bitbuf >>= 8; bitcnt -= 8; return v; }
    return next_byte();
}

static uint8_t inflate_stored_block(void)
{
    uint16_t length, complement;
    uint8_t st, drop = (uint8_t)(bitcnt & 7u);
    bitbuf >>= drop; bitcnt -= drop;                /* alinha no byte */
    length = aligned_byte(); length |= (uint16_t)aligned_byte() << 8;
    complement = aligned_byte(); complement |= (uint16_t)aligned_byte() << 8;
    if ((uint16_t)(length ^ 0xFFFFu) != complement) return INF_FORMAT;
    while (length--) PUT(aligned_byte());
    return in_fail == 2 ? INF_INPUT : INF_OK;
}

uint8_t zip_inflate_raw(uint8_t input_handle, uint32_t compressed_size,
                        uint8_t output_handle, uint32_t expected_size,
                        uint32_t expected_crc, uint32_t *actual_size,
                        uint32_t *actual_crc)
{
    uint8_t final_block = 0, status = INF_OK, type;
    uint32_t final_crc;

    literal_tree.fast = lit_fast; literal_tree.fbits = 9;
    distance_tree.fast = dist_fast; distance_tree.fbits = 7;
    in_handle = input_handle;
    in_remaining = compressed_size;
    in_delivered = 0;
    in_pos = in_len = 0;
    in_fail = 0;
    bitbuf = 0; bitcnt = 0;
    out_handle = output_handle;
    out_limit = expected_size;
    out_total = 0;
    out_pos = 0;
    win_reset();
    crc_state = zip_crc32_begin();

    while (!final_block) {
        final_block = (uint8_t)getbits(1);
        type = (uint8_t)getbits(2);
        if (type == 0) status = inflate_stored_block();
        else if (type == 1) status = build_fixed_trees() ? inflate_codes() : INF_FORMAT;
        else if (type == 2) status = build_dynamic_trees() ? inflate_codes() : INF_FORMAT;
        else status = INF_FORMAT;
        if (status == INF_OK && in_fail == 2) status = INF_INPUT;
        if (status != INF_OK) break;
    }
    if (status == INF_OK) status = flush_output();
    if (status == INF_OK && in_delivered != compressed_size) status = INF_FORMAT;
    if (status == INF_OK && out_total != expected_size) status = INF_SIZE;
    final_crc = zip_crc32_end(crc_state);
    if (status == INF_OK && final_crc != expected_crc) status = INF_CRC;
    if (actual_size) *actual_size = out_total;
    if (actual_crc) *actual_crc = final_crc;
    win_release();      /* quem chamou pode estar na pagina 2 (regiao alta) */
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
