<#
.SYNOPSIS
    Build a clean, stripped LotusKey Windows Release distribution folder (and optional portable ZIP).
.DESCRIPTION
    Compiles platform/windows in an isolated temporary build directory and
    installs only production runtime binaries (LotusKey.exe + lotuskey_tsf64.dll)
    into dist/windows/ with zero CMake, Ninja, static library, or test clutter.
#>
[CmdletBinding()]
param(
    [switch]$RunTests,
    [switch]$Zip,
    [string]$OutDir = "",
    [string]$SignCertThumbprint = ""
)

$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$SrcDir = Join-Path $RepoRoot "platform\windows"
if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $OutDir = Join-Path $RepoRoot "dist\windows"
}

$VersionFile = Join-Path $RepoRoot "packaging\VERSION"
$Version = if (Test-Path $VersionFile) { (Get-Content $VersionFile -Raw).Trim() } else { "2.5.0" }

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

    # Optional 32-bit TSF bridge (lotuskey_tsf32.dll) when 32-bit MinGW toolchain is installed
    $Gxx32 = Get-Command i686-w64-mingw32-g++ -ErrorAction SilentlyContinue
    $Gcc32 = Get-Command i686-w64-mingw32-gcc -ErrorAction SilentlyContinue
    $Rc32  = Get-Command i686-w64-mingw32-windres -ErrorAction SilentlyContinue
    if ($Gxx32 -and $Gcc32 -and $Rc32) {
        $BuildTemp32 = Join-Path $RepoRoot "build\_tmp_win_tsf32"
        if (Test-Path $BuildTemp32) { Remove-Item -Recurse -Force $BuildTemp32 }
        try {
            & cmake -S $SrcDir -B $BuildTemp32 -G $Generator `
                -DCMAKE_BUILD_TYPE=Release `
                -DCMAKE_SYSTEM_NAME=Windows `
                "-DCMAKE_C_COMPILER=$($Gcc32.Source)" `
                "-DCMAKE_CXX_COMPILER=$($Gxx32.Source)" `
                "-DCMAKE_RC_COMPILER=$($Rc32.Source)" `
                -DLOTUSKEY_TSF_ONLY=ON `
                -DLOTUSKEY_BUILD_TESTS=OFF
            if ($LASTEXITCODE -eq 0) {
                & cmake --build $BuildTemp32 --target lotuskey_tsf32 -j4
                $Dll32 = Join-Path $BuildTemp32 "lotuskey_tsf32.dll"
                if ($LASTEXITCODE -eq 0 -and (Test-Path $Dll32)) {
                    Copy-Item -Force $Dll32 (Join-Path $OutDir "lotuskey_tsf32.dll")
                }
            }
        }
        finally {
            if (Test-Path $BuildTemp32) { Remove-Item -Recurse -Force $BuildTemp32 -ErrorAction SilentlyContinue }
        }
    } else {
        Write-Host "Info: 32-bit MinGW toolchain (i686-w64-mingw32-g++) not found; skipping optional lotuskey_tsf32.dll"
    }
}
finally {
    if (Test-Path $BuildTemp) {
        Remove-Item -Recurse -Force $BuildTemp -ErrorAction SilentlyContinue
    }
}

if (-not [string]::IsNullOrWhiteSpace($SignCertThumbprint)) {
    $SignTool = Get-Command signtool.exe -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source
    if (-not $SignTool) {
        $SignTool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\signtool.exe" -ErrorAction SilentlyContinue |
            Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
    }
    if (-not $SignTool) {
        throw "signtool.exe not found; cannot sign with thumbprint $SignCertThumbprint"
    }
    foreach ($binName in @("LotusKey.exe", "lotuskey_tsf64.dll", "lotuskey_tsf32.dll")) {
        $binPath = Join-Path $OutDir $binName
        if (Test-Path $binPath) {
            & $SignTool sign /fd SHA256 /sha1 $SignCertThumbprint /tr https://timestamp.digicert.com /td SHA256 $binPath
            if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        }
    }
}

Write-Host "Clean Windows Release files written to: $OutDir"
Get-ChildItem -Path $OutDir | Select-Object Name, Length, FullName | Format-Table -AutoSize

if ($Zip) {
    $DistRoot = Join-Path $RepoRoot "dist"
    New-Item -ItemType Directory -Force -Path $DistRoot | Out-Null
    $ZipPath = Join-Path $DistRoot "LotusKey-$Version-win64-portable.zip"
    if (Test-Path $ZipPath) { Remove-Item -Force $ZipPath }

    $LicensePath = Join-Path $RepoRoot "LICENSE"
    $FilesToZip = @(Get-ChildItem -Path $OutDir -File | Select-Object -ExpandProperty FullName)
    if (Test-Path $LicensePath) { $FilesToZip += $LicensePath }

    Compress-Archive -Path $FilesToZip -DestinationPath $ZipPath -CompressionLevel Optimal
    Write-Host "Portable ZIP created: $ZipPath"
    Get-Item $ZipPath | Select-Object Name, Length, FullName | Format-Table -AutoSize

    $HashLines = @()
    foreach ($fileItem in (Get-ChildItem -Path $OutDir -File | Sort-Object Name)) {
        $h = (Get-FileHash -Path $fileItem.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        $HashLines += "$h  windows/$($fileItem.Name)"
    }
    $zipHash = (Get-FileHash -Path $ZipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $HashLines += "$zipHash  $(Split-Path -Leaf $ZipPath)"
    $SumsPath = Join-Path $DistRoot "SHA256SUMS.txt"
    $HashLines | Out-File -FilePath $SumsPath -Encoding ascii
    Write-Host "SHA256SUMS.txt written: $SumsPath"
}
