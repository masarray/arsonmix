# SPDX-License-Identifier: AGPL-3.0-only
# The actual no-argument EXE uses the production interrupted-device recovery
# path, not a probe flag. Only a clean, disposable hosted runner is permitted.
param([Parameter(Mandatory=$true)][string]$OutputDir,
      [Parameter(Mandatory=$true)][string]$EvidenceDir,
      [Parameter(Mandatory=$true)][string]$ExpectedSha,
      [switch]$NativeSvgField)
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted') { throw 'DISPOSABLE_HOSTED_RUNNER_REQUIRED' }
$root = (Resolve-Path -LiteralPath $OutputDir).Path
$m = Get-Content (Join-Path $root 'BUILD_PROVENANCE.json') -Raw | ConvertFrom-Json
$presentation = if ($NativeSvgField) {'NATIVE_JUCE_PRIMARY__WEBVIEW_FREE_FIELD'} else {'NATIVE_JUCE_PRIMARY__LAZY_COMPATIBILITY'}
if ($m.sourceCommit -ne $ExpectedSha -or $m.mixerPresentation -ne $presentation) { throw 'NATIVE_NORMAL_LAUNCH_PACKAGE_MISMATCH' }
$evidence = (New-Item -ItemType Directory -Path $EvidenceDir -Force).FullName
$probeRoot = Join-Path $env:RUNNER_TEMP ('armix-normal-' + [guid]::NewGuid())
$copy = Join-Path $probeRoot 'portable'
$copy2 = Join-Path $probeRoot 'contender'
$machine = Join-Path ([Environment]::GetFolderPath('ApplicationData')) 'AR-MIX-Studio'
if (Test-Path -LiteralPath $machine) { throw 'NATIVE_NORMAL_LAUNCH_MACHINE_STATE_ALREADY_EXISTS' }
$ownedMachine = $false
$process = $null
$contender = $null
$names = @('ARMIX_NATIVE_MIXER_PILOT','ARSONMIX_UPDATE_PROBE','ARSONMIX_PORTABLE_SUPERVISED','ARMIX_NATIVE_VISUAL_PROBE','ARMIX_NATIVE_STARTUP_EVIDENCE')
$oldEnv = @{}
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class NativeFieldWindow {
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out Rect r);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X, Y; }
    private delegate bool WindowVisitor(IntPtr h, IntPtr ignored);
    [DllImport("user32.dll")] private static extern bool EnumWindows(WindowVisitor callback, IntPtr ignored);
    [DllImport("user32.dll")] private static extern IntPtr GetWindow(IntPtr h, uint command);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] private static extern int GetWindowText(IntPtr h, System.Text.StringBuilder title, int count);
    [DllImport("user32.dll", EntryPoint="GetWindowLongW")] private static extern int GetWindowStyle(IntPtr h, int index);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32.dll")] private static extern bool GetClientRect(IntPtr h, out Rect r);
    [DllImport("user32.dll")] private static extern bool ClientToScreen(IntPtr h, ref Point p);
    [DllImport("user32.dll")] private static extern uint GetDpiForWindow(IntPtr h);
    [DllImport("user32.dll")] private static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] private static extern IntPtr SendMessageTimeout(IntPtr h, uint msg,
        IntPtr wParam, IntPtr lParam, uint flags, uint timeoutMs, out IntPtr result);
    // Synthetic topology signal only: no device interface payload, endpoint,
    // hardware stop, or driver-reconnect claim.
    public static bool NotifyAudioTopology(IntPtr h) {
        IntPtr result;
        return SendMessageTimeout(h,0x0219,new IntPtr(7),IntPtr.Zero,3,2000,out result)!=IntPtr.Zero;
    }
    public static bool PingUi(IntPtr h) {
        IntPtr result;
        return SendMessageTimeout(h,0,IntPtr.Zero,IntPtr.Zero,3,2000,out result)!=IntPtr.Zero;
    }
    public static IntPtr FindAssistant(IntPtr owner) {
        IntPtr found=IntPtr.Zero;
        EnumWindows(delegate(IntPtr h, IntPtr ignored) {
            if(GetWindow(h,4)!=owner || !IsWindowVisible(h)) return true; // GW_OWNER, top-level only
            var name=new System.Text.StringBuilder(96);
            GetWindowText(h,name,name.Capacity);
            if(name.ToString()!="ArSonMix Audio Asistant") return true;
            found=h; return false;
        },IntPtr.Zero);
        return found;
    }
    public static bool AssistantIsOrdinaryPopup(IntPtr h) {
        return (GetWindowStyle(h,-20)&8)==0 && (GetWindowStyle(h,-16)&0x40000000)==0; // no TOPMOST, no WS_CHILD
    }
    [DllImport("user32.dll")] private static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
    private static bool SameRect(Rect a,Rect b) {
        return a.Left==b.Left && a.Top==b.Top && a.Right==b.Right && a.Bottom==b.Bottom;
    }
    public static string AssistantStationaryDuringOwnerMove(IntPtr owner,IntPtr assistant){
        IntPtr receipt;
        Rect start, origin;
        if(!IsWindowVisible(assistant)||!GetWindowRect(assistant,out start)||!GetWindowRect(owner,out origin))
            return "not-visible-before";
        if(SendMessageTimeout(owner,0x0231,IntPtr.Zero,IntPtr.Zero,2,4000,out receipt)==IntPtr.Zero)
            return "enter-timeout";
        string result="ok";
        const uint moveFlags=0x0015; // NOSIZE | NOZORDER | NOACTIVATE
        try {
            Rect moved, candidate;
            if(!SetWindowPos(owner,IntPtr.Zero,origin.Left+24,origin.Top,0,0,moveFlags)||
               !GetWindowRect(owner,out moved)||moved.Left==origin.Left) result="owner-did-not-move";
            else if(!IsWindowVisible(assistant)||!GetWindowRect(assistant,out candidate)||!SameRect(candidate,start))
                result="assistant-hidden-or-moved-during";
        } finally {
            if(SendMessageTimeout(owner,0x0232,IntPtr.Zero,IntPtr.Zero,2,4000,out receipt)==IntPtr.Zero)
                result="exit-timeout";
            if(!SetWindowPos(owner,IntPtr.Zero,origin.Left,origin.Top,0,0,moveFlags)&&result=="ok")
                result="owner-not-restored";
        }
        if(result!="ok")return result;
        return IsWindowVisible(assistant)&&GetWindow(assistant,4)==owner?"ok":"lost-assistant-after";
    }
    [StructLayout(LayoutKind.Sequential)] private struct MonitorInfo {
        public uint Size;
        public Rect Bounds, WorkArea;
        public uint Flags;
    }
    [DllImport("user32.dll")] private static extern IntPtr MonitorFromWindow(IntPtr window, uint flags);
    [DllImport("user32.dll", EntryPoint="GetMonitorInfoW")] private static extern bool GetMonitorInfo(IntPtr monitor, ref MonitorInfo info);
    public static bool AssistantDefaultWorkArea(IntPtr window, IntPtr owner) {
        IntPtr previous=SetThreadDpiAwarenessContext(new IntPtr(-4));
        try {
            Rect rect, mixer;
            if(!GetWindowRect(owner,out mixer))return false;
            var mi=new MonitorInfo{Size=(uint)Marshal.SizeOf(typeof(MonitorInfo))};
            var mon=MonitorFromWindow(window,2); // MONITOR_DEFAULTTONEAREST
            if(mon==IntPtr.Zero || !GetMonitorInfo(mon,ref mi) || !GetWindowRect(window,out rect))return false;
            var work=mi.WorkArea;
            double scale=Math.Max(1u,GetDpiForWindow(window))/96.0;
            // Robust across headless CI resolutions and DPI rounding, while
            // requiring meaningful breathing room beside the Windows tray.
            return rect.Left>=mixer.Left && rect.Top>=mixer.Top && rect.Right<=mixer.Right && rect.Bottom<=mixer.Bottom &&
                   rect.Left>=work.Left && rect.Top>=work.Top &&
                   work.Right-rect.Right>=Math.Round(Math.Min(64.0*scale,(work.Right-work.Left)/16.0)) &&
                   work.Bottom-rect.Bottom>=Math.Round(8.0*scale);
        } finally {
            if(previous!=IntPtr.Zero)SetThreadDpiAwarenessContext(previous);
        }
    }
    public static long AssistantHit(IntPtr h, int target) {
        IntPtr previous=SetThreadDpiAwarenessContext(new IntPtr(-4)); // Per-monitor aware V2
        try {
            Rect rect;
            if(!GetClientRect(h,out rect)) return 0x1000;
            double scale=GetDpiForWindow(h)/96.0;
            var pt=new Point{X=target==2?rect.Right-(int)Math.Round(20*scale):(int)Math.Round((target==0?2:20)*scale),Y=(int)Math.Round((target==0?2:target==2?19:30)*scale)};
            if(!ClientToScreen(h,ref pt)) return 0x1000;
            IntPtr result;
            var coordinates=new IntPtr(unchecked((int)((uint)(pt.Y & 0xffff)<<16 | (uint)(pt.X & 0xffff))));
            return SendMessageTimeout(h,0x84,IntPtr.Zero,coordinates,2,1500,out result)==IntPtr.Zero ? 0x1000 : result.ToInt64();
        } finally {
            if(previous!=IntPtr.Zero)SetThreadDpiAwarenessContext(previous);
        }
    }

}
'@
function Assert-NoBrowserDescendants([int]$RootPid) {
    $all = @(Get-CimInstance Win32_Process)
    $seen = [System.Collections.Generic.HashSet[int]]::new()
    $null = $seen.Add($RootPid)
    do {
        $changed = $false
        foreach ($p in $all) {
            if ($seen.Contains([int]$p.ParentProcessId) -and $seen.Add([int]$p.ProcessId)) { $changed = $true }
        }
    } while ($changed)
    if (@($all | Where-Object { $seen.Contains([int]$_.ProcessId) -and $_.Name -match 'webview|msedge' }).Count -ne 0) { throw 'NATIVE_NORMAL_LAUNCH_BROWSER_CHILD_FOUND' }
}
try {
    foreach ($name in $names) {
        $oldEnv[$name] = [Environment]::GetEnvironmentVariable($name,'Process')
        [Environment]::SetEnvironmentVariable($name,$null,'Process')
    }
    New-Item -ItemType Directory -Path $probeRoot | Out-Null
    Copy-Item -LiteralPath $root -Destination $copy -Recurse
    Copy-Item -LiteralPath $root -Destination $copy2 -Recurse
    $probeExe = Join-Path $copy 'ArSonMix-GUI10CH-P012-Windows-x64.exe'
    $secondExe = Join-Path $copy2 'ArSonMix-GUI10CH-P012-Windows-x64.exe'
    foreach ($path in @($probeExe,$secondExe)) {
        if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() -ne $m.exeSha256) { throw 'NATIVE_NORMAL_LAUNCH_EXE_HASH_MISMATCH' }
    }
    New-Item -ItemType Directory -Path $machine | Out-Null
    $ownedMachine = $true
    'DEVICE_OPEN_IN_PROGRESS' | Set-Content -LiteralPath (Join-Path $machine 'startup-device-open.pending') -Encoding ascii
    'ARSONMIX_PORTABLE_LAUNCHER_V2' | Set-Content -LiteralPath (Join-Path $copy 'portable_launcher_v2.txt') -Encoding ascii
    $log = Join-Path $copy 'Studio/diagnostics/audio-diagnostics.log'
    $process = Start-Process -FilePath $probeExe -WorkingDirectory $copy -PassThru
    $deadline = [DateTime]::UtcNow.AddSeconds(50)
    $receipt = $null
    do {
        if ($process.HasExited) { throw "NATIVE_NORMAL_LAUNCH_EARLY_EXIT: $($process.ExitCode)" }
        Assert-NoBrowserDescendants $process.Id
        if (Test-Path -LiteralPath $log) {
            $line = Get-Content -LiteralPath $log -ErrorAction SilentlyContinue | Where-Object { $_ -match ' \| NATIVE_PRIMARY_NORMAL_STARTUP \| ' } | Select-Object -Last 1
            if ($line) { $receipt = ($line -split ' \| NATIVE_PRIMARY_NORMAL_STARTUP \| ',2)[1] | ConvertFrom-Json }
        }
        if (!$receipt) { Start-Sleep -Milliseconds 300 }
    } while (!$receipt -and [DateTime]::UtcNow -lt $deadline)
    if (!$receipt -or $receipt.sourceCommit -ne $ExpectedSha -or $receipt.renderer -ne 'NATIVE_JUCE_PRIMARY' -or !$receipt.noArguments -or !$receipt.nativeShowing -or $receipt.browserCreated -or $receipt.browserReady -or $receipt.visibleStrips -lt 1 -or !$receipt.logicalOnly -or $receipt.audioDeviceOpened -or !$receipt.outputsDisarmed -or !$receipt.deviceRecovery) { throw 'NATIVE_NORMAL_LAUNCH_RECEIPT_FAILED' }
    $h = [IntPtr]::new([long]$receipt.windowHandle)
    $ownerPid = [uint32]0
    $null = [NativeFieldWindow]::GetWindowThreadProcessId($h,[ref]$ownerPid)
    $rect = [NativeFieldWindow+Rect]::new()
    if ($ownerPid -ne $process.Id -or ![NativeFieldWindow]::IsWindowVisible($h) -or ![NativeFieldWindow]::GetWindowRect($h,[ref]$rect)) { throw 'NATIVE_NORMAL_LAUNCH_HWND_FAILED' }
    $assistantDeadline = [DateTime]::UtcNow.AddSeconds(8)
    do {
        $assistant = [NativeFieldWindow]::FindAssistant($h)
        if ($assistant -eq [IntPtr]::Zero) { Start-Sleep -Milliseconds 100 }
    } while ($assistant -eq [IntPtr]::Zero -and [DateTime]::UtcNow -lt $assistantDeadline)
    if ($assistant -eq [IntPtr]::Zero -or ![NativeFieldWindow]::AssistantIsOrdinaryPopup($assistant) -or
        ![NativeFieldWindow]::IsWindowEnabled($h)) { throw 'NATIVE_ASSISTANT_OWNED_MODELESS_WINDOW_FAILED' }
    if (![NativeFieldWindow]::AssistantDefaultWorkArea($assistant,$h)) {
        throw 'NATIVE_ASSISTANT_DEFAULT_OUTSIDE_MIXER_OR_TASKBAR'
    }
    $corner = [NativeFieldWindow]::AssistantHit($assistant,0)
    $body = [NativeFieldWindow]::AssistantHit($assistant,1)
    $close = [NativeFieldWindow]::AssistantHit($assistant,2)
    if ($corner -ne -1 -or $body -ne 1 -or $close -ne 1) {
        throw "NATIVE_ASSISTANT_OWNED_MODELESS_HIT_TEST_FAILED corner=$corner body=$body close=$close"
    }
    $move = [NativeFieldWindow]::AssistantStationaryDuringOwnerMove($h,$assistant)
    if ($move -ne 'ok') { throw "NATIVE_ASSISTANT_OWNED_MODELESS_MOVE_TEST_FAILED $move" }
    $topologySignals = 12
    for ($i=0; $i -lt $topologySignals; $i++) {
        if ($process.HasExited -or ![NativeFieldWindow]::NotifyAudioTopology($h)) {
            throw 'NATIVE_SYNTHETIC_DEVICECHANGE_WINDOW_NOT_RESPONSIVE'
        }
        Start-Sleep -Milliseconds 40
    }
    # Exercise the delayed recovery tick as well as synchronous window dispatch.
    Start-Sleep -Milliseconds 1500
    if ($process.HasExited -or ![NativeFieldWindow]::PingUi($h) -or
        ![NativeFieldWindow]::IsWindowEnabled($h)) {
        throw 'NATIVE_SYNTHETIC_DEVICECHANGE_RECOVERY_NOT_RESPONSIVE'
    }
    $receipt | Add-Member -NotePropertyName syntheticDevnodesUiProbe -NotePropertyValue $topologySignals -Force
    $receipt | Add-Member -NotePropertyName assistantOwnedModelessHitTest -NotePropertyValue $true -Force
    $receipt | Add-Member -NotePropertyName assistantDefaultWorkArea -NotePropertyValue $true -Force
    $width = $rect.Right - $rect.Left
    $height = $rect.Bottom - $rect.Top
    if ($width -lt 600 -or $height -lt 400 -or $width -gt 8192 -or $height -gt 8192) { throw 'NATIVE_NORMAL_LAUNCH_WINDOW_BOUNDS_FAILED' }
    $bmp = [System.Drawing.Bitmap]::new($width,$height)
    try {
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        try {
            $dc = $g.GetHdc()
            try { if (![NativeFieldWindow]::PrintWindow($h,$dc,2)) { throw 'NATIVE_NORMAL_LAUNCH_PRINTWINDOW_FAILED' } }
            finally { $g.ReleaseHdc($dc) }
        } finally { $g.Dispose() }
        $colors = [System.Collections.Generic.HashSet[int]]::new()
        for ($y=0;$y -lt $height;$y+=16) { for ($x=0;$x -lt $width;$x+=16) { $null = $colors.Add($bmp.GetPixel($x,$y).ToArgb()) } }
        if ($colors.Count -lt 32) { throw 'NATIVE_NORMAL_LAUNCH_BLANK_SCREENSHOT' }
        $png = Join-Path $evidence 'native-normal-window.png'
        $bmp.Save($png,[System.Drawing.Imaging.ImageFormat]::Png)
    } finally { $bmp.Dispose() }
    $contender = Start-Process -FilePath $secondExe -WorkingDirectory $copy2 -PassThru
    $deadline = [DateTime]::UtcNow.AddSeconds(15)
    do {
        $contender.Refresh()
        if ($contender.HasExited -or ($contender.MainWindowHandle -ne [IntPtr]::Zero -and $contender.MainWindowTitle -eq 'ArSonMix recovery')) { break }
        Start-Sleep -Milliseconds 150
    } while ([DateTime]::UtcNow -lt $deadline)
    if ($contender.HasExited -or $contender.MainWindowTitle -ne 'ArSonMix recovery' -or (Test-Path -LiteralPath (Join-Path $copy2 'Studio/diagnostics/audio-diagnostics.log')) -or $process.HasExited -or ![NativeFieldWindow]::IsWindowVisible($h)) { throw 'NATIVE_NORMAL_LAUNCH_COLLISION_FAILED' }
    if (!$contender.CloseMainWindow() -or !$contender.WaitForExit(15000) -or $contender.ExitCode -ne 2) { throw 'NATIVE_NORMAL_LAUNCH_COLLISION_EXIT_FAILED' }
    Assert-NoBrowserDescendants $process.Id
    $receipt | Add-Member -NotePropertyName exeSha256 -NotePropertyValue $m.exeSha256 -Force
    $receipt | Add-Member -NotePropertyName windowScreenshotSha256 -NotePropertyValue (Get-FileHash -LiteralPath $png -Algorithm SHA256).Hash.ToLowerInvariant() -Force
    $receipt | Add-Member -NotePropertyName duplicateLaunchRejected -NotePropertyValue $true -Force
    $receipt | Add-Member -NotePropertyName browserDescendantSamplesPassed -NotePropertyValue $true -Force
    if (!$process.CloseMainWindow() -or !$process.WaitForExit(20000) -or $process.ExitCode -ne 0) { throw 'NATIVE_NORMAL_LAUNCH_CLEAN_EXIT_FAILED' }
    if (!(Test-Path -LiteralPath (Join-Path $machine 'startup-device-open.pending'))) { throw 'NATIVE_NORMAL_LAUNCH_RECOVERY_JOURNAL_LOST' }
    $receipt | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $evidence 'native-normal-launch.json') -Encoding utf8
    Write-Host "NATIVE_NORMAL_LAUNCH_PASS: $ExpectedSha / $($m.exeSha256) / no arguments / actual HWND / duplicate rejected"
    Write-Host "NATIVE_SYNTHETIC_DEVICECHANGE_UI_PASS: source=$ExpectedSha signals=$topologySignals (not a physical disconnect)"
} finally {
    foreach ($p in @($contender,$process)) { if ($p -and !$p.HasExited) { Stop-Process -Id $p.Id -Force } }
    foreach ($name in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($name,$oldEnv[$name],'Process') }
    if ($ownedMachine -and (Test-Path -LiteralPath $machine)) { Remove-Item -LiteralPath $machine -Recurse -Force }
    if (Test-Path -LiteralPath $probeRoot) { Remove-Item -LiteralPath $probeRoot -Recurse -Force -ErrorAction SilentlyContinue }
}
