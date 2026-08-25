# Build and run the logic tests (no game window needed).
#
#   powershell -ExecutionPolicy Bypass -File tests\run_tests.ps1
#
# Run from the repository root. Output goes to tests\bin.
#
# NOTE: keep this file ASCII-only. PowerShell 5.1 reads a BOM-less .ps1 as ANSI,
# so Japanese comments turn into mojibake and break parsing.
# Japanese explanations live in tests\README.md instead.

$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$bin = Join-Path $PSScriptRoot "bin"
New-Item -ItemType Directory -Force $bin | Out-Null

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath
if (-not $vsPath) { throw "Visual Studio not found" }
$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"

# test name -> extra sources to compile with it.
# Only a handful of files are needed because the logic layers do not depend on
# rendering, models or input devices.
$tests = @()
$tests += @{ Name = "locomotion_test"; Sources = "Game\Character\Locomotion.cpp EwanEngine\Math\MyMath.cpp"; Libs = "" }
$tests += @{ Name = "status_test";     Sources = "Game\Character\Status.cpp EwanEngine\Math\MyMath.cpp"; Libs = "" }
$tests += @{ Name = "action_test";     Sources = "Game\Action\ActionSystem.cpp Game\Action\ActionTable.cpp EwanEngine\Math\MyMath.cpp"; Libs = "" }
# ai_test compiles ActionTable too: the AI table and the action table are loaded
# separately, so "does the AI pick a move it can actually reach" can only be
# checked with both in hand (ValidateAIAgainstActions).
$tests += @{ Name = "ai_test";         Sources = "Game\AI\AIController.cpp Game\AI\AIBehaviorTable.cpp Game\AI\AIDirector.cpp Game\Action\ActionTable.cpp EwanEngine\Math\MyMath.cpp"; Libs = "" }
$tests += @{ Name = "sweep_test";      Sources = "EwanEngine\Math\MyMath.cpp"; Libs = "" }
$tests += @{ Name = "body_test";       Sources = "Game\Battle\BodyCollision.cpp EwanEngine\Math\MyMath.cpp"; Libs = "" }
$tests += @{ Name = "field_test";      Sources = "Game\Battle\FieldBounds.cpp EwanEngine\Math\MyMath.cpp"; Libs = "" }
$tests += @{ Name = "machine_test";    Sources = "Game\Character\MachineSpec.cpp"; Libs = "" }
$tests += @{ Name = "wave_test";       Sources = "Game\Battle\WaveDirector.cpp EwanEngine\Math\MyMath.cpp"; Libs = "" }
$tests += @{ Name = "anim_test";       Sources = "EwanEngine\Animation\Animator.cpp EwanEngine\Animation\Skeleton.cpp EwanEngine\Math\MyMath.cpp"; Libs = "/link /LIBPATH:externals\assimp\lib\Release assimp-vc143-mt.lib" }

$failed = 0

foreach ($test in $tests) {
    $name = $test.Name
    $objDir = Join-Path $bin $name
    New-Item -ItemType Directory -Force $objDir | Out-Null

    # /utf-8 : sources are UTF-8; without this MSVC reads them as CP932 and the
    #          Japanese comments swallow following tokens.
    # /MT    : matches the static assimp library.
    # NOTE: /Fo needs a trailing backslash to mean "directory", but a lone \"
    # escapes the quote in cmd and swallows the rest of the line. Double it.
    $compile = "`"$vcvars`" >nul 2>&1 && cd /d `"$root`" && cl /nologo /utf-8 /std:c++20 /EHsc /MT /I. /IEwanEngine /Iexternals\assimp\include /Fe:`"$bin\$name.exe`" /Fo:`"$objDir\\`" `"$PSScriptRoot\$name.cpp`" $($test.Sources) $($test.Libs)"

    Write-Host "--- building $name ---"
    cmd /c $compile | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  BUILD FAILED" -ForegroundColor Red
        $failed++
        continue
    }

    Write-Host "--- running $name ---"
    # some tests read JSON / models via relative paths, so run from the root
    Push-Location $root
    & "$bin\$name.exe"
    $code = $LASTEXITCODE
    Pop-Location

    if ($code -ne 0) {
        Write-Host "  $name FAILED ($code)" -ForegroundColor Red
        $failed++
    }
    Write-Host ""
}

if ($failed -eq 0) {
    Write-Host "ALL TESTS PASSED" -ForegroundColor Green
} else {
    Write-Host "$failed test(s) failed" -ForegroundColor Red
}
exit $failed
