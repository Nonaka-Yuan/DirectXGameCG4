# Launches the game, brings its window to the front, and saves screenshots of it.
#
# Why this exists: "ビルドが通った" と "画面で意図どおり見えている" は別物です。
# 見た目に関わる変更（エフェクト・テクスチャ・配置）は、これで実際の絵を見てから
# 完了と言えます。
#
# Usage (from the repository root):
#   powershell -ExecutionPolicy Bypass -File tools\capture\capture.ps1
#   powershell -ExecutionPolicy Bypass -File tools\capture\capture.ps1 -Count 6 -IntervalMs 500
#
# NOTE: comments in this file are ASCII on purpose where they matter to the parser.
#       PowerShell 5.1 reads a BOM-less .ps1 as ANSI.

param(
    [string]$Exe        = "x64\Debug\DirectXGameCG.exe",
    [string]$OutDir     = "tools\capture\out",
    [string]$Prefix     = "frame",
    [int]$WarmupSeconds = 8,
    [int]$Count         = 1,
    [int]$IntervalMs    = 1000
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not [System.IO.Path]::IsPathRooted($Exe))    { $Exe    = Join-Path $repoRoot $Exe }
if (-not [System.IO.Path]::IsPathRooted($OutDir)) { $OutDir = Join-Path $repoRoot $OutDir }
if (-not (Test-Path $Exe)) { throw "Not built yet: $Exe" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

# --- Win32 -------------------------------------------------------------------
# Two things had to be worked out the hard way, so they are kept here:
#
#  1. SetForegroundWindow alone is refused when the caller does not already own
#     the foreground. Attaching to the foreground thread's input queue lifts that.
#  2. Even then the game can stay behind the editor. SetWindowPos with HWND_TOPMOST
#     raises it without needing foreground rights, so both are used together.
#
# Without these the capture silently grabs Visual Studio instead of the game.
$sig = @'
using System;
using System.Runtime.InteropServices;
public class Cap {
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int nCmdShow);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr hWnd, ref POINT p);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, IntPtr pid);
    [DllImport("user32.dll")] public static extern bool AttachThreadInput(uint attach, uint attachTo, bool fAttach);
    [DllImport("kernel32.dll")] public static extern uint GetCurrentThreadId();
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }

    public static void Raise(IntPtr hWnd) {
        ShowWindow(hWnd, 9);                                        // SW_RESTORE
        SetWindowPos(hWnd, (IntPtr)(-1), 0, 0, 0, 0, 0x0043);       // TOPMOST | NOMOVE | NOSIZE | SHOWWINDOW
        uint target = GetWindowThreadProcessId(hWnd, IntPtr.Zero);
        uint fore   = GetWindowThreadProcessId(GetForegroundWindow(), IntPtr.Zero);
        uint self   = GetCurrentThreadId();
        AttachThreadInput(self, fore, true);
        AttachThreadInput(self, target, true);
        SetForegroundWindow(hWnd);
        AttachThreadInput(self, target, false);
        AttachThreadInput(self, fore, false);
    }
}
'@
Add-Type -TypeDefinition $sig

# --- run and capture ---------------------------------------------------------
# The working directory must be the repository root: shaders and resources are
# opened through relative paths, and a wrong one asserts in ShaderCompiler.
$proc = Start-Process -FilePath $Exe -WorkingDirectory $repoRoot -PassThru
try {
    Start-Sleep -Seconds $WarmupSeconds
    if ($proc.HasExited) { throw "The game exited early with code $($proc.ExitCode)." }

    $proc.Refresh()
    $hwnd = $proc.MainWindowHandle
    if ($hwnd -eq [IntPtr]::Zero) { throw "No main window." }

    [Cap]::Raise($hwnd)
    Start-Sleep -Seconds 2   # let it redraw on top

    $rect = New-Object Cap+RECT
    [void][Cap]::GetClientRect($hwnd, [ref]$rect)
    $origin = New-Object Cap+POINT
    [void][Cap]::ClientToScreen($hwnd, [ref]$origin)
    $w = $rect.R - $rect.L
    $h = $rect.B - $rect.T

    for ($i = 1; $i -le $Count; $i++) {
        $bmp = New-Object System.Drawing.Bitmap $w, $h
        $gfx = [System.Drawing.Graphics]::FromImage($bmp)
        $gfx.CopyFromScreen($origin.X, $origin.Y, 0, 0, (New-Object System.Drawing.Size $w, $h))
        $path = Join-Path $OutDir ("{0}{1}.png" -f $Prefix, $i)
        $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
        $gfx.Dispose(); $bmp.Dispose()
        Write-Host "saved $path  ($w x $h)"
        if ($i -lt $Count) { Start-Sleep -Milliseconds $IntervalMs }
    }
} finally {
    if (-not $proc.HasExited) { Stop-Process -Id $proc.Id -Force }
}
