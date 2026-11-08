<#
.SYNOPSIS
    校验门禁基线 out/base/manifest.json 与磁盘文件是否一致（纯哈希校验）。

.DESCRIPTION
    gates.ps1 的 G2/G3/G4/G11 判据本质是哈希比对，不依赖 dotnet 与 CLI 进程。
    本脚本用于无法运行 native exe 的受限环境（例如 agent 沙箱中的 PowerShell 5.1），
    在门禁无法整体执行时，仍可确认基线本身是否完好。

    每个 fixture 检查六类产物的哈希：
        source             -> sha256
        json               -> jsonSha
        svg                -> svgSha256
        convertSameVersion -> convertSha256
        png                -> pngSha256
        pngL               -> pngLSha256
    并校验 byteIdentical 标记与 convertSha256 / sha256 是否自洽。

.EXAMPLE
    .\tools\verify-baseline.ps1

.EXAMPLE
    .\tools\verify-baseline.ps1 -Repo E:\Project\DwgParser
#>
[CmdletBinding()]
param(
    [string]$Repo = ''
)

$ErrorActionPreference = 'Stop'

if ([string]::IsNullOrEmpty($Repo)) {
    $Repo = Split-Path -Parent $PSScriptRoot
}

$manifestPath = Join-Path $Repo 'out\base\manifest.json'
if (-not (Test-Path -LiteralPath $manifestPath)) {
    Write-Host "[FAIL] 基线清单缺失：$manifestPath" -ForegroundColor Red
    exit 1
}

$manifest = Get-Content -LiteralPath $manifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
if (-not $manifest.fixtures) {
    Write-Host "[FAIL] manifest.json 中没有 fixtures" -ForegroundColor Red
    exit 1
}

$ok = 0
$problems = New-Object System.Collections.ArrayList

foreach ($f in $manifest.fixtures) {
    $pairs = @(
        @{ Name = 'source';  Hash = $f.sha256;        Path = $f.source },
        @{ Name = 'json';    Hash = $f.jsonSha;       Path = $f.json },
        @{ Name = 'svg';     Hash = $f.svgSha256;     Path = $f.svg },
        @{ Name = 'convert'; Hash = $f.convertSha256; Path = $f.convertSameVersion },
        @{ Name = 'png';     Hash = $f.pngSha256;     Path = $f.png },
        @{ Name = 'pngL';    Hash = $f.pngLSha256;    Path = $f.pngL }
    )

    foreach ($pair in $pairs) {
        if ([string]::IsNullOrEmpty($pair.Hash)) { continue }

        $filePath = $pair.Path
        if (-not [System.IO.Path]::IsPathRooted($filePath)) {
            $filePath = Join-Path $Repo $filePath
        }

        if (-not (Test-Path -LiteralPath $filePath)) {
            [void]$problems.Add(("{0}/{1}: 文件缺失 [{2}]" -f $f.stem, $pair.Name, $pair.Path))
            continue
        }

        $actual = (Get-FileHash -LiteralPath $filePath -Algorithm SHA256).Hash.ToLower()
        if ($actual -ne $pair.Hash.ToLower()) {
            [void]$problems.Add(("{0}/{1}: 哈希不符" -f $f.stem, $pair.Name))
        }
        else {
            $ok++
        }
    }

    $shouldBeIdentical = ($f.convertSha256 -eq $f.sha256)
    if ($shouldBeIdentical -ne [bool]$f.byteIdentical) {
        [void]$problems.Add(("{0}: byteIdentical 与哈希不自洽（convertSha256 vs sha256）" -f $f.stem))
    }
}

Write-Host ''
Write-Host ('fixtures: {0}   哈希一致项: {1}   异常: {2}' -f $manifest.fixtures.Count, $ok, $problems.Count)
Write-Host ('manifest 记录: created={0} updated={1}' -f $manifest.created, $manifest.updated)

if ($problems.Count -gt 0) {
    $problems | ForEach-Object { Write-Host ('  [MISMATCH] ' + $_) -ForegroundColor Red }
    Write-Host ''
    Write-Host '[FAIL] 基线已漂移：请检查是否误改 out/base，或按需执行 gates.ps1 -Rebaseline' -ForegroundColor Red
    exit 1
}

Write-Host ''
Write-Host '[PASS] 基线完好：所有哈希与磁盘文件一致，byteIdentical 标记自洽' -ForegroundColor Green
exit 0