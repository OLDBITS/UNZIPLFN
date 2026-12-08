/* ui.c - tela do UNZIPLFN (regiao alta). Layout aprovado em 2026-11-29
   (docs\mockup\saida_proposta.html, versao 6):
   - molduras no inicio e no fim; lista dos itens fora da moldura;
   - linha do item: nome (60) | tamanho (9) | estado (8) = 79 colunas
     (na 80a o console do MSX pula de linha sozinho);
   - estado: "37%" durante; (OK) (SKIP) (BAD) (ERR nn) (STOP) no fim;
     o que nao e (OK) fica no 2o par de cores (amarelo).
   O amarelo e o atributo de piscar do TEXT2 (tabela na VRAM + R#12/R#13),
   so com SCREEN 0 em 80 colunas e saida no console. A BIOS nao rola essa
   tabela junto com o texto: ui_crlf rola quando a tela rola. */
#include "ui.h"
#include "dos2_api.h"
#include "lowio.h"

#include <string.h>

uint8_t ui_quiet, ui_verbose;

/* ---- VRAM / VDP -------------------------------------------------------- */
#define SCRMOD (*(volatile uint8_t *)0xFCAF)
#define LINLEN (*(volatile uint8_t *)0xF3B0)
#define CRTCNT (*(volatile uint8_t *)0xF3B1)
#define CSRY   (*(volatile uint8_t *)0xF3DC)
#define CSRX   (*(volatile uint8_t *)0xF3DD)
#define RG3SAV (*(volatile uint8_t *)0xF3E2)
#define RG7SAV (*(volatile uint8_t *)0xF3E6)
#define RG10SAV (*(volatile uint8_t *)0xFFE9)
#define RG12SAV (*(volatile uint8_t *)0xFFEB)
#define RG13SAV (*(volatile uint8_t *)0xFFEC)
#define EXBRSA (*(volatile uint8_t *)0xFAF8)

uint32_t vx_addr;
uint8_t *vx_buf;
uint16_t vx_len;
uint8_t vx_write, vx_reg, vx_val;

/* Ajuste 13f: portas do VDP como manda o padrao MSX: lidas da ROM principal
   (0006h = porta de leitura, 0007h = porta de escrita) por RDSLT (000Ch),
   em vez de 98h/99h fixas. vdp_dw = dados (escrita), vdp_dw+1 = comando. */
uint8_t vdp_dr, vdp_dw;

static uint8_t rom_byte(uint16_t addr) __naked
{
    (void)addr;
    __asm
        push    ix
        push    iy
        ld      a,(0xFCC1)      ; EXPTBL: slot da ROM principal
        call    0x000C          ; RDSLT: A=slot, HL=endereco -> A
        ei                      ; o RDSLT volta com as interrupcoes desligadas
        pop     iy
        pop     ix
        ret
    __endasm;
}

static void vram_xfer(void) __naked
{
    __asm
        di
        ld      a,(_vdp_dw)
        inc     a
        ld      c,a             ; C = porta de comando (registradores/endereco)
        ld      a,(_vx_addr+1)
        rlca
        rlca
        and     a,#3
        ld      b,a
        ld      a,(_vx_addr+2)
        and     a,#1
        add     a,a
        add     a,a
        or      a,b
        out     (c),a
        ld      a,#0x8E
        out     (c),a
        ld      a,(_vx_addr)
        out     (c),a
        ld      a,(_vx_addr+1)
        and     a,#0x3F
        ld      b,a
        ld      a,(_vx_write)
        or      a,a
        ld      a,b
        jr      Z,vx_rd_addr
        or      a,#0x40
vx_rd_addr:
        out     (c),a
        ld      hl,(_vx_buf)
        ld      de,(_vx_len)
        ld      a,(_vx_write)
        or      a,a
        jr      Z,vx_rd
        ld      a,(_vdp_dw)
        ld      c,a             ; C = porta de dados (escrita)
vx_wr:
        ld      a,d
        or      a,e
        jr      Z,vx_end
        ld      a,(hl)
        out     (c),a
        inc     hl
        dec     de
        jr      vx_wr
vx_rd:
        ld      a,(_vdp_dr)
        ld      c,a             ; C = porta de dados (leitura)
vx_rd_loop:
        ld      a,d
        or      a,e
        jr      Z,vx_end
        in      a,(c)
        ld      (hl),a
        inc     hl
        dec     de
        jr      vx_rd_loop
vx_end:
        ei
        ret
    __endasm;
}

