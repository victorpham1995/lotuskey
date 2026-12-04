<#
.SYNOPSIS
    Build a clean, stripped LotusKey Windows Release distribution folder.
.DESCRIPTION
    Compiles platform/windows in an isolated temporary build directory and
    installs only production runtime binaries (LotusKey.exe + lotuskey_tsf64.dll)
    into dist/windows/ with zero CMake, Ninja, static library, or test clutter.
#>
[CmdletBinding()]
param(
    [switch]$RunTests,
    [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$SrcDir = Join-Path $RepoRoot "platform\windows"
if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $OutDir = Join-Path $RepoRoot "dist\windows"
}

$BuildTemp = Join-Path $RepoRoot "build\_tmp_win_release"
$Generator = if (Get-Command ninja -ErrorAction SilentlyContinue) { "Ninja" } else { "MinGW Makefiles" }
$BuildTestsFlag = if ($RunTests) { "ON" } else { "OFF" }

if (Test-Path $BuildTemp) {
    Remove-Item -Recurse -Force $BuildTemp
}

try {
    & cmake -S $SrcDir -B $BuildTemp -G $Generator -DCMAKE_BUILD_TYPE=Release "-DLOTUSKEY_BUILD_TESTS=$BuildTestsFlag"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    & cmake --build $BuildTemp -j4
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if ($RunTests) {
        & ctest --test-dir $BuildTemp --output-on-failure
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    if (Test-Path $OutDir) {
        Remove-Item -Recurse -Force $OutDir
    }
    New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

    & cmake --install $BuildTemp --prefix $OutDir
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
finally {
    if (Test-Path $BuildTemp) {
        Remove-Item -Recurse -Force $BuildTemp -ErrorAction SilentlyContinue
    }
}

Write-Host "Clean Windows Release files written to: $OutDir"
Get-ChildItem -Path $OutDir | Select-Object Name, Length, FullName | Format-Table -AutoSize
