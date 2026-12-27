<#
.SYNOPSIS
  One-command P0 local gate: build -> ctest -> headless smoke -> contrast tests -> benchmark.

.DESCRIPTION
  Writes machine-readable benchmark results and text logs to
  out/p0/results/ (git-ignored). Use -Include31s to also run the ~31 s default
  timeout=30 contrast case and benchmark scenario.
#>
[CmdletBinding()]
param(
    [switch]$Include31s,
    [switch]$IncludeIsolated,
    [int]$Repeats = 3,
    [string]$ResultsDir = 'out/p0/results'
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$results = if ([System.IO.Path]::IsPathRooted($ResultsDir)) { $ResultsDir } else { Join-Path $repoRoot $ResultsDir }
New-Item -ItemType Directory -Path $results -Force | Out-Null
$binDir = Join-Path $repoRoot 'out/p0/bin'

$buildLog = Join-Path $results 'build-and-ctest.txt'
& (Join-Path $PSScriptRoot 'build-core.ps1') -Test *>&1 | Tee-Object -FilePath $buildLog
if ($LASTEXITCODE -ne 0) { throw "build/ctest failed with exit code $LASTEXITCODE" }

$code = 0
try {
    $gitLog = Join-Path $results 'git.txt'
    @(
        ('commit: ' + (& git rev-parse HEAD)),
        ('branch: ' + (& git rev-parse --abbrev-ref HEAD)),
        'status:',
        (& git status --short)
    ) | Set-Content -Path $gitLog -Encoding UTF8

    $smokeLog = Join-Path $results 'smoke.txt'
    & (Join-Path $binDir 'five_headless.exe') smoke --timeout 0 --moves 2 *>&1 | Tee-Object -FilePath $smokeLog
    if ($LASTEXITCODE -ne 0) { throw "headless smoke failed with exit code $LASTEXITCODE" }

    $behaviorLog = Join-Path $results 'old-behavior.txt'
    $behaviorArgs = @()
    if ($Include31s) { $behaviorArgs += '--slow' }
    & (Join-Path $binDir 'five_old_behavior_test.exe') @behaviorArgs *>&1 | Tee-Object -FilePath $behaviorLog
    if ($LASTEXITCODE -ne 0) { throw "old-behavior test failed with exit code $LASTEXITCODE" }

    $benchLog = Join-Path $results 'bench.txt'
    $benchScript = Join-Path $PSScriptRoot 'run-bench.ps1'
    $benchParams = @{
        Repeats  = $Repeats
        JsonPath = (Join-Path $results 'bench.json')
        CsvPath  = (Join-Path $results 'bench.csv')
    }
    if ($Include31s) { $benchParams['Include31s'] = $true }
    & $benchScript @benchParams *>&1 | Tee-Object -FilePath $benchLog
    if ($LASTEXITCODE -ne 0) { throw "benchmark failed with exit code $LASTEXITCODE" }

    if ($IncludeIsolated) {
        $isolatedLog = Join-Path $results 'bench-isolated-fresh-process.txt'
        & (Join-Path $PSScriptRoot 'run-bench-isolated.ps1') -ResultsDir (Join-Path $results 'isolated') *>&1 | Tee-Object -FilePath $isolatedLog
        if ($LASTEXITCODE -ne 0) { throw "isolated benchmark failed with exit code $LASTEXITCODE" }
    }
} catch {
    Write-Host "ERROR: $($_.Exception.Message)"
    $code = 1
}

Write-Host "results directory: $results"
exit $code
