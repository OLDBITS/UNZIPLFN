/* UNZIPLFN 0.2 - linha de comando e fluxo (regiao alta).
   UNZIPLFN [switches] archive [members...]   switches: /D:path /L /T /O /V /Q /? */
#include "dos2_api.h"
#include "inflate.h"
#include "lowio.h"
#include "ui.h"
#include "zip_extract.h"
#include "zip_reader.h"

#include <stdint.h>
#include <string.h>

uint8_t win_init(void);
void win_done(void);

#define JIFFY (*(volatile uint16_t *)0xFC9E)
#define MAX_MEMBERS 16u

static char args[130];
static char *archive;
static char *dest;            /* texto do /D (sem "/D:") ou 0 */
static char *members[MAX_MEMBERS];
static uint8_t member_count;
static uint8_t opt_list, opt_test, opt_help, opt_over;
static uint8_t name[ZIP_NAME_BUFFER_SIZE];
static ZipReader reader;
static ZipTarget target;
static ZipEntryInfo entry;

static void say(const char *s) { ui_str(s); ui_crlf(); }

/* ---- linha de comando ---------------------------------------------------- */
/* Ajuste 13b: linha de comando pelo item de ambiente "PARAMETERS" do
   MSX-DOS 2 (montado pelo COMMAND2.COM, sem passar para maiusculas), em
   vez da area 0080h, que o manual descreve como compatibilidade com CP/M. */
uint8_t *inf_scratch(void);

static uint8_t parse(void)
{
    char *params = (char *)inf_scratch();      /* 2 KB, livre antes do DEFLATE */
    const uint8_t *tail = (const uint8_t *)params;
    uint8_t len, i = 0, o = 0;
    if (dos_get_env("PARAMETERS", params, 255) != 0) return 0;
    len = (uint8_t)strlen(params);
    if (len > 127) return 0;
    while (i < len) {
        char *tok;
        while (i < len && (tail[i] == ' ' || tail[i] == '\t')) ++i;
        if (i >= len) break;
        tok = args + o;
        if (tail[i] == '"') {
            ++i;
            while (i < len && tail[i] != '"') args[o++] = (char)tail[i++];
            if (i < len) ++i;
        } else {
            while (i < len && tail[i] != ' ' && tail[i] != '\t') args[o++] = (char)tail[i++];
        }
        args[o++] = 0;
        if (tok[0] == '/') {
            char c = tok[1];
            if (c >= 'a' && c <= 'z') c = (char)(c - 32);
            if (c == 'D' && tok[2] == ':') dest = tok + 3;
            else if (c == 'L' && !tok[2]) opt_list = 1;
            else if (c == 'T' && !tok[2]) opt_test = 1;
            else if (c == 'O' && !tok[2]) opt_over = 1;
            else if (c == 'V' && !tok[2]) ui_verbose = 1;
            else if (c == 'Q' && !tok[2]) ui_quiet = 1;
            else if (c == '?' && !tok[2]) opt_help = 1;
            else return 0;
        } else if (!archive) {
            archive = tok;
        } else if (member_count < MAX_MEMBERS) {
            members[member_count++] = tok;
        } else {
            return 0;
        }
    }
    if (ui_quiet) ui_verbose = 0;
    return (uint8_t)(archive != 0 || opt_help);
}

/* ---- membros: * e ?, sem diferenca de maiusculas; nomear uma pasta pega
   tudo abaixo dela (compara com cada prefixo que termina numa pasta) ------ */
static uint8_t up(uint8_t c) { return (uint8_t)((c >= 'a' && c <= 'z') ? c - 32 : (c == '\\' ? '/' : c)); }

static uint8_t wild(const char *p, const uint8_t *s, uint16_t n)
{
    const char *star = 0;
    const uint8_t *mark = 0;
    const uint8_t *end = s + n;
    while (s < end) {
        if (*p == '*') { star = p++; mark = s; continue; }
        if (*p && (*p == '?' || up((uint8_t)*p) == up(*s))) { ++p; ++s; continue; }
        if (star) { p = star + 1; s = ++mark; continue; }
        return 0;
    }
    while (*p == '*') ++p;
    return (uint8_t)(*p == 0);
}