static void vdp_reg(void) __naked
{
    __asm
        ld      a,(_vdp_dw)
        inc     a
        ld      c,a
        di
        ld      a,(_vx_val)
        out     (c),a
        ld      a,(_vx_reg)
        or      a,#0x80
        out     (c),a
        ei
        ret
    __endasm;
}
static uint8_t color_on, hi_state;
static uint8_t save12, save13;
static uint32_t blink_base;

static void set_reg(uint8_t reg, uint8_t val)
{
    vx_reg = reg; vx_val = val; vdp_reg();
}

static void blink_rw(uint16_t offset, uint8_t *buf, uint16_t len, uint8_t write)
{
    vx_addr = blink_base + offset; vx_buf = buf; vx_len = len; vx_write = write;
    vram_xfer();
}

static void blink_clear_all(void)
{
    uint8_t z[10];
    uint8_t r;
    memset(z, 0, sizeof(z));
    for (r = 0; r < CRTCNT; ++r) blink_rw((uint16_t)r * 10u, z, 10, 1);
}

/* marca (on=1) ou limpa a celula da posicao atual do cursor */
static void blink_cell(uint8_t on)
{
    uint8_t row = (uint8_t)(CSRY - 1), col = (uint8_t)(CSRX - 1), b;
    uint16_t off;
    if (col >= 80 || row >= CRTCNT) return;
    off = (uint16_t)row * 10u + (col >> 3);
    blink_rw(off, &b, 1, 0);
    if (on) b |= (uint8_t)(0x80 >> (col & 7));
    else b &= (uint8_t)~(0x80 >> (col & 7));
    blink_rw(off, &b, 1, 1);
}

/* linha inteira do cursor: liga ou desliga o amarelo nas colunas [from, to) */
static void blink_row(uint8_t from, uint8_t to, uint8_t on)
{
    uint8_t row = (uint8_t)(CSRY - 1), bytes[10], c;
    if (!color_on || row >= CRTCNT) return;
    blink_rw((uint16_t)row * 10u, bytes, 10, 0);
    for (c = from; c < to && c < 80; ++c) {
        if (on) bytes[c >> 3] |= (uint8_t)(0x80 >> (c & 7));
        else bytes[c >> 3] &= (uint8_t)~(0x80 >> (c & 7));
    }
    blink_rw((uint16_t)row * 10u, bytes, 10, 1);
}

void ui_init(void)
{
    color_on = 0;
    hi_state = 0;
    if (EXBRSA == 0 || SCRMOD != 0 || LINLEN <= 40 || CRTCNT > 24 ||
        !dos_stdout_is_console()) return;
    vdp_dr = rom_byte(0x0006);
    vdp_dw = rom_byte(0x0007);
    blink_base = ((uint32_t)(RG10SAV & 7) << 14) | ((uint32_t)(RG3SAV & 0xF8) << 6);
    save12 = RG12SAV; save13 = RG13SAV;
    blink_clear_all();
    /* 2o par: amarelo claro (11) sobre o fundo do texto; R#13 = F0h deixa o
       par de "piscar" fixo (tempo ligado maximo, desligado 0). */
    {
        uint8_t bg = (uint8_t)(RG7SAV & 0x0F);
        uint8_t fg = (uint8_t)(bg == 11 ? 15 : 11);
        RG12SAV = (uint8_t)((fg << 4) | bg); set_reg(12, RG12SAV);
        RG13SAV = 0xF0; set_reg(13, 0xF0);
    }
    color_on = 1;
    lo_bios = 1;   /* console de verdade: escreve pela BIOS (ver lo_putc) */
}

