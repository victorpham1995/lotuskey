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
    [ValidateSet("x64", "arm64")]
    [string]$Arch = "x64",
    [switch]$RunTests,
    [switch]$Zip,
    [string]$OutDir = "",
    [string]$Arm64ToolchainBin = "",
    [string]$SignCertThumbprint = ""
)

$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$SrcDir = Join-Path $RepoRoot "platform\windows"
if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $OutDir = if ($Arch -eq "arm64") {
        Join-Path $RepoRoot "dist\windows-arm64"
    } else {
        Join-Path $RepoRoot "dist\windows"
    }
}

$VersionFile = Join-Path $RepoRoot "packaging\VERSION"
$Version = if (Test-Path $VersionFile) { (Get-Content $VersionFile -Raw).Trim() } else { "2.5.1" }

$BuildTemp = Join-Path $RepoRoot "build\_tmp_win_release_$Arch"
$Generator = if (Get-Command ninja -ErrorAction SilentlyContinue) { "Ninja" } else { "MinGW Makefiles" }
$BuildTestsFlag = if ($RunTests -and $Arch -eq "x64") { "ON" } else { "OFF" }

if ($Arch -eq "arm64" -and $RunTests) {
    Write-Warning "ARM64 unit tests cannot execute on an x64 host; skipping CTest."
}

$Arm64Gcc = $null
$Arm64Gxx = $null
$Arm64Windres = $null
if ($Arch -eq "arm64") {
    $CandidateBins = @()
    if (-not [string]::IsNullOrWhiteSpace($Arm64ToolchainBin)) {
        $CandidateBins += $Arm64ToolchainBin
    }
    $PathGxx = Get-Command aarch64-w64-mingw32-g++.exe -ErrorAction SilentlyContinue
    if ($PathGxx) {
        $CandidateBins += (Split-Path -Parent $PathGxx.Source)
    }
    $LocalTools = Get-ChildItem (Join-Path $env:LOCALAPPDATA "LotusKeyTools\llvm-mingw*\bin") -Directory -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending
    foreach ($dirItem in $LocalTools) {
        $CandidateBins += $dirItem.FullName
    }

    foreach ($binDir in $CandidateBins) {
        $cPath = Join-Path $binDir "aarch64-w64-mingw32-gcc.exe"
        $cxxPath = Join-Path $binDir "aarch64-w64-mingw32-g++.exe"
        $rcPath = Join-Path $binDir "aarch64-w64-mingw32-windres.exe"
        if ((Test-Path $cPath) -and (Test-Path $cxxPath) -and (Test-Path $rcPath)) {
            $Arm64Gcc = $cPath.Replace("\", "/")
            $Arm64Gxx = $cxxPath.Replace("\", "/")
            $Arm64Windres = $rcPath.Replace("\", "/")
            break
        }
    }
    if (-not $Arm64Gcc) {
        throw "ARM64 toolchain (aarch64-w64-mingw32-gcc/g++/windres) not found in PATH or $env:LOCALAPPDATA\LotusKeyTools\llvm-mingw*\bin."
    }
}

if (Test-Path $BuildTemp) {
    Remove-Item -Recurse -Force $BuildTemp
}

try {
    if ($Arch -eq "arm64") {
        & cmake -S $SrcDir -B $BuildTemp -G $Generator `
            -DCMAKE_BUILD_TYPE=Release `
            -DCMAKE_SYSTEM_NAME=Windows `
            -DCMAKE_SYSTEM_PROCESSOR=ARM64 `
            "-DCMAKE_C_COMPILER=$Arm64Gcc" `
            "-DCMAKE_CXX_COMPILER=$Arm64Gxx" `
            "-DCMAKE_RC_COMPILER=$Arm64Windres" `
            "-DLOTUSKEY_BUILD_TESTS=$BuildTestsFlag"
    } else {
        & cmake -S $SrcDir -B $BuildTemp -G $Generator -DCMAKE_BUILD_TYPE=Release "-DLOTUSKEY_BUILD_TESTS=$BuildTestsFlag"
    }
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    & cmake --build $BuildTemp -j4
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if ($RunTests -and $Arch -eq "x64") {
        & ctest --test-dir $BuildTemp --output-on-failure
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    if (Test-Path $OutDir) {
        Remove-Item -Recurse -Force $OutDir
    }
    New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

    & cmake --install $BuildTemp --prefix $OutDir
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    # Optional 32-bit TSF bridge (lotuskey_tsf32.dll) for x64 builds when 32-bit MinGW toolchain is installed
    if ($Arch -eq "x64") {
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
    $ZipName = if ($Arch -eq "arm64") {
        "LotusKey-$Version-win-arm64-portable.zip"
    } else {
        "LotusKey-$Version-win64-portable.zip"
    }
    $ZipPath = Join-Path $DistRoot $ZipName
    if (Test-Path $ZipPath) { Remove-Item -Force $ZipPath }

    $LicensePath = Join-Path $RepoRoot "LICENSE"
    $FilesToZip = @(Get-ChildItem -Path $OutDir -File | Select-Object -ExpandProperty FullName)
    if (Test-Path $LicensePath) { $FilesToZip += $LicensePath }

    Compress-Archive -Path $FilesToZip -DestinationPath $ZipPath -CompressionLevel Optimal
    Write-Host "Portable ZIP created: $ZipPath"
    Get-Item $ZipPath | Select-Object Name, Length, FullName | Format-Table -AutoSize

    $DistSubdir = if ($Arch -eq "arm64") { "windows-arm64" } else { "windows" }
    $SumsName = if ($Arch -eq "arm64") { "SHA256SUMS-arm64.txt" } else { "SHA256SUMS.txt" }
    $HashLines = @()
    foreach ($fileItem in (Get-ChildItem -Path $OutDir -File | Sort-Object Name)) {
        $h = (Get-FileHash -Path $fileItem.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        $HashLines += "$h  $DistSubdir/$($fileItem.Name)"
    }
    $zipHash = (Get-FileHash -Path $ZipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $HashLines += "$zipHash  $(Split-Path -Leaf $ZipPath)"
    $SumsPath = Join-Path $DistRoot $SumsName
    $HashLines | Out-File -FilePath $SumsPath -Encoding ascii
    Write-Host "$SumsName written: $SumsPath"
}
