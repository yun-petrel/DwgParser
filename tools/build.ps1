<#
.SYNOPSIS
    构建 DwgParser 解决方案（自带环境修复）。

.DESCRIPTION
    本仓库在 agent / CI 等受限环境下会遇到两类 NuGet 故障，本脚本统一规避：

    1) 环境变量缺失：进程中没有 ProgramFiles、ProgramFiles(x86)、CommonProgramFiles、
       CommonProgramFiles(x86) 时，NuGet 计算机器级配置目录会得到 null，
       报 "Value cannot be null. (Parameter 'path1')"。
    2) MSBuild 常驻节点复用：旧节点进程带着过期环境被复用，同样报上述错误。

    脚本会补齐缺失的变量，并全程使用 -nodeReuse:false 强制新起节点。

.PARAMETER Configuration
    构建配置，Debug（默认）或 Release。

.PARAMETER RestoreOnly
    只执行 restore，不构建。

.PARAMETER OutputDir
    可选输出目录。解决方案级 -o 所有项目会输出到同一目录，仅用于临时校验，
    不要用于正式产物。

.EXAMPLE
    .\tools\build.ps1

.EXAMPLE
    .\tools\build.ps1 -Configuration Release

.EXAMPLE
    .\tools\build.ps1 -RestoreOnly
#>
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug',

    [switch]$RestoreOnly,

    [string]$OutputDir
)

$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent $PSScriptRoot
$sln = Join-Path $repo 'DwgParser.sln'
if (-not (Test-Path -LiteralPath $sln)) { throw "未找到解决方案：$sln" }

# ---- 1. 补齐 NuGet / MSBuild 依赖的 Windows 环境变量（仅在缺失时设置，不改全局） ----
$expectedEnv = [ordered]@{
    'ProgramFiles'            = 'C:\Program Files'
    'ProgramFiles(x86)'       = 'C:\Program Files (x86)'
    'CommonProgramFiles'      = 'C:\Program Files\Common Files'
    'CommonProgramFiles(x86)' = 'C:\Program Files (x86)\Common Files'
}
foreach ($key in $expectedEnv.Keys) {
    $current = [Environment]::GetEnvironmentVariable($key)
    if ([string]::IsNullOrEmpty($current)) {
        [Environment]::SetEnvironmentVariable($key, $expectedEnv[$key])
        Write-Host "[env] 补齐缺失变量 $key = $($expectedEnv[$key])" -ForegroundColor Yellow
    }
}

# ---- 2. 禁用 MSBuild 节点复用，避免复用到环境过期的常驻进程 ----
$env:MSBUILDDISABLENODEREUSE = '1'

# ---- 3. 定位 dotnet ----
$dotnet = $null
$cmd = Get-Command dotnet -ErrorAction SilentlyContinue
if ($cmd) { $dotnet = $cmd.Source }
if (-not $dotnet) {
    $candidate = Join-Path $env:ProgramFiles 'dotnet\dotnet.exe'
    if (Test-Path -LiteralPath $candidate) { $dotnet = $candidate }
}
if (-not $dotnet) { throw '未找到 dotnet，请先安装 .NET SDK 8.0 或更高版本' }
Write-Host "[dotnet] $dotnet" -ForegroundColor DarkGray

# ---- 4. restore ----
function Invoke-Dotnet {
    param([string[]]$Arguments)
    $proc = Start-Process -FilePath $dotnet -ArgumentList $Arguments -NoNewWindow -Wait -PassThru
    return $proc.ExitCode
}

Write-Host "`n=== restore ===" -ForegroundColor Cyan
$rc = Invoke-Dotnet -Arguments @('restore', $sln, '-nodeReuse:false')
if ($rc -ne 0) { throw "restore 失败，退出码 $rc" }

if ($RestoreOnly) {
    Write-Host "`nrestore 完成（-RestoreOnly，跳过构建）" -ForegroundColor Green
    exit 0
}

# ---- 5. build ----
Write-Host "`n=== build $Configuration ===" -ForegroundColor Cyan
$buildArgs = @('build', $sln, '-c', $Configuration, '--no-restore', '-nodeReuse:false')
if ($OutputDir) {
    $buildArgs += @('-o', $OutputDir)
    Write-Host "[warn] 使用 -o 时所有项目输出到同一目录（NETSDK1194），仅适用于临时校验" -ForegroundColor Yellow
}
$rc = Invoke-Dotnet -Arguments $buildArgs
if ($rc -ne 0) { throw "构建失败，退出码 $rc" }

Write-Host "`n构建完成：$Configuration" -ForegroundColor Green