void ui_done(void)
{
    if (!color_on) return;
    blink_clear_all();
    RG12SAV = save12; set_reg(12, save12);
    RG13SAV = save13; set_reg(13, save13);
    color_on = 0;
    lo_bios = 0;
}

/* ---- texto --------------------------------------------------------------- */
void ui_putc(uint8_t c)
{
    if (c == UI_HI_ON) { hi_state = 1; return; }
    if (c == UI_HI_OFF) { hi_state = 0; return; }
    if (color_on && c >= 0x20) blink_cell(hi_state);
    lo_putc(c);
}

void ui_str(const char *s)
{
    while (*s) ui_putc((uint8_t)*s++);
}

void ui_crlf(void)
{
    uint8_t scroll = (uint8_t)(color_on && CSRY >= CRTCNT);
    lo_putc('\r'); lo_putc('\n');
    hi_state = 0;
    if (scroll) {   /* a tela rolou: rola a tabela de piscar junto */
        uint8_t buf[240];
        uint16_t n = (uint16_t)(CRTCNT - 1) * 10u;
        blink_rw(10, buf, n, 0);
        memset(buf + n, 0, 10);
        blink_rw(0, buf, (uint16_t)(n + 10), 1);
    }
}

void ui_spaces(uint8_t n)
{
    while (n--) ui_putc(' ');
}

