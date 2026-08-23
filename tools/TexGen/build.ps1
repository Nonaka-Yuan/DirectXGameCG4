# Builds and runs the procedural texture generator (tools/TexGen/TexGen.cpp).
# Regenerates resources/ground/ground_concrete.dds and resources/skybox/sky_city.dds.
#
# Usage (from the repository root):
#   powershell -ExecutionPolicy Bypass -File tools\TexGen\build.ps1
#   powershell -ExecutionPolicy Bypass -File tools\TexGen\build.ps1 -BuildOnly
#
# NOTE: comments in this file are ASCII on purpose. PowerShell 5.1 reads a BOM-less
# .ps1 as ANSI, so non-ASCII comments would corrupt the script.

param(
    [switch]$BuildOnly
)

$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$buildDir = Join-Path $PSScriptRoot 'build'
$exePath  = Join-Path $buildDir 'TexGen.exe'
$texLib   = Join-Path $repoRoot 'externals\DirectXTex\Bin\Desktop_2022_Win10\x64\Release\DirectXTex.lib'
$texInc   = Join-Path $repoRoot 'externals\DirectXTex'

if (-not (Test-Path $texLib)) {
    throw "DirectXTex.lib (Release x64) not found at $texLib. Build the DirectXTex project once in Release|x64 first."
}

# --- locate the Visual Studio toolchain -------------------------------------
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found. Is Visual Studio installed?" }

$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ([string]::IsNullOrWhiteSpace($vsPath)) { throw "No Visual Studio installation with the C++ toolset was found." }

$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $vcvars)) { throw "vcvars64.bat not found at $vcvars" }

New-Item -ItemType Directory -Force -Path $buildDir | Out-Null

# --- compile ----------------------------------------------------------------
# /MT matches the RuntimeLibrary the DirectXTex Release configuration is built with.
#
# We cd into the build directory instead of passing /Fo. A quoted /Fo path ending in a
# backslash would escape its own closing quote and swallow the following arguments.
$source = Join-Path $PSScriptRoot 'TexGen.cpp'
$clArgs = "/nologo /O2 /MT /EHsc /std:c++20 /W4 /utf-8 /I`"$texInc`" /Fe:`"$exePath`" `"$source`" /link `"$texLib`" ole32.lib windowscodecs.lib"

Write-Host "Compiling TexGen..." -ForegroundColor Cyan
$command = "call `"$vcvars`" >nul 2>nul && cd /d `"$buildDir`" && cl $clArgs"
& cmd.exe /c $command
if ($LASTEXITCODE -ne 0) { throw "Compilation failed (exit $LASTEXITCODE)." }

if ($BuildOnly) {
    Write-Host "Built: $exePath" -ForegroundColor Green
    exit 0
}

# --- run --------------------------------------------------------------------
New-Item -ItemType Directory -Force -Path (Join-Path $repoRoot 'resources\ground') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $repoRoot 'resources\skybox') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $repoRoot 'resources\fieldLimit') | Out-Null

Write-Host "Generating textures (BC7 compression takes a while)..." -ForegroundColor Cyan
Push-Location $repoRoot
try {
    & $exePath 'resources'
    if ($LASTEXITCODE -ne 0) { throw "TexGen failed (exit $LASTEXITCODE)." }
} finally {
    Pop-Location
}

Write-Host "Done." -ForegroundColor Green