static uint8_t selected(const uint8_t *nm, uint16_t len)
{
    uint8_t m;
    uint16_t k;
    if (member_count == 0) return 1;
    while (len && (nm[len - 1] == '/' || nm[len - 1] == '\\')) --len;
    for (m = 0; m < member_count; ++m) {
        for (k = 1; k <= len; ++k)
            if ((k == len || nm[k] == '/' || nm[k] == '\\') && wild(members[m], nm, k))
                return 1;
    }
    return 0;
}

static uint8_t is_dir(void)
{
    return (uint8_t)(entry.is_directory ||
                     (entry.name_length && (name[entry.name_length - 1] == '/' ||
                                            name[entry.name_length - 1] == '\\')));
}

/* ---- abort do DOS (CTRL+C / CTRL+STOP pegos pelo proprio DOS) ------------- */
static uint8_t finish_drive;
static void finish(void)
{
    zip_extract_abort_cleanup();
    dos_flush_only(finish_drive);   /* grava tudo antes de sair */
    lo_progress_on = 0;
    ui_done();
    win_done();
    dos_restore_cwd();
}

static void abort_routine(void)
{
    dos_define_abort(0);
    finish();
}

/* ---- textos -------------------------------------------------------------- */
static char t1[96];

static char *cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *catnum(char *d, uint32_t v) { return d + ui_num(v, d); }
/* "1 file" / "2 files" */
static char *catcount(char *d, uint32_t v, const char *word)
{
    d = catnum(d, v); *d++ = ' '; d = cat(d, word);
    if (v != 1) *d++ = 's';
    *d = 0;
    return d;
}

#ifdef UNZIP_DIAG
/* Diagnostico: mede o fundo da pilha. Pinta de 0xA5 da ultima posicao do
   programa ate 256 bytes abaixo do SP atual; no fim, o primeiro byte
   diferente (de baixo para cima) e o ponto mais fundo que a pilha atingiu.
   O resultado vai para 0xF000 (2 bytes) para o openMSX ler. Nao e release. */
static uint16_t image_top(void) __naked   /* s__CODE2 + l__CODE2 */
{
    __asm
        ld      hl,#s__CODE2
        ld      de,#l__CODE2
        add     hl,de
        ex      de,hl
        ret
    __endasm;
}
static void stack_paint(void)
{
    uint8_t probe;
    uint8_t *p = (uint8_t *)image_top();
    while (p < &probe - 256) *p++ = 0xA5;
}
static void stack_measure(void)
{
    static const char hx[] = "0123456789ABCDEF";
    uint8_t *p = (uint8_t *)image_top();
    uint16_t v;
    while (*p == 0xA5) ++p;
    v = (uint16_t)p;
    ui_str("STACK LOW ");
    ui_putc((uint8_t)hx[v >> 12]); ui_putc((uint8_t)hx[(v >> 8) & 15]);
    ui_putc((uint8_t)hx[(v >> 4) & 15]); ui_putc((uint8_t)hx[v & 15]);
    v = image_top();
    ui_str(" END ");
    ui_putc((uint8_t)hx[v >> 12]); ui_putc((uint8_t)hx[(v >> 8) & 15]);
    ui_putc((uint8_t)hx[(v >> 4) & 15]); ui_putc((uint8_t)hx[v & 15]);
    ui_crlf();
    {
        extern uint32_t zx_ph[8];
        static const char *const nm[8] = { "find83 ", "prepLFN", "create ", "dados  ",
                                           "close  ", "reLFN  ", "findLFN", "alias  " };
        uint8_t k;
        char t[12];
        for (k = 0; k < 8; ++k) {
            ui_str(nm[k]); ui_putc(' ');
            ui_num(zx_ph[k], t); ui_str(t); ui_str(" jiffies   ");
            if (k & 1) ui_crlf();
        }
    }
}
#endif