uint8_t ui_num(uint32_t v, char *out)
{
    char tmp[16];
    uint8_t n = 0, k = 0, i;
    do {
        if (k == 3) { tmp[n++] = '.'; k = 0; }
        tmp[n++] = (char)('0' + (uint8_t)(v % 10)); v /= 10; ++k;
    } while (v);
    for (i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
    out[n] = 0;
    return n;
}

void ui_num_right(uint32_t v, uint8_t width)
{
    char t[16];
    uint8_t n = ui_num(v, t);
    if (n < width) ui_spaces((uint8_t)(width - n));
    ui_str(t);
}

static void ui_hex32(uint32_t v)
{
    static const char hx[] = "0123456789ABCDEF";
    int8_t s;
    for (s = 28; s >= 0; s -= 4) ui_putc((uint8_t)hx[(v >> s) & 15]);
}

/* UTF-8 -> codigos do MSX para as letras mais comuns (tabela tipo CP437);
   o resto vira '?'. Nomes sem a flag UTF-8 sao mostrados como estao. */
static uint8_t msx_char(uint16_t cp)
{
    static const uint16_t from[] = { 0xC7,0xFC,0xE9,0xE2,0xE4,0xE0,0xE5,0xE7,0xEA,0xEB,0xE8,
        0xEF,0xEE,0xEC,0xC4,0xC5,0xC9,0xF4,0xF6,0xF2,0xFB,0xF9,0xD6,0xDC,0xE1,0xED,0xF3,
        0xFA,0xF1,0xD1 };
    static const uint8_t to[] = { 0x80,0x81,0x82,0x83,0x84,0x85,0x86,0x87,0x88,0x89,0x8A,
        0x8B,0x8C,0x8D,0x8E,0x8F,0x90,0x93,0x94,0x95,0x96,0x97,0x99,0x9A,0xA0,0xA1,0xA2,
        0xA3,0xA4,0xA5 };
    uint8_t i;
    if (cp < 0x80) return (uint8_t)cp;
    for (i = 0; i < sizeof(to); ++i) if (from[i] == cp) return to[i];
    return '?';
}

/* Escreve o nome do ZIP em exatamente 'width' colunas (corta ou completa). */
void ui_name(const uint8_t *name, uint16_t len, uint8_t utf8, uint8_t width)
{
    uint16_t i = 0;
    uint8_t col = 0;
    while (i < len && col < width) {
        uint8_t c = name[i++];
        uint16_t cp = c;
        if (utf8 && c >= 0x80) {
            if ((c & 0xE0) == 0xC0 && i < len) { cp = (uint16_t)(((c & 0x1F) << 6) | (name[i++] & 0x3F)); }
            else if ((c & 0xF0) == 0xE0 && i + 1 < len) { cp = 0xFFFF; i += 2; }
            else { cp = 0xFFFF; while (i < len && (name[i] & 0xC0) == 0x80) ++i; }
            c = msx_char(cp);
        }
        if (c < 0x20) c = '?';
        ui_putc(c);
        ++col;
    }
    if (col < width) ui_spaces((uint8_t)(width - col));
}

/* ---- molduras (caracteres de caixa: prefixo 01h + 40h + codigo) ----------- */
static void box_ch(uint8_t code)
{
    if (color_on) blink_cell(hi_state);
    lo_putc(1); lo_putc((uint8_t)(0x40 + code));
}
#define BX_H 0x17
#define BX_V 0x16
#define BX_TL 0x18
#define BX_TR 0x19
#define BX_BL 0x1A
#define BX_BR 0x1B
#define BX_T 0x12
#define BX_B 0x11
#define BX_L 0x14
#define BX_R 0x13
#define BX_X 0x15
#define BOX_INNER 77u

static void box_rule(uint8_t l, uint8_t r)
{
    uint8_t i;
    box_ch(l);
    for (i = 0; i < BOX_INNER; ++i) box_ch(BX_H);
    box_ch(r);
    ui_crlf();
}

void ui_box_top(void) { box_rule(BX_TL, BX_TR); }
void ui_box_bottom(void) { box_rule(BX_BL, BX_BR); }

static uint8_t vis_len(const char *s)
{
    uint8_t n = 0;
    while (*s) { if (*s != UI_HI_ON && *s != UI_HI_OFF) ++n; ++s; }
    return n;
}

void ui_box_text(const char *left, const char *right)
{
    uint8_t l = vis_len(left), r = right ? vis_len(right) : 0;
    box_ch(BX_V);
    ui_str(left);
    if (l + r < BOX_INNER) ui_spaces((uint8_t)(BOX_INNER - l - r));
    if (right) ui_str(right);
    hi_state = 0;
    box_ch(BX_V);
    ui_crlf();
}

/* ---- ajuda --------------------------------------------------------------- */
void ui_help(void)
{
    static const char *const t[] = {
        "UNZIPLFN 0.2 - ZIP extractor that keeps long file names on Nextor FAT16",
        "",
        "Usage: UNZIPLFN [switches] archive [members...]",
        "",
        "  \x0E/D:path\x0F  extract into path, made if missing:",
        "            B:   B:\\TEST   \\TEMP   TEMP\\FILES",
        "  \x0E/L\x0F       list the archive, extract nothing",
        "  \x0E/T\x0F       test: check every CRC, write nothing",
        "  \x0E/O\x0F       overwrite files that already exist",
        "  \x0E/V\x0F       verbose: size, method and 8.3 name of each item",
        "  \x0E/Q\x0F       quiet: errors only",
        "  \x0E/?\x0F       this text",
        "",
        "Members may use * and ? and match the long names. Naming a directory",
        "extracts everything under it. ESC or CTRL+STOP stops cleanly.",
        "",
        "Long names are written on Nextor FAT16 drives; other drives get 8.3 names.",
        0 };
    uint8_t i;
    for (i = 0; t[i]; ++i) { ui_str(t[i]); ui_crlf(); }
}

/* ---- linha do item --------------------------------------------------------- */
static uint8_t line_open, line_hi;

uint8_t ui_item_open(void) { return line_open; }

static void size_field(const ZipEntryInfo *e, const uint8_t *name)
{
    uint8_t dir = (uint8_t)(e->is_directory ||
                            (e->name_length && name[e->name_length - 1] == '/'));
    if (dir) ui_str("    <Dir>");
    else ui_num_right(e->uncompressed_size, 9);
}

static uint8_t is_dir_entry(const ZipEntryInfo *e, const uint8_t *name)
{
    return (uint8_t)(e->is_directory ||
                     (e->name_length && name[e->name_length - 1] == '/'));
}

void ui_item_start(const ZipEntryInfo *e, const uint8_t *name, const char *path83,
                   uint8_t lfn, uint8_t with_progress)
{
    if (ui_quiet) { line_open = 0; return; }
    if (ui_verbose) {
        ui_putc(UI_HI_ON);
        ui_name(name, e->name_length, e->utf8_name, 77);
        ui_putc(UI_HI_OFF);
        ui_crlf();
        /* "  -> CAMINHO8.3 (22) tamanho (9)  metodo (11)  CRC xxxxxxxx  LFN" + estado */
        ui_str("  -> ");
        {
            uint8_t n = (uint8_t)(path83 ? strlen(path83) : 0), i;
            const char *p = path83 ? path83 : "";
            if (n > 22) { p += n - 22; n = 22; }
            for (i = 0; i < n; ++i) ui_putc((uint8_t)p[i]);
            ui_spaces((uint8_t)(22 - n));
        }
        if (is_dir_entry(e, name)) {
            ui_str("    <Dir>");      /* mesma largura de tamanho+metodo+CRC (36) */
            ui_spaces(27);
        } else {
            ui_num_right(e->uncompressed_size, 9);
            if (e->method == 8) {
                uint8_t pct = 0;
                ui_str("  Deflate ");
                if (e->uncompressed_size > e->compressed_size) {
                    uint32_t saved = e->uncompressed_size - e->compressed_size;
                    pct = (uint8_t)(e->uncompressed_size > 0x00FFFFFFUL
                        ? saved / (e->uncompressed_size / 100)
                        : saved * 100UL / e->uncompressed_size);
                }
                if (pct < 10) ui_putc(' ');
                {
                    char t[4]; ui_num(pct, t); ui_str(t);
                }
                ui_putc('%');
            } else {
                ui_str("  Store      ");
            }
            ui_str("  CRC ");
            ui_hex32(e->crc32);
        }
        ui_str(lfn ? "  LFN" : "  8.3");
    } else {
        ui_putc(' ');
        ui_name(name, e->name_length, e->utf8_name, 60);
        size_field(e, name);
        ui_putc(' ');
    }
    line_open = 1;
    line_hi = with_progress;
    if (line_hi) blink_row(0, 79, 1);       /* item em andamento em amarelo */
    lo_progress_on = with_progress;
    if (with_progress) lo_progress_begin(e->uncompressed_size);
}

void ui_item_end(const ZipEntryInfo *e, const uint8_t *name, uint8_t state, uint8_t code)
{
    static const char *const label[] = { "(OK)", "(SKIP)", "(BAD)", "(STOP)", "(ERR ", "(OK)" };
    uint8_t i, len;
    lo_progress_on = 0;
    if (ui_quiet) {
        if (state == UI_BAD || state == UI_ERR) {
            ui_putc(UI_HI_ON); ui_str("Error"); ui_putc(UI_HI_OFF); ui_putc(' ');
            ui_name(name, e->name_length, e->utf8_name, 50);
            ui_str(state == UI_BAD ? " bad CRC" : " code ");
            if (state == UI_ERR) { ui_putc((uint8_t)('0' + code / 10)); ui_putc((uint8_t)('0' + code % 10)); }
            ui_crlf();
        }
        return;
    }
    if (!line_open) ui_item_start(e, name, 0, 0, 0);
    if (line_hi) { for (i = 0; i < 8; ++i) lo_putc(8); }
    len = (uint8_t)(strlen(label[state]) + (state == UI_ERR ? 3 : 0));
    if (state != UI_OK && state != UI_DIR_OK) {
        if (!line_hi) blink_row(0, 79, 1);
    } else if (line_hi) {
        blink_row(0, 79, 0);                 /* terminou bem: volta ao normal */
    }
    ui_spaces((uint8_t)(8 - len));
    ui_str(label[state]);
    if (state == UI_ERR) {
        ui_putc((uint8_t)('0' + code / 10));
        ui_putc((uint8_t)('0' + code % 10));
        ui_putc(')');
    }
    ui_crlf();
    line_open = 0;
    line_hi = 0;
}

/* ---- /L --------------------------------------------------------------------- */
/* colunas: nome 38 | tamanho 9 | compactado 9 | metodo 7 | data 8 = 77 */
static const uint8_t lw[5] = { 38, 9, 9, 7, 8 };

static void list_rule(uint8_t l, uint8_t m, uint8_t r)
{
    uint8_t c, i;
    box_ch(l);
    for (c = 0; c < 5; ++c) {
        for (i = 0; i < lw[c]; ++i) box_ch(BX_H);
        box_ch(c == 4 ? r : m);
    }
    ui_crlf();
}

void ui_list_head(void)
{
    list_rule(BX_TL, BX_T, BX_TR);
    box_ch(BX_V); ui_str("\x0EName\x0F"); ui_spaces(34);
    box_ch(BX_V); ui_str("     \x0ESize\x0F");
    box_ch(BX_V); ui_str("   \x0EPacked\x0F");
    box_ch(BX_V); ui_str("\x0EMethod\x0F ");
    box_ch(BX_V); ui_str("\x0E" "Date\x0F    ");
    box_ch(BX_V); ui_crlf();
    list_rule(BX_L, BX_X, BX_R);
}

static void two(uint8_t v)
{
    ui_putc((uint8_t)('0' + (v / 10) % 10));
    ui_putc((uint8_t)('0' + v % 10));
}

void ui_list_row(const ZipEntryInfo *e, const uint8_t *name)
{
    uint16_t len = e->name_length, start = 0, i;
    uint8_t depth = 0, dir = is_dir_entry(e, name), used;
    if (dir && len) --len;                         /* sem a barra final */
    for (i = 0; i < len; ++i) if (name[i] == '/' || name[i] == '\\') { ++depth; start = (uint16_t)(i + 1); }
    box_ch(BX_V);
    if (depth > 6) depth = 6;
    ui_spaces(depth);
    used = depth;
    {
        uint8_t w = (uint8_t)(38 - used - (dir ? 1 : 0));
        ui_name(name + start, (uint16_t)(len - start), e->utf8_name, w);
        if (dir) ui_putc('/');
    }
    box_ch(BX_V);
    if (dir) { ui_str("    <Dir>"); box_ch(BX_V); ui_spaces(9); box_ch(BX_V); ui_spaces(7); }
    else {
        ui_num_right(e->uncompressed_size, 9); box_ch(BX_V);
        ui_num_right(e->compressed_size, 9); box_ch(BX_V);
        ui_str(e->method == 8 ? "Deflate" : "Store  ");
    }
    box_ch(BX_V);
    two((uint8_t)(e->dos_date & 31)); ui_putc('-');
    two((uint8_t)((e->dos_date >> 5) & 15)); ui_putc('-');
    two((uint8_t)((80 + (e->dos_date >> 9)) % 100));
    box_ch(BX_V);
    ui_crlf();
}

void ui_list_bottom(void) { list_rule(BX_BL, BX_B, BX_BR); }

void ui_time(uint32_t jiffies)
{
    /* RG9SAV bit 1: 1 = 50 Hz */
    uint8_t hz = (uint8_t)(((*(volatile uint8_t *)0xFFE8) & 2) ? 50 : 60);
    uint32_t s = jiffies / hz;
    char t[12];
    ui_num(s / 60, t); ui_str(t);
    ui_putc(':');
    two((uint8_t)(s % 60));
}
