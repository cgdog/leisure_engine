param(
    [Parameter(Mandatory = $true)]
    [string]$Executable,

    [Parameter(Mandatory = $true)]
    [string]$ArtifactDir
)

$ErrorActionPreference = "Stop"

$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactPath = [System.IO.Path]::GetFullPath($ArtifactDir)
New-Item -ItemType Directory -Force -Path $artifactPath | Out-Null
$stdoutPath = Join-Path $artifactPath "window_mode.stdout.log"
$stderrPath = Join-Path $artifactPath "window_mode.stderr.log"
foreach ($logPath in @($stdoutPath, $stderrPath)) {
    if (Test-Path -LiteralPath $logPath) {
        Remove-Item -LiteralPath $logPath -Force
    }
}

Add-Type @'
using System;
using System.Runtime.InteropServices;

public static class LeisureWindowSmokeNative {
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT {
        public int Left;
        public int Top;
        public int Right;
        public int Bottom;
    }

    [DllImport("user32.dll", SetLastError = true)]
    public static extern bool GetWindowRect(IntPtr window, out RECT rect);

    [DllImport("user32.dll", SetLastError = true)]
    public static extern bool MoveWindow(
        IntPtr window, int x, int y, int width, int height, bool repaint);

    [DllImport("user32.dll", SetLastError = true)]
    public static extern bool PostMessage(
        IntPtr window, uint message, UIntPtr word, IntPtr longValue);
}
'@

function Get-WindowRectText([IntPtr]$WindowHandle) {
    $rect = New-Object LeisureWindowSmokeNative+RECT
    if (![LeisureWindowSmokeNative]::GetWindowRect(
            $WindowHandle, [ref]$rect)) {
        throw "GetWindowRect failed"
    }
    return "{0},{1},{2}x{3}" -f $rect.Left, $rect.Top,
        ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top)
}

function Send-F11([IntPtr]$WindowHandle) {
    $wmKeyDown = 0x0100
    $wmKeyUp = 0x0101
    $virtualKeyF11 = 0x7A
    $f11Word = [UIntPtr]::new([uint64]$virtualKeyF11)
    if (![LeisureWindowSmokeNative]::PostMessage(
            $WindowHandle, $wmKeyDown, $f11Word, [IntPtr]::Zero) -or
        ![LeisureWindowSmokeNative]::PostMessage(
            $WindowHandle, $wmKeyUp, $f11Word,
            [IntPtr]::new([int64]0xC0000001))) {
        throw "Posting F11 failed"
    }
}

$process = Start-Process -FilePath $executablePath `
    -WorkingDirectory (Split-Path -Parent $executablePath) `
    -PassThru `
    -RedirectStandardOutput $stdoutPath `
    -RedirectStandardError $stderrPath

try {
    $deadline = [DateTime]::UtcNow.AddSeconds(45)
    $windowHandle = [IntPtr]::Zero
    while ([DateTime]::UtcNow -lt $deadline -and !$process.HasExited) {
        $process.Refresh()
        $windowHandle = $process.MainWindowHandle
        if ($windowHandle -ne [IntPtr]::Zero) {
            break
        }
        Start-Sleep -Milliseconds 100
    }
    if ($windowHandle -eq [IntPtr]::Zero) {
        throw "The test process did not create a top-level window"
    }

    $runDeadline = [DateTime]::UtcNow.AddSeconds(90)
    $engineRunning = $false
    while ([DateTime]::UtcNow -lt $runDeadline -and !$process.HasExited) {
        if ((Test-Path -LiteralPath $stdoutPath) -and
            (Select-String -LiteralPath $stdoutPath -Pattern 'Engine Run\(\)' -Quiet)) {
            $engineRunning = $true
            break
        }
        Start-Sleep -Milliseconds 100
    }
    if (!$engineRunning) {
        throw "The test process did not enter the engine run loop"
    }

    $rectangles = [System.Collections.Generic.List[string]]::new()
    $rectangles.Add("initial=$(Get-WindowRectText $windowHandle)")
    foreach ($size in @(@(1000, 700), @(760, 520), @(1280, 760))) {
        if (![LeisureWindowSmokeNative]::MoveWindow(
                $windowHandle, 120, 100, $size[0], $size[1], $true)) {
            throw "MoveWindow failed"
        }
        Start-Sleep -Milliseconds 900
        if ($process.HasExited) {
            throw "The process exited during resize"
        }
        $rectangles.Add("resized=$(Get-WindowRectText $windowHandle)")
    }

    Send-F11 $windowHandle
    Start-Sleep -Milliseconds 1400
    if ($process.HasExited) {
        throw "The process exited while entering fullscreen"
    }
    $rectangles.Add("fullscreen=$(Get-WindowRectText $windowHandle)")

    Send-F11 $windowHandle
    Start-Sleep -Milliseconds 1400
    if ($process.HasExited) {
        throw "The process exited while leaving fullscreen"
    }
    $rectangles.Add("restored=$(Get-WindowRectText $windowHandle)")

    if (![LeisureWindowSmokeNative]::MoveWindow(
            $windowHandle, 160, 120, 900, 620, $true)) {
        throw "Final MoveWindow failed"
    }
    Start-Sleep -Milliseconds 1200
    if ($process.HasExited) {
        throw "The process exited during the final resize"
    }
    $rectangles.Add("final_resize=$(Get-WindowRectText $windowHandle)")

    $wmClose = 0x0010
    [void][LeisureWindowSmokeNative]::PostMessage(
        $windowHandle, $wmClose, [UIntPtr]::Zero, [IntPtr]::Zero)
    if (!$process.WaitForExit(20000)) {
        throw "The process did not shut down after WM_CLOSE"
    }

    $process.WaitForExit()
    $process.Refresh()
    $errorPattern =
        '\[error\]|D3D12 ERROR|CORRUPTION|device removed|' +
        'failed to recreate|Frame phase failed|exception|access violation'
    $errorMatches = Select-String -Path $stdoutPath, $stderrPath `
        -Pattern $errorPattern -CaseSensitive:$false
    $resizeMarkers = Select-String -LiteralPath $stdoutPath `
        -Pattern 'Window resized:|Swapchain recreated:|Fullscreen:'
    $shutdownMarkers = Select-String -LiteralPath $stdoutPath `
        -Pattern 'Application exited successfully|Engine shutdown complete'

    $rectangles
    $reportedExitCode = if ($null -eq $process.ExitCode) {
        "unavailable"
    } else {
        $process.ExitCode
    }
    "exit_code=$reportedExitCode"
    "stderr_bytes=$((Get-Item -LiteralPath $stderrPath).Length)"
    "runtime_error_matches=$($errorMatches.Count)"
    "shutdown_marker_matches=$($shutdownMarkers.Count)"
    $resizeMarkers | ForEach-Object { $_.Line }

    if ($errorMatches.Count -ne 0 -or $shutdownMarkers.Count -lt 2) {
        exit 1
    }
} finally {
    if (!$process.HasExited) {
        $process.Kill()
        $process.WaitForExit()
    }
}
