# Explicit desktop smoke test. Starts a quiet, manual-mode tray instance for
# 60 seconds, then asks that one test instance to exit. No clipboard calls.
param([string]$Exe = 'out/build/Release/TeXHop.exe')
$ErrorActionPreference = 'Stop'
if (Get-Process -Name TeXHop -ErrorAction SilentlyContinue) { throw 'An instance is already running' }
if (!('TeXHopWindowTest' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class TeXHopWindowTest {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern IntPtr FindWindow(string cls, string name);
    [DllImport("user32.dll")]
    public static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern bool PostMessage(IntPtr window, uint msg, IntPtr w, IntPtr l);
    public static IntPtr Tray(uint process) {
        IntPtr hwnd = FindWindow("TeXHop.Tray", null);
        uint id;
        GetWindowThreadProcessId(hwnd, out id);
        return id == process ? hwnd : IntPtr.Zero;
    }
}
'@
}
$proc = Start-Process -FilePath (Resolve-Path -LiteralPath $Exe).Path -ArgumentList '--idle-test' -WindowStyle Hidden -PassThru
try {
    $timeout = [Diagnostics.Stopwatch]::StartNew()
    while ([TeXHopWindowTest]::Tray($proc.Id) -eq [IntPtr]::Zero) {
        if ($proc.HasExited -or $timeout.Elapsed.TotalSeconds -gt 10) { throw 'Missing tray controller' }
        Start-Sleep -Milliseconds 100
    }
    Start-Sleep -Seconds 1
    $proc.Refresh()
    $startCPU = $proc.TotalProcessorTime
    $handles = $proc.HandleCount
    Start-Sleep -Seconds 60
    $proc.Refresh()
    if ($proc.HasExited) { throw 'Unexpected termination' }
    $counter = Get-CimInstance -ClassName Win32_PerfFormattedData_PerfProc_Process -Filter ("IDProcess = " + $proc.Id)
    [ordered]@{
        Seconds = 60
        CpuMilliseconds = ($proc.TotalProcessorTime - $startCPU).TotalMilliseconds
        PrivateBytes = $proc.PrivateMemorySize64
        PrivateWorkingSet = $counter.WorkingSetPrivate
        WorkingSet = $proc.WorkingSet64
        HandlesBefore = $handles
        HandlesAfter = $proc.HandleCount
    } | ConvertTo-Json
} finally {
    $hwnd = [TeXHopWindowTest]::Tray($proc.Id)
    if (!$proc.HasExited -and $hwnd -ne [IntPtr]::Zero) {
        [void][TeXHopWindowTest]::PostMessage($hwnd, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
    }
    if (!$proc.WaitForExit(10000) -or $proc.ExitCode -ne 0) { throw 'Tray exit failed' }
    $proc.Dispose()
}
