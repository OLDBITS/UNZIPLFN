$ErrorActionPreference = 'Stop'

$outDir = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$sdccPath = (Get-Command sdcc -ErrorAction Stop).Source
$makebinPath = (Get-Command makebin -ErrorAction Stop).Source
$cSources = @(
    'msxdos_startup', 'main', 'dos2_api', 'dos2_call', 'zip_format',
    'zip_reader', 'zip_path', 'vfat_lfn', 'shortname', 'crc32', 'inflate',
    'fat16_lfn', 'zip_extract'
)
$objects = @()

foreach ($sourceName in $cSources) {
    $sourcePath = Join-Path $PSScriptRoot "src\$sourceName.c"
    $objectPath = Join-Path $outDir "$sourceName.rel"
    & $sdccPath -mz80 --sdcccall 1 -I (Join-Path $PSScriptRoot 'src') -c -o $objectPath $sourcePath
    if ($LASTEXITCODE -ne 0) { throw "SDCC failed for $sourceName.c" }
    $objects += $objectPath
}

$ihxPath = Join-Path $outDir 'UNZIPLFN.ihx'
$comPath = Join-Path $outDir 'UNZIPLFN.COM'
& $sdccPath -mz80 --sdcccall 1 --code-loc 0x0100 --data-loc 0x8000 --no-std-crt0 -o $ihxPath $objects
if ($LASTEXITCODE -ne 0) { throw 'SDCC link failed.' }
& $makebinPath -p -o 256 $ihxPath $comPath
if ($LASTEXITCODE -ne 0) { throw 'makebin failed.' }

Write-Output "Built $comPath"
