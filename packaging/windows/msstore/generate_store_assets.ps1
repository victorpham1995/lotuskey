# Generates Microsoft Store MSIX PNG logo assets from the icons/lotus-key.svg Monogram L·K geometry.
param(
    [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"
if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $OutDir = Join-Path $PSScriptRoot "Assets"
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

Add-Type -AssemblyName System.Drawing

function New-RoundedRectPath {
    param([float]$X, [float]$Y, [float]$W, [float]$H, [float]$R)
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = $R * 2.0
    $path.AddArc($X, $Y, $d, $d, 180, 90)
    $path.AddArc($X + $W - $d, $Y, $d, $d, 270, 90)
    $path.AddArc($X + $W - $d, $Y + $H - $d, $d, $d, 0, 90)
    $path.AddArc($X, $Y + $H - $d, $d, $d, 90, 90)
    $path.CloseFigure()
    return $path
}

function Render-LotusLogoPng {
    param(
        [string]$FilePath,
        [int]$Width,
        [int]$Height,
        [bool]$OpaqueBackground = $false
    )
    $bmp = New-Object System.Drawing.Bitmap($Width, $Height, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality

    if ($OpaqueBackground) {
        $g.Clear([System.Drawing.Color]::FromArgb(255, 0x12, 0x12, 0x14))
    } else {
        $g.Clear([System.Drawing.Color]::Transparent)
    }

    $side = [Math]::Min($Width, $Height)
    $pad = if ($Width -ne $Height) { [Math]::Round($side * 0.12) } else { 0 }
    $iconSide = $side - (2 * $pad)
    $ox = ($Width - $iconSide) / 2.0
    $oy = ($Height - $iconSide) / 2.0
    $s = $iconSide / 24.0

    # Background rounded square matching icons/lotus-key.svg (1.8, 1.8, 20.4, 20.4, rx=5.5)
    $bgPath = New-RoundedRectPath -X ($ox + 1.8 * $s) -Y ($oy + 1.8 * $s) -W (20.4 * $s) -H (20.4 * $s) -R (5.5 * $s)
    $bgBrush = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 0x12, 0x12, 0x14))
    $g.FillPath($bgBrush, $bgPath)
    $borderPen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(38, 0xFF, 0xFF, 0xFF), [float](1.2 * $s))
    $g.DrawPath($borderPen, $bgPath)

    # Letter L (#F4F4F5, stroke-width 2.1, round cap/join)
    $lPen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(255, 0xF4, 0xF4, 0xF5), [float](2.1 * $s))
    $lPen.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $lPen.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $lPen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $lPts = @(
        [System.Drawing.PointF]::new([float]($ox + 6.4 * $s), [float]($oy + 6.2 * $s)),
        [System.Drawing.PointF]::new([float]($ox + 6.4 * $s), [float]($oy + 17.4 * $s)),
        [System.Drawing.PointF]::new([float]($ox + 11.0 * $s), [float]($oy + 17.4 * $s))
    )
    $g.DrawLines($lPen, $lPts)

    # K arms (#2563EB, stroke-width 2.1, round cap)
    $kPen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(255, 0x25, 0x63, 0xEB), [float](2.1 * $s))
    $kPen.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $kPen.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $g.DrawLine($kPen, [float]($ox + 11.9 * $s), [float]($oy + 12.0 * $s), [float]($ox + 17.2 * $s), [float]($oy + 6.4 * $s))
    $g.DrawLine($kPen, [float]($ox + 12.1 * $s), [float]($oy + 12.0 * $s), [float]($ox + 17.6 * $s), [float]($oy + 17.5 * $s))

    # Center diamond (#2563EB)
    $dBrush = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 0x25, 0x63, 0xEB))
    $dPts = @(
        [System.Drawing.PointF]::new([float]($ox + 14.5 * $s), [float]($oy + 9.6 * $s)),
        [System.Drawing.PointF]::new([float]($ox + 16.4 * $s), [float]($oy + 12.0 * $s)),
        [System.Drawing.PointF]::new([float]($ox + 14.5 * $s), [float]($oy + 14.4 * $s)),
        [System.Drawing.PointF]::new([float]($ox + 12.6 * $s), [float]($oy + 12.0 * $s))
    )
    $g.FillPolygon($dBrush, $dPts)

    $bmp.Save($FilePath, [System.Drawing.Imaging.ImageFormat]::Png)

    $dBrush.Dispose()
    $kPen.Dispose()
    $lPen.Dispose()
    $borderPen.Dispose()
    $bgBrush.Dispose()
    $bgPath.Dispose()
    $g.Dispose()
    $bmp.Dispose()
}

Render-LotusLogoPng -FilePath (Join-Path $OutDir "StoreLogo.png") -Width 50 -Height 50 -OpaqueBackground $false
Render-LotusLogoPng -FilePath (Join-Path $OutDir "Square44x44Logo.png") -Width 44 -Height 44 -OpaqueBackground $false
Render-LotusLogoPng -FilePath (Join-Path $OutDir "Square150x150Logo.png") -Width 150 -Height 150 -OpaqueBackground $false
Render-LotusLogoPng -FilePath (Join-Path $OutDir "Wide310x150Logo.png") -Width 310 -Height 150 -OpaqueBackground $true
Render-LotusLogoPng -FilePath (Join-Path $OutDir "StoreListingLogo_300x300.png") -Width 300 -Height 300 -OpaqueBackground $false

Write-Host "Generated Microsoft Store PNG assets in: $OutDir"
Get-ChildItem $OutDir -Filter "*.png" | Select-Object Name, Length | Format-Table -AutoSize
