# gerar_mockup.py - gera saida_proposta.html: telas de 80x24 (TEXT2 do MSX2) para cada
# opcao proposta no ajuste 10, desenhadas com a fonte do C-BIOS (FONTES\F07).
# Confere que nenhuma linha passa de 80 colunas nem de 24 linhas por tela.
# Uso: python -I gerar_mockup.py
import base64, glob, json, os, sys

here = os.path.dirname(os.path.abspath(__file__))
font_path = glob.glob(r"C:\FTP\MSX2_SDCC\FONTES\F07*\font.bin")[0]
font_b64 = base64.b64encode(open(font_path, "rb").read()).decode()

# «texto» = segundo par de cores (atributo de piscar do TEXT2, sem piscar)
P = "A:\\ZIPS>"
BANNER = "UNZIPLFN 0.2 - ZIP extractor that keeps long file names on Nextor FAT16"

def table(rows, footer):
    # colunas: nome 38, tamanho 9, compactado 9, metodo 7, data 8
    w = [38, 9, 9, 7, 8]
    def line(l, m, r):
        return l + m.join("\u2500" * x for x in w) + r
    def cells(c):
        out = []
        for i, (txt, x) in enumerate(zip(c, w)):
            s = txt[:x]
            out.append(s.rjust(x) if i in (1, 2) else s.ljust(x))
        return "\u2502" + "\u2502".join(out) + "\u2502"
    t = [line("\u250c", "\u252c", "\u2510"),
         cells(["\u00abName\u00bb", "\u00abSize\u00bb", "\u00abPacked\u00bb", "\u00abMethod\u00bb", "\u00abDate\u00bb"]),
         line("\u251c", "\u253c", "\u2524")]
    t += [cells(r) for r in rows]
    t.append(line("\u2514", "\u2534", "\u2518"))
    t += footer
    return t

def grid(items, status, top):
    # Estilo HotDIR: 4 colunas de 19 (nome 8.3 com 12 + tamanho com 7), caixa em volta.
    # Cada item: (nome83, tamanho_ou_<Dir>, destaque?)
    WS, N = [19, 19, 19, 18], 4   # 4 colunas + 5 bordas = 80
    t = top + ["\u250c" + "\u252c".join("\u2500" * w for w in WS) + "\u2510"]
    rows = [items[i:i + N] for i in range(0, len(items), N)]
    for r in rows:
        cells = []
        for (name, size, hi), w in zip(r, WS):
            c = name.ljust(12) + size.rjust(w - 12)
            cells.append("\u00ab" + c + "\u00bb" if hi else c)
        cells += [" " * w for w in WS[len(r):]]
        t.append("\u2502" + "\u2502".join(cells) + "\u2502")
    t.append("\u251c" + "\u2534".join("\u2500" * w for w in WS) + "\u2524")
    for s in status:
        t.append("\u2502" + s.ljust(80 - 2 + s.count("\u00ab") + s.count("\u00bb")) + "\u2502")
    t.append("\u2514" + "\u2500" * 78 + "\u2518")
    return t

ITEMS_RAIZ = [("README~1.TXT", "4210"), ("PRACER.COM", "26519"), ("TITLES~1.SC8", "54279"),
              ("TRACKD~1.DAT", "8192"), ("TRACKD~2.DAT", "8192"), ("SOUNDTRA", "<Dir>")]

def run_screen(done, current, pct, status_tail, extra=None):
    its = []
    for k, (n, s) in enumerate(ITEMS_RAIZ):
        if k < done: its.append((n, s, False))
        elif k == current: its.append((n, s, True))
    top = [P + "unziplfn \"pixel racer.zip\" /d:b:\\games",
           "UNZIPLFN 0.2",
           "Path: B:\\GAMES\\PIXELRAC  \u00abPixel Racer Deluxe\u00bb   long names on"]
    return grid(its, status_tail, top) + (extra or [])

def box(lines_in):
    out = ["\u250c" + "\u2500" * 78 + "\u2510"]
    for s in lines_in:
        out.append("\u2502" + s.ljust(78 + s.count("\u00ab") + s.count("\u00bb")) + "\u2502")
    out.append("\u2514" + "\u2500" * 78 + "\u2518")
    return out

