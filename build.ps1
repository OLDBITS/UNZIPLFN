param([switch]$Diag)  # -Diag: variante de diagnostico em build_diag\ (nao e release)
$ErrorActionPreference = 'Stop'

# Build do UNZIPLFN.COM (SDCC 4.6.4, padrao da pasta MSX2_SDCC).
# Duas regioes (decisao P2 opcao a, 2026-11-29):
#  - BAIXA (_CODE e dados): tudo o que roda com a janela de 32 KB do DEFLATE
#    mapeada na pagina 2 -> tem de terminar ate 8000h;
#  - ALTA (_CODE2): o resto do codigo -> pode passar de 8000h, ate C000h
#    (a pilha fica na pagina 3). O inflate devolve a pagina 2 antes de voltar.

$sdccBin = 'C:\SDCC\bin'
$env:Path = "$sdccBin;$env:Path"
$src = Join-Path $PSScriptRoot 'src'
$outDir = Join-Path $PSScriptRoot ($(if ($Diag) { 'build_diag' } else { 'build' }))
$diagFlag = $(if ($Diag) { '-DUNZIP_DIAG' } else { '-DUNZIP_RELEASE' })
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
Get-ChildItem $outDir -File | Remove-Item

function Invoke-Step($what, [scriptblock]$cmd) {
    $out = & $cmd 2>&1
    $out | ForEach-Object { Write-Output "  $_" }
    if ($LASTEXITCODE -ne 0) { throw "FALHOU: $what" }
}

$objects = @()
foreach ($asm in 'crt0', 'window') {
    $rel = Join-Path $outDir "$asm.rel"
    Invoke-Step "$asm.s" { sdasz80 -o $rel (Join-Path $src "$asm.s") }
    $objects += $rel
}
# ajuste 14b (2026-12-03): fat16_lfn e vfat_lfn foram para a regiao BAIXA (nao
# usam a janela do DEFLATE; a regiao alta estourou C800h em 638 bytes).
$low = @('dos2_api', 'dos2_call', 'crc32', 'inflate', 'lowio', 'fat16_lfn', 'vfat_lfn')
$high = @('main', 'ui', 'zip_format', 'zip_reader', 'zip_path',
          'shortname', 'zip_extract')
foreach ($name in $low + $high) {
    $rel = Join-Path $outDir "$name.rel"
    $seg = $(if ($high -contains $name) { @('--codeseg', 'CODE2', '--constseg', 'CODE2') } else { @() })
    Invoke-Step "$name.c" { sdcc -mz80 --sdcccall 1 $diagFlag @seg -I $src -c -o $rel (Join-Path $src "$name.c") }
    if ((Get-Item $rel).Length -eq 0) { throw "FALHOU: $name.rel vazio" }
    $objects += $rel
}

$ihx = Join-Path $outDir 'UNZIPLFN.ihx'
$com = Join-Path $outDir 'UNZIPLFN.COM'
Invoke-Step 'link' { sdcc -mz80 --sdcccall 1 --no-std-crt0 --code-loc 0x0140 --data-loc 0 -o $ihx $objects }
Invoke-Step 'sdobjcopy' { sdobjcopy -I ihex -O binary --gap-fill 0 $ihx $com }

$map = Get-Content (Join-Path $outDir 'UNZIPLFN.map')
function Get-Sym($name) {
    $l = $map | Where-Object { $_ -match "\b([0-9A-F]{8})\s+$([regex]::Escape($name))\b" } | Select-Object -First 1
    if (-not $l) { throw "FALHOU: $name nao encontrado no mapa" }
    $null = $l -match "\b([0-9A-F]{8})\s+$([regex]::Escape($name))\b"
    return [Convert]::ToInt32($Matches[1], 16)
}
$lowEnd = Get-Sym '_image_end'
$highStart = Get-Sym 's__CODE2'
$highEnd = $highStart + (Get-Sym 'l__CODE2')
if ($lowEnd -gt 0x8000) { throw ('FALHOU: regiao baixa termina em {0:X4}h, passa de 8000h' -f $lowEnd) }
# Limite da regiao alta: C800h. Pilha MEDIDA em 2026-11-29 (variante -Diag,
# bateria completa): fundo em CD05h no openMSX, que comeca a pilha em D806h
# -> ~2,8 KB. No Expert 3 (topo D606h) o fundo fica em ~CB05h: C800h deixa
# ~1,3 KB de folga. (Antes era C000h, sem medida.)
# 2026-12-04: C800h -> C85Ah (+90 bytes, pedido do usuario). Folga ate o fundo
# da pilha medido no Expert 3 (CB05h): ~690 bytes.
$highLimit = $(if ($Diag) { 0xD000 } else { 0xC85A })
if ($highEnd -gt $highLimit) { throw ('FALHOU: regiao alta termina em {0:X4}h, passa de {1:X4}h' -f $highEnd, $highLimit) }
Write-Output ('UNZIPLFN.COM = {0} bytes; baixa ate {1:X4}h (limite 8000h); alta {2:X4}h-{3:X4}h (limite {4:X4}h)' -f (Get-Item $com).Length, $lowEnd, $highStart, $highEnd, $highLimit)
