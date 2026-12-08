# Algoritmo e desenho do UNZIPLFN

## Causa do defeito

O nome longo VFAT não substitui o nome 8.3: ele é uma sequência de entradas de
diretório com atributo `0x0F`, checksum do nome curto e unidades UTF-16. Essas
entradas precisam ficar imediatamente antes da entrada 8.3. A interface comum
de arquivos do MSX-DOS/Nextor opera pelo nome curto; portanto criar somente o
arquivo pela API de DOS grava os dados, mas não recria a sequência LFN do ZIP.

Nextor oferece leitura e escrita de setores por `_RDDRV` e `_WRDRV`, inclusive
em FAT16. A interface antiga `_RDABS`/`_WRABS` não é apropriada para FAT16 no
Nextor. O MSX-DOS 2 padrão não tem FAT16/LFN nativos, então o modo compatível com
ele não pode prometer a preservação LFN sem uma extensão específica do kernel.

## Fluxo ZIP

1. Abrir o ZIP por handle DOS e obter seu tamanho.
2. Procurar o EOCD nos últimos 65.557 bytes. Rejeitar ZIP multidisco, ZIP64,
   criptografia e diretório central fora do arquivo.
3. Percorrer cada registro do diretório central. Validar limites de comprimento,
   tamanho comprimido, nome, flags e método antes de acessar os dados.
4. Normalizar o nome: tratar `/` como separador; rejeitar caminhos absolutos,
   letras de unidade, `..`, NUL e componentes inválidos. Não concatenar um nome
   de arquivo diretamente a um caminho de saída sem validar cada componente.
5. Converter cada componente do nome para unidades UTF-16. Para a entrada curta,
   gerar um alias 8.3 válido, determinístico e sem colisão no diretório de destino.
6. Para uma pasta, criar a entrada LFN/8.3 de diretório e inicializar a pasta.
   Para um arquivo, preparar a sequência LFN (quando FAT16/Nextor estiver ativo),
   criar o alias curto pelo DOS, e então extrair os dados.
7. Para `STORE`, copiar exatamente o tamanho comprimido. Para `DEFLATE`, iniciar
   o bit reader após o cabeçalho local, decodificar blocos stored/fixed/dynamic,
   e usar uma janela circular de 32 KiB para referências LZ77.
8. Atualizar CRC-32 e contagem de saída enquanto grava em blocos grandes pelo
   handle DOS. Ao fim, exigir tamanho e CRC iguais aos valores do diretório central.
9. Em erro, fechar handles e remover a saída incompleta quando for seguro; nunca
   deixar uma sequência LFN sem sua entrada curta correspondente.

## Construção das entradas VFAT

Para nome com `L` unidades UTF-16, o número de entradas é `ceil(L/13)`, no máximo
20. Cada entrada tem 32 bytes: ordinal, três campos de 5+6+2 unidades UTF-16,
atributo `0x0F`, tipo zero, checksum de 11 bytes da entrada curta, e cluster zero.
As entradas são gravadas na ordem ordinal `N|0x40`, `N-1`, ..., `1`, seguidas da
entrada curta. O último grupo é terminado com `0x0000` e preenchido com `0xFFFF`
quando há espaço sobrando.

O CRC de nome curto usa rotação à direita de um bit e soma de cada byte dos 11
caracteres 8.3. O alias é gerado em maiúsculas, substituindo caracteres não
permitidos, e recebe `~n` quando houver colisão. A busca de colisões deve incluir
arquivos e diretórios já existentes.

## Gravação segura em FAT16

Antes de criar o alias, o módulo FAT16 lê o BPB e calcula a região da raiz e o
início dos dados. Para subpastas, percorre a cadeia FAT16 até o cluster de
diretório correspondente. A inserção exige `N+1` posições livres consecutivas
começando na primeira posição que o DOS usaria para criar a entrada curta. As
entradas LFN são preparadas primeiro; o DOS então encontra o próximo slot livre e
cria o alias logo depois. Se a região não couber, a operação falha de modo
explícito sem escrever uma LFN incompleta.

Cada alteração de setor deve ser feita como read-modify-write, preservando os
outros 16 registros do setor. O módulo deve validar assinatura/BPB, FAT16 e
limites da partição, espelhar mudanças de FAT caso a expansão de diretório venha
a ser adicionada, e propagar qualquer erro de leitura/escrita. Uma falha de
gravação após escrever parte das entradas LFN precisa limpar os slots já
escritos ou abortar antes de criar o arquivo.

## Próximos módulos

- `dos2`: wrappers Z80 para handles, seek, leitura, escrita, criação, diretórios,
  transferência de setores e detecção de DOS/Nextor.
- `zip`: EOCD, diretório central, limites e saneamento de caminhos.
- `inflate`: DEFLATE RFC 1951 e CRC-32.
- `fat16`: leitura BPB/FAT, navegação de diretórios e gravação VFAT.
- `main`: opções, progresso e política de substituição.
