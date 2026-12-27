<#
.SYNOPSIS
  Run each P0 budget in a fresh process (cold, no warmup) to isolate memory and
  thread measurements from earlier scenarios' retained pools.

.DESCRIPTION
  For every budget this starts a new five_bench.exe with --no-warmup --repeats 1
  --only <family> --timeouts <t> (or --limits <n>) and writes one JSON/CSV per
  budget plus a merged CSV (bench-isolated.csv) and a short text summary.
  Default budgets: timeouts 0,1,2,5,30; limits 1000,10000,50000.
#>
[CmdletBinding()]
param(
    [string]$BuildDir = 'out/p0',
    [string]$ResultsDir = 'out/p0-isolated',
    [string]$Timeouts = '0,1,2,5,30',
    [string]$Limits = '1000,10000,50000'
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $repoRoot (Join-Path $BuildDir 'bin/five_bench.exe')
if (-not (Test-Path $exe)) {
    throw "five_bench.exe not found at $exe. Run scripts/build-core.ps1 first."
}
$results = if ([System.IO.Path]::IsPathRooted($ResultsDir)) { $ResultsDir } else { Join-Path $repoRoot $ResultsDir }
New-Item -ItemType Directory -Path $results -Force | Out-Null

$mergedCsv = Join-Path $results 'bench-isolated.csv'
$mergedTxt = Join-Path $results 'bench-isolated.txt'
$script:first = $true
$lines = New-Object System.Collections.Generic.List[string]

function Run-One([string]$family, [string]$value) {
    $tag = "${family}-${value}"
    $json = Join-Path $results ("${tag}.json")
    $csv = Join-Path $results ("${tag}.csv")
    $common = @('--no-warmup', '--repeats', '1', '--only', $family, '--json', $json, '--csv', $csv)
    if ($family -eq 'time') {
        $common += @('--timeouts', $value)
    } else {
        $common += @('--limits', $value)
    }
    $output = & $exe @common 2>&1
    if ($LASTEXITCODE -ne 0) {
        $output | ForEach-Object { Write-Host $_ }
        throw "five_bench failed for $tag (exit $LASTEXITCODE)"
    }
    $output | ForEach-Object { $lines.Add([string]$_) }
    $lines.Add('')
    if ($script:first) {
        Copy-Item -Path $csv -Destination $mergedCsv -Force
        $script:first = $false
    } else {
        Get-Content -Path $csv | Select-Object -Skip 1 | Add-Content -Path $mergedCsv
    }
}

foreach ($t in ($Timeouts -split ',' | Where-Object { $_ -ne '' })) { Run-One 'time' $t }
foreach ($l in ($Limits -split ',' | Where-Object { $_ -ne '' })) { Run-One 'limit' $l }

$lines | Set-Content -Path $mergedTxt -Encoding UTF8
Write-Host "isolated CSV: $mergedCsv"
Write-Host "isolated summary: $mergedTxt"
