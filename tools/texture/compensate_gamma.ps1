# Pre-compensates a PNG for this engine's missing output gamma.
#
# Why this exists: the engine never sRGB-encodes its final image.
# Textures are loaded with WIC_FLAGS_FORCE_SRGB, so the sampler decodes them to
# linear, and that linear value is written straight into a non-sRGB back buffer
# (DXGI_FORMAT_R8G8B8A8_UNORM). The picture therefore shows up darkened by 2.2.
#
# Measured on the title screen (source value -> value on screen):
#   255 -> 255,  192 -> 134,  128 -> 55,  64 -> 13,  32 -> 4
#
# This script bakes the inverse in, so what you drew is what you see:
#   out = 255 * (in / 255) ^ (1 / 2.2)
#
# The same trick is what TexGen's kCompensateMissingGamma does for the ground
# and the sky. If the engine is ever moved to an sRGB render target, stop
# running this - everything compensated will blow out.
#
# Usage (from the repository root):
#   powershell -ExecutionPolicy Bypass -File tools\texture\compensate_gamma.ps1 -In render.png -Out resources\UI\Title\Title_BG.png
#
# Overwriting the input in place is allowed but not advised: the operation is
# lossy, and running it twice washes the picture out.
#
# NOTE: comments in this file are ASCII on purpose.
#       PowerShell 5.1 reads a BOM-less .ps1 as ANSI.

param(
    [Parameter(Mandatory = $true)][string]$In,
    [Parameter(Mandatory = $true)][string]$Out,
    [double]$Gamma = 2.2
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not [System.IO.Path]::IsPathRooted($In))  { $In  = Join-Path $repoRoot $In }
if (-not [System.IO.Path]::IsPathRooted($Out)) { $Out = Join-Path $repoRoot $Out }
if (-not (Test-Path $In)) { throw "Not found: $In" }

$source = New-Object System.Drawing.Bitmap $In
try {
    $width  = $source.Width
    $height = $source.Height

    # Draw onto a known 32bpp surface. A source saved as 24bpp or as an indexed
    # PNG would otherwise make LockBits hand back a different stride layout.
    $bmp = New-Object System.Drawing.Bitmap $width, $height, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $gfx = [System.Drawing.Graphics]::FromImage($bmp)
    $gfx.DrawImage($source, 0, 0, $width, $height)
    $gfx.Dispose()

    # 256-entry table. Alpha is left alone - it is coverage, not colour.
    $table = New-Object byte[] 256
    for ($i = 0; $i -lt 256; $i++) {
        $table[$i] = [byte][math]::Round(255.0 * [math]::Pow($i / 255.0, 1.0 / $Gamma))
    }

    $rect = New-Object System.Drawing.Rectangle 0, 0, $width, $height
    $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadWrite, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $count  = [math]::Abs($data.Stride) * $height
        $buffer = New-Object byte[] $count
        [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $buffer, 0, $count)

        # BGRA in memory. Step 4 and skip the last byte of each pixel.
        for ($i = 0; $i -lt $count; $i += 4) {
            $buffer[$i]     = $table[$buffer[$i]]
            $buffer[$i + 1] = $table[$buffer[$i + 1]]
            $buffer[$i + 2] = $table[$buffer[$i + 2]]
        }

        [System.Runtime.InteropServices.Marshal]::Copy($buffer, 0, $data.Scan0, $count)
    } finally {
        $bmp.UnlockBits($data)
    }

    $outDir = Split-Path -Parent $Out
    if ($outDir -and -not (Test-Path $outDir)) { New-Item -ItemType Directory -Force -Path $outDir | Out-Null }

    $bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    Write-Host "saved $Out  ($width x $height, gamma 1/$Gamma applied)"
} finally {
    $source.Dispose()
}
