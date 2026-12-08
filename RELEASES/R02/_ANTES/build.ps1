param([switch]$Diag)  # -Diag: variante de diagnostico em build_diag\ (nao e release)
$ErrorActionPreference = 'Stop'

# Build do UNZIPLFN.COM (SDCC 4.6.4, padrao da pasta MSX2_SDCC).
# Para em qualquer erro e confere que a imagem termina abaixo de 8000h:
# a pagina 2 e usada pela janela de 32 KB do DEFLATE (window.s).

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
$cSources = @(
    'main', 'dos2_api', 'dos2_call', 'zip_format', 'zip_reader', 'zip_path',
    'vfat_lfn', 'shortname', 'crc32', 'inflate', 'fat16_lfn', 'zip_extract'
)
foreach ($name in $cSources) {
    $rel = Join-Path $outDir "$name.rel"
    Invoke-Step "$name.c" { sdcc -mz80 --sdcccall 1 $diagFlag -I $src -c -o $rel (Join-Path $src "$name.c") }
    if ((Get-Item $rel).Length -eq 0) { throw "FALHOU: $name.rel vazio" }
    $objects += $rel
}

$ihx = Join-Path $outDir 'UNZIPLFN.ihx'
$com = Join-Path $outDir 'UNZIPLFN.COM'
Invoke-Step 'link' { sdcc -mz80 --sdcccall 1 --no-std-crt0 --code-loc 0x0140 --data-loc 0 -o $ihx $objects }
Invoke-Step 'sdobjcopy' { sdobjcopy -I ihex -O binary --gap-fill 0 $ihx $com }

$map = Get-Content (Join-Path $outDir 'UNZIPLFN.map')
$endLine = $map | Where-Object { $_ -match '\b([0-9A-F]{8})\s+_image_end\b' } | Select-Object -First 1
if (-not $endLine) { throw 'FALHOU: _image_end nao encontrado no mapa' }
$null = $endLine -match '\b([0-9A-F]{8})\s+_image_end\b'
$end = [Convert]::ToInt32($Matches[1], 16)
if ($end -gt 0x8000) { throw ('FALHOU: imagem termina em {0:X4}h, passa de 8000h' -f $end) }
Write-Output ('UNZIPLFN.COM = {0} bytes; dados ate {1:X4}h (limite 8000h)' -f (Get-Item $com).Length, $end)
