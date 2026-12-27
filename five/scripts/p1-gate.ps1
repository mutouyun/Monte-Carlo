<#
.SYNOPSIS
  One-command P1 local gate: build (p1-release) -> ctest -> CLI smoke/selfplay -> rule microbench (five.bench/1).

.DESCRIPTION
  Logs and machine-readable results are written to out/p1/results/ (git-ignored).
  QA independent rerun: use a clean checkout/export of the P1 commit and run
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts/p1-gate.ps1
#>
[CmdletBinding()]
param(
    [string]$ResultsDir = 'out/p1/results',
    [int]$Repeats = 3,
    [int]$SelfplayGames = 1000,
    [uint64]$Seed = 20261227
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$results = if ([System.IO.Path]::IsPathRooted($ResultsDir)) { $ResultsDir } else { Join-Path $repoRoot $ResultsDir }
New-Item -ItemType Directory -Path $results -Force | Out-Null
$binDir = Join-Path $repoRoot 'out/p1/bin'

$buildLog = Join-Path $results 'build-and-ctest.txt'
& (Join-Path $PSScriptRoot 'build.ps1') -Preset 'p1-release' -Test *>&1 | Tee-Object -FilePath $buildLog
if ($LASTEXITCODE -ne 0) { throw "P1 build/ctest failed with exit code $LASTEXITCODE" }

$code = 0
try {
    $cliExe = Join-Path $binDir 'five_core_cli.exe'
    $cliLog = Join-Path $results 'cli.txt'
    @(
        '### version'
        (& $cliExe version)
        '### rules list'
        (& $cliExe rules list)
        '### rules describe freestyle-gomoku'
        (& $cliExe rules describe freestyle-gomoku)
        '### rules validate default'
        (& $cliExe rules validate --rule-id freestyle-gomoku)
        '### selfplay'
        (& $cliExe selfplay --games $SelfplayGames --seed $Seed --json (Join-Path $results 'selfplay.json'))
    ) | Set-Content -Path $cliLog -Encoding UTF8
    Get-Content $cliLog | Select-Object -Last 6
    if ($LASTEXITCODE -ne 0) { throw "CLI selfplay failed with exit code $LASTEXITCODE" }

    $benchExe = Join-Path $binDir 'five_core_bench.exe'
    $benchLog = Join-Path $results 'rules-bench.txt'
    & $benchExe --repeats $Repeats --seed $Seed --out (Join-Path $results 'rules-bench.json') *>&1 |
        Tee-Object -FilePath $benchLog
    if ($LASTEXITCODE -ne 0) { throw "rule microbenchmark failed with exit code $LASTEXITCODE" }
} catch {
    Write-Host "ERROR: $($_.Exception.Message)"
    $code = 1
}

Write-Host "results directory: $results"
exit $code