int main(void)
{
#ifdef UNZIP_DIAG
    stack_paint();
#endif
    uint8_t next, drive, code, state, stopped = 0, bad_open = 0;
    uint16_t items = 0, files = 0, folders = 0, notsel = 0;
    uint16_t ok_files = 0, ok_folders = 0, n_skip = 0, n_bad = 0, n_err = 0, n_83 = 0;
    uint32_t bytes = 0, packed = 0, done_bytes = 0, free_bytes, elapsed = 0;
    uint16_t j0;

    ui_init();
    if (!parse() || opt_help) {
        ui_help();
        ui_done();
        return 1;
    }

    /* unidade do destino */
    drive = dos_get_current_drive();
    if (dest && dest[0] && dest[1] == ':') {
        uint8_t l = (uint8_t)dest[0];
        if (l >= 'a' && l <= 'z') l = (uint8_t)(l - 32);
        if (l < 'A' || l > 'H') { say("Bad /D drive."); ui_done(); return 1; }
        drive = (uint8_t)(l - 'A');
        dest += 2;
    }
    dos_save_cwd(drive);
    finish_drive = drive;
    if (win_init() != 0) {
        say("Needs 32 KB of free mapper memory (MSX-DOS 2 / Nextor).");
        ui_done();
        return 1;
    }
    dos_define_abort((void *)abort_routine);

    if (zip_reader_open(&reader, archive) != 0) {
        ui_str("Cannot open or read ZIP archive: "); say(archive);
        bad_open = 1;
        goto end;
    }
    zip_target_init(&target, drive);
    target.overwrite = opt_over;
    if (!opt_list && !opt_test) {
        if (zip_target_set_base(&target, dest ? dest : "") != 0) {
            ui_str("Cannot use the target folder: "); say(dest ? dest : "");
            dos_close(reader.handle);
            bad_open = 1;
            goto end;
        }
    }

    /* 1a passada: contar */
    for (;;) {
        next = zip_reader_next(&reader, &entry, name);
        if (next != 1) break;
        if (!selected(name, entry.name_length)) { ++notsel; continue; }
        ++items;
        if (is_dir()) ++folders;
        else { ++files; bytes += entry.uncompressed_size; packed += entry.compressed_size; }
    }
    if (next != 0) { say("Damaged ZIP central directory."); bad_open = 1; dos_close(reader.handle); goto end; }
    zip_reader_rewind(&reader);
    free_bytes = opt_list || opt_test ? 0 : dos_free_bytes(drive);

    /* cabecalho */
    if (!ui_quiet && !opt_list) {
        ui_box_top();
        ui_box_text("\x0EUNZIPLFN 0.2\x0F",
                    opt_test ? "Testing, nothing is written" :
                    target.fat16_lfn ? "Nextor FAT16: \x0Elong names on\x0F"
                                     : "\x0E" "8.3 names only: not a Nextor FAT16 drive\x0F");
        cat(cat(t1, "Archive: "), archive);
        ui_box_text(t1, 0);
        {
            char *p = cat(t1, "Target : ");
            p = cat(p, opt_test ? "(none)" : target.base_path);
            ui_box_text(t1, 0);
        }
        {
            char *p = t1;
            p = catcount(p, items, "item"); p = cat(p, ", ");
            p = catcount(p, files, "file"); p = cat(p, ", ");
            p = catcount(p, folders, "folder"); p = cat(p, ", ");
            p = catnum(p, bytes); p = cat(p, " bytes");
            if (notsel) { p = cat(p, ", "); p = catnum(p, notsel); p = cat(p, " not selected"); }
            ui_box_text(t1, 0);
        }
        if (!opt_test) {
            char *p = cat(t1, "Free   : ");
            p = catnum(p, free_bytes); p = cat(p, " bytes on ");
            *p++ = (char)('A' + drive); *p++ = ':'; *p = 0;
            p = cat(p, free_bytes >= bytes ? "   enough" : "   \x0ENOT enough\x0F");
            ui_box_text(t1, 0);
        }
        ui_box_bottom();
    }
    if (opt_list && !ui_quiet) ui_list_head();

    /* 2a passada */
    for (;;) {
        next = zip_reader_next(&reader, &entry, name);
        if (next != 1) break;
        if (!selected(name, entry.name_length)) continue;

        if (opt_list) {
            if (!ui_quiet) ui_list_row(&entry, name);
            continue;
        }
        if (lo_key_abort()) { stopped = 1; break; }
        j0 = JIFFY;

        if (opt_test) {
            uint32_t sz, crc;
            if (is_dir()) continue;
            if (!zip_reader_open_data(&reader, &entry, name)) { code = 3; state = UI_ERR; }
            else {
                ui_item_start(&entry, name, "", 0, 1);
                code = entry.method == 8
                    ? zip_inflate_raw(reader.handle, entry.compressed_size, INF_NO_OUTPUT,
                                      entry.uncompressed_size, entry.crc32, &sz, &crc)
                    : zip_copy_stored(reader.handle, entry.compressed_size, INF_NO_OUTPUT,
                                      entry.uncompressed_size, entry.crc32, &sz, &crc);
                state = code == 0 ? UI_OK : code == INF_RESULT_CRC ? UI_BAD
                      : code == INF_RESULT_ABORT ? UI_STOP : UI_ERR;
            }
        } else {
            code = zip_extract_entry(&reader, &target, &entry, name);
            state = code == ZX_OK ? (is_dir() ? UI_DIR_OK : UI_OK)
                  : code == ZX_SKIP ? UI_SKIP : code == ZX_BAD ? UI_BAD
                  : code == ZX_STOP ? UI_STOP : UI_ERR;
            if (!ui_item_open() && !ui_quiet)
                ui_item_start(&entry, name, target.rel83, target.last_lfn, 0);
        }
        elapsed += (uint16_t)(JIFFY - j0);
        ui_item_end(&entry, name, state, code);

        if (state == UI_OK) { ++ok_files; done_bytes += entry.uncompressed_size;
                              if (target.last_fallback) ++n_83; }
        else if (state == UI_DIR_OK) ++ok_folders;
        else if (state == UI_SKIP) ++n_skip;
        else if (state == UI_BAD) ++n_bad;
        else if (state == UI_STOP) { stopped = 1; break; }
        else ++n_err;
    }
    if (next == 2) ++n_err;
    dos_close(reader.handle);

    /* resumo */
    if (opt_list) {
        if (!ui_quiet) {
            char *p;
            ui_list_bottom();
            p = catcount(t1, files, "file"); p = cat(p, ", ");
            p = catcount(p, folders, "folder"); p = cat(p, "   ");
            p = catnum(p, bytes); p = cat(p, " bytes   packed ");
            p = catnum(p, packed);
            if (bytes) { p = cat(p, " ("); p = catnum(p, (uint32_t)((packed * 100UL) / bytes)); p = cat(p, "%)"); }
            say(t1);
        }
    } else if (!ui_quiet) {
        char *p;
        ui_box_top();
        if (stopped) {
            ui_box_text("\x0EStopped by user.\x0F The unfinished file was removed.", 0);
        }
        p = cat(t1, opt_test ? "Tested: " : "Done: ");
        p = catcount(p, ok_files, "file"); p = cat(p, opt_test ? " OK" : ", ");
        if (!opt_test) {
            p = catcount(p, ok_folders, "folder"); p = cat(p, ", ");
            p = catnum(p, done_bytes); p = cat(p, " bytes");
        }
        p = cat(p, stopped ? " before the stop." : " in ");
        *p = 0;
        if (!stopped) {
            /* tempo no fim do texto */
            char tm[12]; uint32_t s;
            uint8_t hz = (uint8_t)(((*(volatile uint8_t *)0xFFE8) & 2) ? 50 : 60);
            s = elapsed / hz;
            p = catnum(p, s / 60); *p++ = ':';
            *p++ = (char)('0' + (uint8_t)((s % 60) / 10)); *p++ = (char)('0' + (uint8_t)(s % 10));
            *p++ = '.'; *p = 0;
            (void)tm;
            if (!n_skip && !n_bad && !n_err) p = cat(p, "   \x0ENo errors.\x0F");
        }
        ui_box_text(t1, 0);
        if (n_skip || n_bad || n_err || n_83) {
            p = t1; *p = 0;
            if (n_skip) { p = cat(p, "\x0E"); p = catnum(p, n_skip); p = cat(p, " skipped\x0F (exists, /O to overwrite)   "); }
            if (n_bad) { p = cat(p, "\x0E"); p = catnum(p, n_bad); p = cat(p, " bad CRC\x0F   "); }
            if (n_err) { p = cat(p, "\x0E"); p = catnum(p, n_err); p = cat(p, " error(s)\x0F   "); }
            if (n_83) { p = catnum(p, n_83); p = cat(p, " kept 8.3 only"); }
            ui_box_text(t1, 0);
        }
        if (!opt_test) {
            p = cat(t1, "Free: ");
            p = catnum(p, dos_free_bytes(drive)); p = cat(p, " bytes on ");
            *p++ = (char)('A' + drive); *p++ = ':'; *p = 0;
            ui_box_text(t1, 0);
        }
        ui_box_bottom();
    }

end:
    dos_define_abort(0);
    finish();
#ifdef UNZIP_DIAG
    stack_measure();
#endif
    return (bad_open || n_bad || n_err || stopped) ? 1 : 0;
}
