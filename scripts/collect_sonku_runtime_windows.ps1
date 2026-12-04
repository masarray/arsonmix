# SPDX-License-Identifier: AGPL-3.0-only
# Read-only SonKu desktop evidence collector. Never changes DSP, device, routes or project.
# Run on an isolated Windows test session, with the expected FX state already selected.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateRange(1,2147483647)][int]$HostPid,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$ExpectedSha256,
    [Parameter(Mandatory)][ValidateSet('Native','NativeV12','NativeV2','WebView')][string]$Arm,
    [Parameter(Mandatory)][ValidateSet('Closed','Static','Orbit','Lifecycle')][string]$State,
    [ValidateRange(5,600)][int]$Seconds=30,
    [ValidateRange(0,100)][int]$CycleCount=0,
    [int]$RackX=0,[int]$RackY=0,
    [string]$OutputDirectory=""
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if ($env:OS -ne 'Windows_NT') { throw 'WINDOWS_DESKTOP_REQUIRED' }
$isNative=$Arm -ne 'WebView'
$expectedTitle=switch ($Arm) { 'NativeV2' {'8D-SonKu - Flagship V2 JUCE'} 'NativeV12' {'8D-SonKu - JUCE SVG/PNG'} 'Native' {'8D-SonKu - JUCE SVG/PNG'} default {''} }
if ($CycleCount -gt 0 -and (-not $isNative -or $State -ne 'Lifecycle' -or
    -not $PSBoundParameters.ContainsKey('RackX') -or -not $PSBoundParameters.ContainsKey('RackY'))) {
    throw 'Cycle automation requires Native/Lifecycle and explicit screen coordinates of an existing SonKu rack slot.'
}
if ($State -eq 'Lifecycle' -and $CycleCount -eq 0) { throw 'Specify CycleCount for Lifecycle.' }
if (-not $OutputDirectory) { $OutputDirectory=Join-Path (Get-Location) ("sonku-evidence-$Arm-$State-"+(Get-Date -Format 'yyyyMMdd-HHmmss-fff')) }
if (Test-Path -LiteralPath $OutputDirectory) { throw 'Output directory already exists; use a fresh run directory.' }
New-Item -ItemType Directory -Path $OutputDirectory | Out-Null
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public static class SonKuEvidenceWin {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L,T,R,B; }
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X,Y; }
  public delegate bool EnumProc(IntPtr hwnd,IntPtr data);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb,IntPtr data);
  [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr hwnd,EnumProc cb,IntPtr data);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hwnd);
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr hwnd);
  [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr hwnd,StringBuilder text,int count);
  [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr hwnd,StringBuilder text,int count);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd,out uint pid);
  [DllImport("user32.dll")] public static extern IntPtr GetWindow(IntPtr hwnd,uint cmd);
  [DllImport("user32.dll")] public static extern IntPtr GetAncestor(IntPtr hwnd,uint flags);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hwnd);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hwnd,out RECT r);
  [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr hwnd);
  [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
  [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr process,uint flags);
  [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(POINT p);
  [DllImport("user32.dll")] static extern bool SetCursorPos(int x,int y);
  [DllImport("user32.dll")] static extern void mouse_event(uint flags,uint x,uint y,uint data,UIntPtr extra);
  [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr hwnd,int attr,out int val,int size);
  public static uint Pid(IntPtr h) {uint p;GetWindowThreadProcessId(h,out p);return p;}
  public static string Title(IntPtr h) {var b=new StringBuilder(1024);GetWindowText(h,b,b.Capacity);return b.ToString();}
  public static string Class(IntPtr h) {var b=new StringBuilder(256);GetClassName(h,b,b.Capacity);return b.ToString();}
  public static bool Visible(IntPtr h) {int c;return IsWindowVisible(h)&&!IsIconic(h)&&(DwmGetWindowAttribute(h,14,out c,4)!=0||c==0);}
  public static IntPtr[] Top(uint pid) {var a=new List<IntPtr>();EnumWindows((h,d)=>{if(Pid(h)==pid&&Visible(h))a.Add(h);return true;},IntPtr.Zero);return a.ToArray();}
  public static string[] ChildClasses(IntPtr h) {var a=new List<string>();EnumChildWindows(h,(c,d)=>{a.Add(Class(c));return true;},IntPtr.Zero);return a.ToArray();}
  public static bool Click(IntPtr root,int x,int y) {
    if(GetForegroundWindow()!=root||!Visible(root))return false;
    var p=new POINT{X=x,Y=y};var h=WindowFromPoint(p);
    if(h==IntPtr.Zero||GetAncestor(h,2)!=root||Pid(h)!=Pid(root))return false;
    if(!SetCursorPos(x,y))return false;
    mouse_event(2,0,0,0,UIntPtr.Zero);mouse_event(4,0,0,0,UIntPtr.Zero);return true;
  }
}
'@
$oldDpi=[SonKuEvidenceWin]::SetThreadDpiAwarenessContext([IntPtr](-4))
if ($oldDpi -eq [IntPtr]::Zero) { throw 'PER_MONITOR_DPI_CONTEXT_UNAVAILABLE' }
$process=Get-Process -Id $HostPid
$hostStart=$process.StartTime.ToUniversalTime()
$exe=$process.MainModule.FileName
$sha=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant()
if ($sha -ne $ExpectedSha256.ToLowerInvariant()) { throw 'RUNNING_EXE_SHA_MISMATCH' }
$clock=[Diagnostics.Stopwatch]::StartNew()
$identity=[ordered]@{schema='arsonmix.sonku.runtime-evidence.v2';expectedNativeTitle=$expectedTitle;sha256=$sha;hostPid=$HostPid;hostStartedUtc=$hostStart.ToString('o');arm=$Arm;state=$State;logicalProcessors=[Environment]::ProcessorCount;os=[Environment]::OSVersion.VersionString;cycleCount=$CycleCount;limits='Desktop HWND and screen capture only; renderer receipt, native ACK, displayed FPS, DSP/PCM and audio callback evidence must be correlated separately. WebView absence of native HWND is not affirmative WebView activation.'}
$identity | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $OutputDirectory 'identity.json') -Encoding UTF8
function Assert-Host {
    $p=Get-Process -Id $HostPid
    if ($p.StartTime.ToUniversalTime() -ne $hostStart) { throw 'HOST_PID_REUSED' }
    return $p
}
function Get-NativeWindow {
    $hits=@([SonKuEvidenceWin]::Top([uint32]$HostPid) | Where-Object { [SonKuEvidenceWin]::Title($_) -cin @('8D-SonKu - JUCE SVG/PNG','8D-SonKu - Flagship V2 JUCE') })
    if ($hits.Count -gt 1) { throw 'MULTIPLE_VISIBLE_SONKU_WINDOWS' }
    if ($hits.Count -eq 0) { return [IntPtr]::Zero }
    $h=[IntPtr]$hits[0];$owner=[SonKuEvidenceWin]::GetWindow($h,4)
    if ($isNative -and [SonKuEvidenceWin]::Title($h) -cne $expectedTitle) {throw 'NATIVE_SKIN_MISMATCH'}
    if ($owner -eq [IntPtr]::Zero -or [SonKuEvidenceWin]::Pid($owner) -ne $HostPid) { throw 'NATIVE_OWNER_MISMATCH' }
    return $h
}
function Get-WindowRecord([IntPtr]$h) {
    $rect=New-Object SonKuEvidenceWin+RECT
    if (-not [SonKuEvidenceWin]::GetWindowRect($h,[ref]$rect)) { throw 'WINDOW_RECT_UNAVAILABLE' }
    $classes=@([SonKuEvidenceWin]::ChildClasses($h))
    return [ordered]@{hwnd=('0x{0:X}' -f $h.ToInt64());pid=[SonKuEvidenceWin]::Pid($h);owner=('0x{0:X}' -f [SonKuEvidenceWin]::GetWindow($h,4).ToInt64());title=[SonKuEvidenceWin]::Title($h);class=[SonKuEvidenceWin]::Class($h);dpi=[SonKuEvidenceWin]::GetDpiForWindow($h);bounds=@($rect.L,$rect.T,$rect.R,$rect.B);childClasses=$classes;browserLikeChildren=@($classes | Where-Object {$_ -match 'Chrome_WidgetWin|WebView|Internet Explorer_Server'});foreground=([SonKuEvidenceWin]::GetForegroundWindow() -eq $h)}
}
function Capture-Window([IntPtr]$h,[string]$name) {
    $record=Get-WindowRecord $h
    if (-not $record.foreground) { throw 'SCREEN_CAPTURE_REQUIRES_FOREGROUND_EDITOR' }
    $b=$record.bounds;$w=$b[2]-$b[0];$height=$b[3]-$b[1]
    if ($w -le 0 -or $height -le 0 -or $w -gt 8192 -or $height -gt 8192) { throw 'INVALID_CAPTURE_BOUNDS' }
    $bmp=New-Object Drawing.Bitmap($w,$height)
    try {
        $g=[Drawing.Graphics]::FromImage($bmp)
        try {$g.CopyFromScreen($b[0],$b[1],0,0,$bmp.Size)} finally {$g.Dispose()}
        if ([SonKuEvidenceWin]::GetForegroundWindow() -ne $h) {throw 'FOREGROUND_CHANGED_DURING_CAPTURE'}
        $path=Join-Path $OutputDirectory "$name.png";$bmp.Save($path,[Drawing.Imaging.ImageFormat]::Png)
        $record['pngSha256']=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    } finally {$bmp.Dispose()}
    $record | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $OutputDirectory "$name.json") -Encoding UTF8
}
function Wait-NativeWindow([bool]$visible) {
    $wait=[Diagnostics.Stopwatch]::StartNew()
    do {
        $h=Get-NativeWindow
        if (($h -ne [IntPtr]::Zero) -eq $visible) {return $h}
        Start-Sleep -Milliseconds 50
    } while ($wait.ElapsedMilliseconds -lt 3000)
    throw 'SONKU_PRESENTATION_TIMEOUT'
}
$previous=@{}
$rows=[Collections.Generic.List[object]]::new()
$gpuRows=[Collections.Generic.List[object]]::new()
$gpuStatus='NOT_RUN'
function Measure-Tree([string]$label) {
    $root=Assert-Host
    $all=@(Get-CimInstance Win32_Process -Property ProcessId,ParentProcessId,CreationDate)
    $family=@{};$family[[int]$HostPid]=$hostStart
    do {
        $changed=$false
        foreach($p in $all) {
            $id=[int]$p.ProcessId;$parent=[int]$p.ParentProcessId
            if (-not $family.ContainsKey($id) -and $family.ContainsKey($parent) -and $null -ne $p.CreationDate -and
                $p.CreationDate.ToUniversalTime() -ge $family[$parent]) {
                $family[$id]=$p.CreationDate.ToUniversalTime();$changed=$true
            }
        }
    } while ($changed)
    foreach ($id in @($family.Keys)) {
        try {
            $p=Get-Process -Id $id
            $started=$p.StartTime.ToUniversalTime()
            if ([math]::Abs(($started-$family[$id]).TotalSeconds) -gt 2) {continue}
            $key="$id/"+$started.Ticks;$now=$clock.Elapsed.TotalSeconds
            $cpu=$null;$c=[double]$p.TotalProcessorTime.TotalSeconds
            if ($previous.ContainsKey($key)) {
                $old=$previous[$key];$dt=$now-$old.time
                if ($dt -gt 0 -and $c -ge $old.cpu) {$cpu=[math]::Round(100*($c-$old.cpu)/$dt,3)}
            }
            $previous[$key]=@{time=$now;cpu=$c}
            $rows.Add([pscustomobject]@{elapsedSeconds=$now;phase=$label;pid=$id;processStartUtc=$started.ToString('o');name=$p.ProcessName;isHost=($id -eq $HostPid);cpuPctOneCore=$cpu;privateBytes=$p.PrivateMemorySize64;workingSetBytes=$p.WorkingSet64;handles=$p.HandleCount;gdi=[SonKuEvidenceWin]::GetGuiResources($p.Handle,0);user=[SonKuEvidenceWin]::GetGuiResources($p.Handle,1)})
        } catch {
            if ($id -eq $HostPid) {throw}
            # Child may exit during sampling. Do not count unrelated browsers.
        }
    }
    if ($script:gpuStatus -ne 'UNAVAILABLE') {
        try {
            foreach ($e in @(Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUEngine)) {
                if ($e.Name -match '^pid_(\d+)_') {
                    $gpuPid=[int]$Matches[1]
                    if ($family.ContainsKey($gpuPid)) {$gpuRows.Add([pscustomobject]@{elapsedSeconds=$clock.Elapsed.TotalSeconds;phase=$label;pid=$gpuPid;engine=$e.Name;utilizationPct=$e.UtilizationPercentage})}
                }
            }
            $script:gpuStatus='COUNTERS_READ'
        } catch {$script:gpuStatus='UNAVAILABLE'}
    }
}
$complete=$false;$observedCycles=0;$problem=$null
try {
    $h=Get-NativeWindow
    if ($isNative -and $State -ne 'Closed') {
        if ($h -eq [IntPtr]::Zero) {throw 'EXPECTED_NATIVE_HWND_NOT_FOUND'}
        $record=Get-WindowRecord $h
        if ($record.browserLikeChildren.Count -gt 0) {throw 'BROWSER_LIKE_CHILD_IN_NATIVE_EDITOR'}
        Capture-Window $h 'initial-native'
    } elseif ($h -ne [IntPtr]::Zero) {throw 'UNEXPECTED_NATIVE_HWND'}
    if ($State -eq 'Lifecycle') {
        $owner=[SonKuEvidenceWin]::GetWindow($h,4)
        Measure-Tree 'before-cycles'
        for ($i=1;$i -le $CycleCount;$i++) {
            $h=Wait-NativeWindow $true
            $r=Get-WindowRecord $h
            if ([SonKuEvidenceWin]::GetWindow($h,4) -ne $owner -or $r.browserLikeChildren.Count -gt 0) {throw 'CYCLE_OWNER_OR_RENDERER_CHANGED'}
            [void][SonKuEvidenceWin]::SetForegroundWindow($h)
            Start-Sleep -Milliseconds 80
            $b=$r.bounds
            # Skin-specific centre; never click V12 geometry in V2.
            $designW=898.0;$designH=535.0;$closeX=880.0;$closeY=19.0
            if ($Arm -eq 'NativeV2') {$designW=900.0;$designH=537.0;$closeX=869.5;$closeY=21.0}
            $scale=[math]::Min(($b[2]-$b[0])/$designW,($b[3]-$b[1])/$designH)
            $x=[int]($b[0]+$closeX*$scale);$y=[int]($b[1]+$closeY*$scale)
            if (-not [SonKuEvidenceWin]::Click($h,$x,$y)) {throw 'CLOSE_HIT_TEST_REJECTED'}
            [void](Wait-NativeWindow $false)
            [void][SonKuEvidenceWin]::SetForegroundWindow($owner)
            Start-Sleep -Milliseconds 80
            if (-not [SonKuEvidenceWin]::Click($owner,$RackX,$RackY)) {throw 'RACK_HIT_TEST_REJECTED'}
            $h=Wait-NativeWindow $true
            if ([SonKuEvidenceWin]::GetWindow($h,4) -ne $owner) {throw 'REOPEN_OWNER_CHANGED'}
            $observedCycles=$i
            if ($i -eq 1 -or $i % 10 -eq 0 -or $i -eq $CycleCount) {Measure-Tree "cycle-$i"}
        }
        Capture-Window $h 'after-cycles-native'
    } else {
        # Ten-second warmup excluded from timed process samples.
        Start-Sleep -Seconds 10
        $sampleClock=[Diagnostics.Stopwatch]::StartNew()
        do {
            $h=Get-NativeWindow
            if (($h -ne [IntPtr]::Zero) -ne ($isNative -and $State -ne 'Closed')) {throw 'WINDOW_STATE_CHANGED_DURING_SAMPLE'}
            Measure-Tree $State
            Start-Sleep -Milliseconds 1000
        } while ($sampleClock.Elapsed.TotalSeconds -lt $Seconds)
        if ($isNative -and $State -ne 'Closed') {Capture-Window $h 'final-native'}
    }
    $complete=$true
} catch {$problem=$_.Exception.Message;throw}
finally {
    if ($rows.Count) {$rows | Export-Csv -LiteralPath (Join-Path $OutputDirectory 'process-timeline.csv') -NoTypeInformation -Encoding UTF8}
    if ($gpuRows.Count) {$gpuRows | Export-Csv -LiteralPath (Join-Path $OutputDirectory 'gpu-engines.csv') -NoTypeInformation -Encoding UTF8}
    [ordered]@{captureComplete=$complete;failure=$problem;observedCycles=$observedCycles;processSamples=$rows.Count;gpuSamples=$gpuRows.Count;gpuStatus=$gpuStatus;nativeRuntimeAcceptance='NOT_EVALUATED';presentationFps='NOT_MEASURED';audioContinuity='NOT_MEASURED'} |
      ConvertTo-Json | Set-Content -LiteralPath (Join-Path $OutputDirectory 'capture-result.json') -Encoding UTF8
    [void][SonKuEvidenceWin]::SetThreadDpiAwarenessContext($oldDpi)
}