MANY = [("Pixel Racer Deluxe/", "<Dir>"), ("Pixel Racer Deluxe/Read Me First.txt", "4.210"),
        ("Pixel Racer Deluxe/PRACER.COM", "26.519"), ("Pixel Racer Deluxe/PRACER.OVL", "12.288"),
        ("Pixel Racer Deluxe/Title Screen Picture.sc8", "54.279"),
        ("Pixel Racer Deluxe/Track Data Level 1.dat", "8.192"),
        ("Pixel Racer Deluxe/Track Data Level 2.dat", "8.192"),
        ("Pixel Racer Deluxe/Track Data Level 3.dat", "8.192"),
        ("Pixel Racer Deluxe/Track Data Level 4.dat", "8.192"),
        ("Pixel Racer Deluxe/Car Sprites Red.spr", "2.048"),
        ("Pixel Racer Deluxe/Car Sprites Blue.spr", "2.048"),
        ("Pixel Racer Deluxe/Car Sprites Green.spr", "2.048"),
        ("Pixel Racer Deluxe/Font Large.fnt", "2.048"),
        ("Pixel Racer Deluxe/High Scores.dat", "512"),
        ("Pixel Racer Deluxe/Soundtrack/", "<Dir>"),
        ("Pixel Racer Deluxe/Soundtrack/01 Title Theme.mwm", "11.000"),
        ("Pixel Racer Deluxe/Soundtrack/02 Race Day.mwm", "38.712"),
        ("Pixel Racer Deluxe/Soundtrack/03 Night Circuit.mwm", "29.440"),
        ("Pixel Racer Deluxe/Soundtrack/04 Pit Stop.mwm", "9.856"),
        ("Pixel Racer Deluxe/Soundtrack/05 Final Lap.mwm", "33.024"),
        ("Pixel Racer Deluxe/Soundtrack/06 Victory.mwm", "7.680"),
        ("Pixel Racer Deluxe/Soundtrack/Instrument Kit.mwk", "31.200"),
        ("Pixel Racer Deluxe/Soundtrack/Samples Drums.mwk", "45.056"),
        ("Pixel Racer Deluxe/Manual/", "<Dir>"),
        ("Pixel Racer Deluxe/Manual/Controls and Keys.txt", "3.104"),
        ("Pixel Racer Deluxe/Manual/Track Editor Guide.txt", "6.912")]

def item(st, name, size, hi=False, tail=None):
    # nome ate 63 | tamanho 9 | estado 6 a direita: "37%" durante; OK/SKIP/BAD/ERR nn/STOP no fim.
    # (tail e st antigos: o estado vem de st; tail, quando dado, e a porcentagem)
    raw = (tail or "").strip() if tail else st
    final = raw not in ("",) and not raw.endswith("%")
    state = "(" + raw + ")" if final else raw   # estado final entre parenteses: (OK), (SKIP)...
    body = " %-61s%9s %8s" % (name[:61], size, state)
    hi = hi or raw not in ("OK", "")
    return "\u00ab" + body + "\u00bb" if hi else body

HEAD = box(["\u00abUNZIPLFN 0.2\u00bb                                      Nextor FAT16: long names on",
            "Archive: A:\\ZIPS\\PIXELR~1.ZIP   Pixel Racer.zip",
            "Target : B:\\GAMES               26 items, 22 files, 4 folders, 352.804 bytes",
            "Free   : 27.262.976 bytes on B:  enough"])

