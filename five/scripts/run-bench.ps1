<#
.SYNOPSIS
  Run the P0 benchmark harness (tools/five_bench.cpp) against the built engine.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts/run-bench.ps1 -Repeats 3 -Include31s `
      -JsonPath docs/p0-baseline/results/bench.json -CsvPath docs/p0-baseline/results/bench.csv
#>
[CmdletBinding()]
param(
    [string]$BuildDir = 'out/p0',
    [int]$Repeats = 3,
    [switch]$Include31s,
    [string]$Position = 'center',
    [string]$Timeouts = '',
    [string]$Limits = '',
    [string]$JsonPath = '',
    [string]$CsvPath = ''
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $repoRoot (Join-Path $BuildDir 'bin/five_bench.exe')
if (-not (Test-Path $exe)) {
    throw "five_bench.exe not found at $exe. Run scripts/build-core.ps1 first."
}

function Resolve-OutputPath([string]$path) {
    if ([System.IO.Path]::IsPathRooted($path)) { return $path }
    return (Join-Path $repoRoot $path)
}

$benchArgs = @('--position', $Position, '--repeats', "$Repeats")
if ($Include31s) { $benchArgs += '--include-31s' }
if ($Timeouts) { $benchArgs += @('--timeouts', $Timeouts) }
if ($Limits) { $benchArgs += @('--limits', $Limits) }
if ($JsonPath) {
    $full = Resolve-OutputPath $JsonPath
    $dir = Split-Path -Parent $full
    if ($dir -and -not (Test-Path $dir)) { New-Item -ItemType Directory -Path $dir -Force | Out-Null }
    $benchArgs += @('--json', $full)
}
if ($CsvPath) {
    $full = Resolve-OutputPath $CsvPath
    $dir = Split-Path -Parent $full
    if ($dir -and -not (Test-Path $dir)) { New-Item -ItemType Directory -Path $dir -Force | Out-Null }
    $benchArgs += @('--csv', $full)
}

Push-Location $repoRoot
$code = 0
try {
    & $exe @benchArgs
    $code = $LASTEXITCODE
} finally {
    Pop-Location
}
exit $code
