# Builds an unsigned x64 or arm64 MSIX package ready for Microsoft Partner Center upload (Microsoft signs it free on certification).
param(
    [ValidateSet("x64", "arm64")]
    [string]$Arch = "x64",
    [string]$BinDir = "",
    [string]$IdentityName = "VictorPham.LotusKey",
    [string]$Publisher = "CN=VictorPham",
    [string]$Version = "",
    [string]$OutFile = ""
)

$ErrorActionPreference = "Stop"

function Get-PeMachine([string]$FilePath) {
    $fs = [System.IO.File]::OpenRead($FilePath)
    try {
        $br = New-Object System.IO.BinaryReader($fs)
        if ($br.ReadUInt16() -ne 0x5A4D) {
            throw "Invalid PE header (missing MZ) in $FilePath"
        }
        $fs.Seek(0x3C, [System.IO.SeekOrigin]::Begin) | Out-Null
        $peOffset = $br.ReadInt32()
        $fs.Seek($peOffset, [System.IO.SeekOrigin]::Begin) | Out-Null
        if ($br.ReadUInt32() -ne 0x00004550) {
            throw "Invalid PE signature in $FilePath"
        }
        return $br.ReadUInt16()
    } finally {
        $fs.Dispose()
    }
}

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..")).Path
$DistWin = if (-not [string]::IsNullOrWhiteSpace($BinDir)) {
    $BinDir
} elseif ($Arch -eq "arm64") {
    Join-Path $RepoRoot "dist\windows-arm64"
} else {
    Join-Path $RepoRoot "dist\windows"
}
$ExePath = Join-Path $DistWin "LotusKey.exe"
$TsfDll64 = Join-Path $DistWin "lotuskey_tsf64.dll"
$LicensePath = Join-Path $RepoRoot "LICENSE"
$AssetsDir = Join-Path $PSScriptRoot "Assets"
$TemplatePath = Join-Path $PSScriptRoot "AppxManifest.template.xml"

if (-not (Test-Path $ExePath)) {
    throw "Missing $ExePath. Run packaging\windows\build_release.ps1 -Arch $Arch first."
}

$ExpectedMachine = if ($Arch -eq "arm64") { 0xAA64 } else { 0x8664 }
$ExeMachine = Get-PeMachine $ExePath
if ($ExeMachine -ne $ExpectedMachine) {
    throw ("Architecture mismatch in {0}: expected 0x{1:X4} ({2}), found 0x{3:X4}" -f $ExePath, $ExpectedMachine, $Arch, $ExeMachine)
}
if (Test-Path $TsfDll64) {
    $DllMachine = Get-PeMachine $TsfDll64
    if ($DllMachine -ne $ExpectedMachine) {
        throw ("Architecture mismatch in {0}: expected 0x{1:X4} ({2}), found 0x{3:X4}" -f $TsfDll64, $ExpectedMachine, $Arch, $DllMachine)
    }
}

if ([string]::IsNullOrWhiteSpace($Version)) {
    $VerRaw = (Get-Content (Join-Path $RepoRoot "packaging\VERSION") -Raw).Trim()
    if ($VerRaw -match "^\d+\.\d+\.\d+$") {
        $Version = "$VerRaw.0"
    } elseif ($VerRaw -match "^\d+\.\d+\.\d+\.\d+$") {
        $Version = $VerRaw
    } else {
        throw "Invalid packaging\VERSION format: '$VerRaw'"
    }
} elseif ($Version -match "^\d+\.\d+\.\d+$") {
    $Version = "$Version.0"
}

if ([string]::IsNullOrWhiteSpace($OutFile)) {
    $OutFile = Join-Path $RepoRoot ("dist\LotusKey-$($Version.Substring(0, $Version.LastIndexOf('.')))-$Arch.msix")
}

# Locate makeappx.exe from Windows 10/11 SDK
$MakeAppx = Get-Command makeappx.exe -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source
if (-not $MakeAppx) {
    $SdkCandidate = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\makeappx.exe" -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending |
        Select-Object -First 1
    if ($SdkCandidate) {
        $MakeAppx = $SdkCandidate.FullName
    }
}
if (-not $MakeAppx) {
    throw "Windows SDK makeappx.exe not found under Program Files (x86)\Windows Kits\10\bin."
}

# Ensure Store PNG assets exist
$RequiredAssets = @("StoreLogo.png", "Square44x44Logo.png", "Square150x150Logo.png", "Wide310x150Logo.png")
$MissingAssets = $RequiredAssets | Where-Object { -not (Test-Path (Join-Path $AssetsDir $_)) }
if ($MissingAssets.Count -gt 0) {
    & (Join-Path $PSScriptRoot "generate_store_assets.ps1") -OutDir $AssetsDir
}

$StageDir = Join-Path $RepoRoot "build\_tmp_msix_stage"
if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
$StageAssets = Join-Path $StageDir "Assets"
New-Item -ItemType Directory -Force -Path $StageAssets | Out-Null

try {
    Copy-Item $ExePath (Join-Path $StageDir "LotusKey.exe") -Force
    if (Test-Path $TsfDll64) {
        Copy-Item $TsfDll64 (Join-Path $StageDir "lotuskey_tsf64.dll") -Force
    }
    if (Test-Path $LicensePath) {
        Copy-Item $LicensePath (Join-Path $StageDir "LICENSE") -Force
    }
    foreach ($Asset in $RequiredAssets) {
        Copy-Item (Join-Path $AssetsDir $Asset) (Join-Path $StageAssets $Asset) -Force
    }

    $ManifestXml = (Get-Content $TemplatePath -Raw)
    $ManifestXml = $ManifestXml.Replace("__IDENTITY_NAME__", $IdentityName)
    $ManifestXml = $ManifestXml.Replace("__PUBLISHER__", $Publisher)
    $ManifestXml = $ManifestXml.Replace("__VERSION__", $Version)
    $ManifestXml = $ManifestXml.Replace("__ARCH__", $Arch)

    $ManifestOut = Join-Path $StageDir "AppxManifest.xml"
    [System.IO.File]::WriteAllText($ManifestOut, $ManifestXml, (New-Object System.Text.UTF8Encoding($false)))

    $OutDirParent = Split-Path -Parent $OutFile
    if (-not [string]::IsNullOrWhiteSpace($OutDirParent) -and -not (Test-Path $OutDirParent)) {
        New-Item -ItemType Directory -Force -Path $OutDirParent | Out-Null
    }

    & $MakeAppx pack /o /d $StageDir /p $OutFile
    if ($LASTEXITCODE -ne 0) {
        throw "makeappx.exe failed with exit code $LASTEXITCODE"
    }

    Write-Host "MSIX package created: $OutFile"
    Get-Item $OutFile | Select-Object Name, Length, LastWriteTime
} finally {
    Remove-Item -Recurse -Force $StageDir -ErrorAction SilentlyContinue
}