screens = [
 {"id": "execucao", "tab": "execução", "title": "Execução: começo (moldura fixa em cima, lista fora dela)",
  "note": "A moldura sai uma vez, no início: arquivo ZIP, destino, quantos itens e espaço livre. "
          "Depois, uma linha por item na ordem do ZIP, fora da moldura, rolando como saída do DOS. "
          "O item em andamento fica em verde e a porcentagem é atualizada na própria linha.",
  "lines": [P + "unziplfn \"pixel racer.zip\" /d:b:\\games"] + HEAD +
           [item("OK", n, s) for n, s in MANY[:9]] +
           [item("", MANY[9][0], MANY[9][1], True, "  37%")]},
 {"id": "execucao-fim", "tab": "execução: fim", "title": "Execução: fim (lista rolou, moldura de resumo embaixo)",
  "note": "Com muitos arquivos a lista rola e a moldura de cima sai da tela; no fim, uma segunda "
          "moldura traz o resumo e o prompt volta embaixo dela.",
  "lines": [item("OK", n, s) for n, s in MANY[10:13]] +
           [item("SKIP", MANY[13][0], MANY[13][1])] +
           [item("OK", n, s) for n, s in MANY[14:17]] +
           [item("BAD", MANY[17][0], MANY[17][1])] +
           [item("OK", n, s) for n, s in MANY[18:21]] +
           [item("ERR 07", MANY[21][0], MANY[21][1])] +
           [item("OK", n, s) for n, s in MANY[22:]] +
           box(["Done: 19 files, 4 folders, 302.120 bytes in 1:31.",
                "\u00ab1 skipped\u00bb (exists, /O to overwrite)   \u00ab1 bad CRC\u00bb   \u00ab1 error\u00bb",
                "Free: 26.960.856 bytes on B:"]) + [P]},
 {"id": "execucao-esc", "tab": "execução: ESC", "title": "Execução interrompida com ESC",
  "note": "A linha do item interrompido fica em verde com STOP; a moldura de resumo diz o que foi "
          "gravado antes e que o arquivo incompleto foi apagado.",
  "lines": [P + "unziplfn \"pixel racer.zip\" /d:b:\\games"] + HEAD +
           [item("OK", n, s) for n, s in MANY[:4]] +
           [item("STOP", MANY[4][0], MANY[4][1])] +
           box(["\u00abStopped by user.\u00bb The unfinished file was removed.",
                "Done: 3 files, 1 folder, 43.017 bytes before the stop."]) + [P]},
 {"id": "execucao-velha", "tab": "(antes) grade", "title": "Versão anterior, recusada: grade dentro da moldura",
  "note": "Fica só para comparação: a lista de arquivos presa numa grade dentro da moldura.",
  "lines": run_screen(2, 2, "41%", [
     " Now : «Title Screen Picture.sc8»                                   41%",
     " Done: 2 of 9 files   30.729 of 182.304 bytes      Free on B: 27.262.976 bytes",
  ])},

 {"id": "ajuda", "tab": "/?", "title": "Ajuda (/? ou sem argumentos)",
  "note": "Mesmo arranjo do UNKAGO: opções à esquerda, exemplos do /D na linha de baixo. "
          "A última frase explica o que só o UNZIPLFN faz.",
  "lines": [
   P + "unziplfn /?",
   BANNER,
   "",
   "Usage: UNZIPLFN [switches] archive [members...]",
   "",
   "  \u00ab/D:path\u00bb  extract into path, made if missing:",
   "            B:   B:\\TEST   \\TEMP   TEMP\\FILES",
   "  \u00ab/L\u00bb       list the archive, extract nothing",
   "  \u00ab/T\u00bb       test: check every CRC, write nothing",
   "  \u00ab/O\u00bb       overwrite files that already exist",
   "  \u00ab/V\u00bb       verbose: size, method and 8.3 name of each item",
   "  \u00ab/Q\u00bb       quiet: errors only",
   "  \u00ab/?\u00bb       this text",
   "",
   "Members may use * and ? and match the long names. Naming a directory",
   "extracts everything under it. ESC or CTRL+STOP stops cleanly.",
   "",
   "Long names are written on Nextor FAT16 drives; other drives get 8.3 names.",
   "",
   P]},
 {"id": "extrair", "tab": "padrão", "title": "Extrair, sem opções",
  "note": "Uma linha por item. O nome mostrado é o do ZIP (o longo). No fim, o resumo. "
          "Cabeçalho diz se o destino recebe nomes longos.",
  "lines": [
   P + "unziplfn \"pixel racer.zip\" /d:b:\\games",
   BANNER,
   "Archive: PIXELR~1.ZIP   9 files, 2 folders, 182.304 bytes",
   "Target : B:\\GAMES   \u00abNextor FAT16: long names on\u00bb",
   "",
   "  OK  Pixel Racer Deluxe/",
   "  OK  Pixel Racer Deluxe/Read Me First.txt",
   "  OK  Pixel Racer Deluxe/PRACER.COM",
   "  OK  Pixel Racer Deluxe/Title Screen Picture.sc8",
   "  OK  Pixel Racer Deluxe/Track Data Level 1.dat",
   "  OK  Pixel Racer Deluxe/Track Data Level 2.dat",
   "  OK  Pixel Racer Deluxe/Soundtrack/",
   "  OK  Pixel Racer Deluxe/Soundtrack/01 Title Theme.mwm",
   "  OK  Pixel Racer Deluxe/Soundtrack/02 Race Day.mwm",
   "  OK  Pixel Racer Deluxe/Soundtrack/Instrument Kit.mwk",
   "",
   "9 files, 2 folders, 182.304 bytes in 0:48.  No errors.",
   "",
   P]},
 {"id": "verbose", "tab": "/V", "title": "Verbose (/V)",
  "note": "Duas linhas por item: o nome do ZIP e, embaixo, o caminho 8.3 gravado, o tamanho, "
          "o método com a taxa, o CRC e se ganhou nome longo.",
  "lines": [
   P + "unziplfn \"pixel racer.zip\" /d:b:\\games /v",
   BANNER,
   "Archive: PIXELR~1.ZIP   9 files, 2 folders, 182.304 bytes",
   "Target : B:\\GAMES   \u00abNextor FAT16: long names on\u00bb",
   "",
   "\u00abPixel Racer Deluxe/\u00bb",
   "  -> PIXELRAC\\                                   folder      LFN  OK",
   "\u00abPixel Racer Deluxe/Read Me First.txt\u00bb",
   "  -> PIXELRAC\\README~1.TXT      4.210  Deflate 62%  CRC 0CB81822  LFN  OK",
   "\u00abPixel Racer Deluxe/PRACER.COM\u00bb",
   "  -> PIXELRAC\\PRACER.COM       26.519  Deflate 31%  CRC 91A19265  8.3  OK",
   "\u00abPixel Racer Deluxe/Title Screen Picture.sc8\u00bb",
   "  -> PIXELRAC\\TITLES~1.SC8     54.279  Deflate 48%  CRC 650F0AEE  LFN  OK",
   "\u00abPixel Racer Deluxe/Track Data Level 1.dat\u00bb",
   "  -> PIXELRAC\\TRACKD~1.DAT      8.192  Store         CRC 2EA8E479  LFN  OK",
   "\u00abPixel Racer Deluxe/Track Data Level 2.dat\u00bb",
   "  -> PIXELRAC\\TRACKD~2.DAT      8.192  Store         CRC 76526C12  LFN  OK",
   "\u00abPixel Racer Deluxe/Soundtrack/01 Title Theme.mwm\u00bb",
   "  -> PIXELRAC\\SOUNDTRA\\01TITL~1.MWM  11.000  Deflate 44%  CRC 69EF2C45  LFN OK",
   "",
   "9 files, 2 folders, 182.304 bytes in 0:51.  No errors.",
   P]},
 {"id": "listar", "tab": "/L", "title": "Listar (/L), em caixa como o HotDIR",
  "note": "Tabela com as linhas de caixa do MSX (o DOS imprime com o prefixo 01h). "
          "Nada é gravado. Pastas aparecem como <Dir>; o nome é sempre o longo.",
  "lines": [P + "unziplfn \"pixel racer.zip\" /l", BANNER] + table([
     ["Pixel Racer Deluxe/", "<Dir>", "", "", "28-11-26"],
     [" Read Me First.txt", "4.210", "1.600", "Deflate", "28-11-26"],
     [" PRACER.COM", "26.519", "18.298", "Deflate", "28-11-26"],
     [" Title Screen Picture.sc8", "54.279", "28.225", "Deflate", "27-11-26"],
     [" Track Data Level 1.dat", "8.192", "8.192", "Store", "27-11-26"],
     [" Track Data Level 2.dat", "8.192", "8.192", "Store", "27-11-26"],
     [" Soundtrack/", "<Dir>", "", "", "26-11-26"],
     ["  01 Title Theme.mwm", "11.000", "6.160", "Deflate", "26-11-26"],
     ["  02 Race Day.mwm", "38.712", "21.291", "Deflate", "26-11-26"],
     ["  Instrument Kit.mwk", "31.200", "17.472", "Deflate", "26-11-26"],
   ], ["9 files, 2 folders   182.304 bytes   packed 109.430 (60%)",
       "Long names: \u00abon\u00bb for Nextor FAT16 targets.", "", P])},
 {"id": "testar", "tab": "/T", "title": "Testar (/T), com um erro de CRC",
  "note": "Descompacta tudo sem gravar e confere o CRC. O item com defeito diz o CRC lido e o esperado.",
  "lines": [
   P + "unziplfn \"pixel racer.zip\" /t",
   BANNER,
   "Archive: PIXELR~1.ZIP   9 files, 2 folders, 182.304 bytes",
   "Testing, nothing is written.",
   "",
   "  OK  Pixel Racer Deluxe/Read Me First.txt",
   "  OK  Pixel Racer Deluxe/PRACER.COM",
   "  OK  Pixel Racer Deluxe/Title Screen Picture.sc8",
   "  OK  Pixel Racer Deluxe/Track Data Level 1.dat",
   "  OK  Pixel Racer Deluxe/Track Data Level 2.dat",
   "  OK  Pixel Racer Deluxe/Soundtrack/01 Title Theme.mwm",
   " \u00abBAD\u00bb Pixel Racer Deluxe/Soundtrack/02 Race Day.mwm",
   "      CRC 1A2B3C4D, expected 5E6F7081",
   "  OK  Pixel Racer Deluxe/Soundtrack/Instrument Kit.mwk",
   "",
   "8 files OK, \u00ab1 bad\u00bb.",
   "",
   P]},
 {"id": "existe", "tab": "existe / /O", "title": "Arquivos que já existem: sem /O e com /O",
  "note": "Sem /O nada é substituído e o resumo lembra a opção. Com /O, o arquivo antigo "
          "e o nome longo antigo saem antes de gravar o novo.",
  "lines": [
   P + "unziplfn \"pixel racer.zip\" /d:b:\\games",
   BANNER,
   "Target : B:\\GAMES   \u00abNextor FAT16: long names on\u00bb",
   "",
   "  OK  Pixel Racer Deluxe/",
   " SKIP Pixel Racer Deluxe/Read Me First.txt       already exists",
   " SKIP Pixel Racer Deluxe/PRACER.COM              already exists",
   "  OK  Pixel Racer Deluxe/Track Data Level 2.dat",
   "",
   "1 file, 0 folders written. 2 skipped: use /O to overwrite.",
   "",
   P + "unziplfn \"pixel racer.zip\" /d:b:\\games /o",
   BANNER,
   "Target : B:\\GAMES   \u00abNextor FAT16: long names on\u00bb",
   "",
   "  OK  Pixel Racer Deluxe/",
   " \u00abNEW\u00bb Pixel Racer Deluxe/Read Me First.txt       replaced",
   " \u00abNEW\u00bb Pixel Racer Deluxe/PRACER.COM              replaced",
   "  OK  Pixel Racer Deluxe/Track Data Level 2.dat",
   "",
   "3 files written, 2 replaced.  No errors.",
   P]},
 {"id": "membros", "tab": "membros", "title": "Só alguns membros, com * e ?",
  "note": "Os filtros comparam com o nome longo. Nomear uma pasta extrai tudo abaixo dela.",
  "lines": [
   P + "unziplfn \"pixel racer.zip\" /d:\\music \"*/Soundtrack\" *.txt",
   BANNER,
   "Target : A:\\MUSIC   \u00abNextor FAT16: long names on\u00bb",
   "Members: */Soundtrack   *.txt",
   "",
   "  OK  Pixel Racer Deluxe/Read Me First.txt",
   "  OK  Pixel Racer Deluxe/Soundtrack/",
   "  OK  Pixel Racer Deluxe/Soundtrack/01 Title Theme.mwm",
   "  OK  Pixel Racer Deluxe/Soundtrack/02 Race Day.mwm",
   "  OK  Pixel Racer Deluxe/Soundtrack/Instrument Kit.mwk",
   "",
   "4 files, 2 folders, 85.122 bytes in 0:22.  No errors.  5 not selected.",
   "",
   P]},
 {"id": "interromper", "tab": "ESC", "title": "Interromper com ESC ou CTRL+STOP (ajuste 08)",
  "note": "O arquivo em andamento é apagado junto com o nome longo reservado. Os anteriores ficam.",
  "lines": [
   P + "unziplfn \"pixel racer.zip\" /d:b:\\games",
   BANNER,
   "Target : B:\\GAMES   \u00abNextor FAT16: long names on\u00bb",
   "",
   "  OK  Pixel Racer Deluxe/",
   "  OK  Pixel Racer Deluxe/Read Me First.txt",
   "  OK  Pixel Racer Deluxe/PRACER.COM",
   " \u00abSTOP\u00bb Pixel Racer Deluxe/Title Screen Picture.sc8   41%",
   "",
   "\u00abStopped by user.\u00bb The unfinished file was removed.",
   "2 files, 1 folder written before the stop.",
   "",
   P]},
 {"id": "quiet", "tab": "/Q", "title": "Silencioso (/Q)",
  "note": "Sem banner e sem lista. Só aparece o que deu errado.",
  "lines": [
   P + "unziplfn \"pixel racer.zip\" /d:b:\\games /q",
   P + "unziplfn \"old demo.zip\" /d:b:\\games /q",
   "\u00abError\u00bb Old Demo/MUSIC.MWM: CRC 1A2B3C4D, expected 5E6F7081",
   P]},
 {"id": "sem-lfn", "tab": "8.3", "title": "Destino sem FAT16 do Nextor (só 8.3) e aviso de espaço",
  "note": "Em MSX-DOS 2 puro, disquete ou RAM disk o cabeçalho avisa uma vez. Quando falta espaço "
          "no diretório para o nome longo, o item sai em 8.3 com aviso (ajuste 05).",
  "lines": [
   P + "unziplfn \"pixel racer.zip\" /d:h:",
   BANNER,
   "Target : H:\\   \u00ab8.3 names only: not a Nextor FAT16 drive\u00bb",
   "",
   "  OK  Pixel Racer Deluxe/                   -> PIXELRAC",
   "  OK  Pixel Racer Deluxe/Read Me First.txt  -> PIXELRAC\\README~1.TXT",
   "  OK  Pixel Racer Deluxe/PRACER.COM         -> PIXELRAC\\PRACER.COM",
   "  OK  Pixel Racer Demo/                     -> «PIXELRAC.001»",
   "  OK  Pixel Racer Demo/DEMO.COM             -> PIXELRAC.001\\DEMO.COM",
   "",
   "4 files, 2 folders, 41.017 bytes in 0:11.  No errors.",
   "",
   P + "unziplfn big.zip /d:b:\\full",
   BANNER,
   "Target : B:\\FULL   \u00abNextor FAT16: long names on\u00bb",
   "",
   "  OK  Collected Works/Chapter One.txt",
   "  OK  Collected Works/Chapter Two.txt",
   " \u00ab8.3\u00bb Collected Works/Chapter Three.txt   no room for long name",
   "",
   "3 files, 1 folder.  1 kept its 8.3 name only.",
   P]},
]

COLS, ROWS = 80, 24
bad = []
for s in screens:
    if len(s["lines"]) > ROWS: bad.append("%s: %d linhas" % (s["id"], len(s["lines"])))
    for i, l in enumerate(s["lines"]):
        n = len(l.replace("\u00ab", "").replace("\u00bb", ""))
        if n > COLS: bad.append("%s linha %d: %d colunas" % (s["id"], i, n))
if bad:
    print("\n".join(bad)); sys.exit(1)

tpl = open(os.path.join(here, "modelo.html"), encoding="utf-8").read()
out = tpl.replace("/*FONT*/", json.dumps(font_b64)).replace("/*SCREENS*/", json.dumps(screens, ensure_ascii=False))
dst = os.path.join(here, "saida_proposta.html")
open(dst, "w", encoding="utf-8").write(out)
print("ok:", dst, len(out), "bytes,", len(screens), "telas")
