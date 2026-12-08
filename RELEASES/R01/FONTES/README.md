# UNZIPLFN para MSX

Descompactador ZIP para MSX2 com CPU Z80, voltado a MSX-DOS 2 e Nextor 2/3.
O requisito principal é preservar os nomes longos do ZIP ao extrair para FAT16.

## Estratégia

- O DOS cria e grava o arquivo usando um nome curto 8.3 válido.
- Em Nextor sobre FAT16, o programa usa `_RDDRV` e `_WRDRV` para acrescentar
  as entradas VFAT LFN correspondentes ao nome original, antes da entrada 8.3.
- A entrada curta continua sendo a identidade usada pelo MSX-DOS/Nextor; sistemas
  com VFAT apresentam o nome longo.
- Em MSX-DOS 2 sem extensão de FAT16/LFN, a extração fica limitada a nomes 8.3.
  O formato e as chamadas disponíveis nessa configuração não permitem prometer
  a gravação segura de LFN em FAT16.

## Formato ZIP previsto

Primeira versão: ZIP clássico de um único volume, sem criptografia, métodos
`STORE` (0) e `DEFLATE` (8), diretório central presente, sem ZIP64. A entrada
local fornece a posição dos dados; o diretório central fornece tamanhos, CRC e
nomes confiáveis para o processamento. Nomes com flag UTF-8 são decodificados
como UTF-8; os demais seguem CP437.

## Segurança e limites

- Rejeitar caminhos absolutos, prefixo de unidade, componentes `..`, bytes NUL,
  métodos desconhecidos, criptografia e arquivos ZIP divididos.
- Converter caminhos ZIP `/` para componentes de diretório MSX e criar pais antes
  dos filhos.
- Verificar o tamanho descompactado e CRC-32 antes de considerar um arquivo válido.
- Não substituir arquivo existente silenciosamente.
- LFN é gravado somente quando o programa detecta Nextor e uma unidade FAT16
  acessível por chamadas de setor bruto. Se não houver espaço contíguo suficiente
  no diretório, informar a limitação e não escrever uma sequência LFN parcial.

## Estado

O diretório de trabalho original estava vazio. Já há módulos para nomes VFAT,
aliases 8.3, saneamento de caminhos ZIP, estruturas do diretório central, CRC-32,
DEFLATE raw, wrappers de chamadas DOS e leitura/gravação de entradas LFN em FAT16.
O fluxo de extração, a entrada do programa e o build para gerar `UNZIPLFN.COM`
também estão definidos. Falta compilar e validar em emulador/MSX, principalmente
a coerência de cache entre `_WRDRV` e as operações de diretório do kernel, além
de colisões e nomes ZIP de canto.

## Referências técnicas

- [Nextor 2.0 Programmer's Reference](https://www.konamiman.com/msx/nextor/docs/Nextor%202.0%20Programmers%20Reference.pdf)
- [Nextor 3.0 Programmer's Reference](https://github.com/Konamiman/Nextor/blob/master/docs/Nextor_3.0_Programmers_Reference.md)
- [MSX-DOS 2 Function Specification](https://map.grauw.nl/resources/dos2_functioncalls.php)
