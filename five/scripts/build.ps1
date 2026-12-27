<#
.SYNOPSIS
  Build the legacy five core library and the P0 headless tools.

.DESCRIPTION
  (Named build.ps1, not build-core.ps1: the repo-root QtCreator .gitignore
  ignores "*build-*".)

  Locates Visual Studio Build Tools via vswhere, imports the MSVC x64 developer
  environment (Launch-VsDevShell.ps1, with a vcvars64 fallback), then runs
  `cmake --preset <Preset> --build --preset <Preset>`. Build output goes to
  out/p0/bin (or out/p0-debug/bin). Build artifacts are git-ignored.

  -Test additionally runs ctest: headless smoke + legacy-behavior contrast tests.
#>
[CmdletBinding()]
param(
    [string]$Preset = 'p0-release',
    [switch]$Test
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
# MSVC + Ninja header dependency tracking: on this zh-CN VS/CMake the localized
# /showIncludes prefix is mis-encoded in rules.ninja unless the console code
# page is UTF-8, which silently disables header dependency tracking (header
# edits would not trigger rebuilds). Switch this console to UTF-8 first.
try { & chcp.com 65001 | Out-Null } catch { }
$env:VSLANG = '1033'
$buildDir = switch ($Preset) {
    'p0-release' { 'out/p0' }
    'p0-debug'   { 'out/p0-debug' }
    'p1-release' { 'out/p1' }
    'p1-debug'   { 'out/p1-debug' }
    'p2-release' { 'out/p2' }
    'p2-debug'   { 'out/p2-debug' }
    'p4a-release' { 'out/p4a' }
    'p4a-inference' { 'out/p4a-inference' }
    default      { 'out/p1' }
}
$vsRoot = $null

if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $vswhere) {
        $vsRoot = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($vsRoot) {
            $launch = Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1'
            if (Test-Path $launch) {
                & $launch -VsInstallationPath $vsRoot -SkipAutomaticLocation -Arch amd64 -HostArch amd64 | Out-Null
            }
            if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
                $vcvars = Join-Path $vsRoot 'VC\Auxiliary\Build\vcvars64.bat'
                if (Test-Path $vcvars) {
                    $tmp = Join-Path ([System.IO.Path]::GetTempPath()) ("five-vcvars-{0}.cmd" -f $PID)
                    Set-Content -Path $tmp -Value @('@echo off', ('call "{0}" >nul' -f $vcvars), 'set') -Encoding ASCII
                    try {
                        $envLines = & cmd.exe /c $tmp
                        foreach ($line in $envLines) {
                            $i = $line.IndexOf('=')
                            if ($i -gt 0) {
                                [System.Environment]::SetEnvironmentVariable($line.Substring(0, $i), $line.Substring($i + 1), 'Process')
                            }
                        }
                    } finally {
                        Remove-Item -LiteralPath $tmp -Force -ErrorAction SilentlyContinue
                    }
                }
            }
        }
    }
}

$cmakeCmd = Get-Command cmake.exe -ErrorAction SilentlyContinue
if (-not $cmakeCmd -and $vsRoot) {
    $bundled = Join-Path $vsRoot 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if (Test-Path $bundled) { $cmakeCmd = Get-Item $bundled }
}
if (-not $cmakeCmd) {
    throw 'cmake.exe not found. Install CMake >= 3.20 (or VS Build Tools with the CMake component) and re-run.'
}
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    throw 'MSVC cl.exe not found. Install Visual Studio Build Tools with the C++ workload, then re-run.'
}
$cmake = $cmakeCmd.Source

Push-Location $repoRoot
$code = 0
try {
    Write-Host "== configure ($Preset) =="
    & $cmake --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "cmake configure failed with exit code $LASTEXITCODE" }

    Write-Host "== build ($Preset) =="
    & $cmake --build --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "cmake build failed with exit code $LASTEXITCODE" }

    if ($Test) {
        Write-Host "== ctest ($Preset) =="
        $ctest = Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
        if (-not (Test-Path $ctest)) {
            $ctestCmd = Get-Command ctest.exe -ErrorAction SilentlyContinue
            if (-not $ctestCmd) { throw 'ctest.exe not found' }
            $ctest = $ctestCmd.Source
        }
        & $ctest --test-dir (Join-Path $repoRoot $buildDir) --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw "ctest failed with exit code $LASTEXITCODE" }
    }
    Write-Host "build OK. binaries: $(Join-Path $repoRoot (Join-Path $buildDir 'bin'))"
} catch {
    Write-Host "ERROR: $($_.Exception.Message)"
    $code = 1
} finally {
    Pop-Location
}
exit $code
