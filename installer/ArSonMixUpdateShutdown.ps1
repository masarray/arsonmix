# SPDX-License-Identifier: AGPL-3.0-only
# Inno-only preflight for UPGRADES FROM OLDER ARSONMIX VERSIONS.
# Never installed. Forced close requires interactive consent and exact image identity.
# Only sends WM_CLOSE to top-level windows whose owning process image is
# the EXACT ArSonMix.exe path being replaced. Other ArSonMix copies are safe.
param(
    [Parameter(Mandatory=$true)][string]$TargetPath,
    [ValidateRange(1,90)][int]$WaitSeconds=25,
    [switch]$ProbeOnly,
    [switch]$OfferForceClose
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
try {
    $target=[System.IO.Path]::GetFullPath($TargetPath).TrimEnd([char]'\')
    $name=[System.IO.Path]::GetFileNameWithoutExtension($target)
    if($name -ne 'ArSonMix'){exit 30}
    # Start with the native .NET process list, no taskkill, broad WM_CLOSE
    # broadcasts, WMI process termination, or process-name-only shutdown.
    $script:unknownIdentity=$false
    function Get-TargetProcesses {
        $found=@()
        foreach($process in [System.Diagnostics.Process]::GetProcessesByName('ArSonMix')) {
            try {
                $path=[ArSonMixInstallerWindowShutdown]::ImagePath($process.Id)
                if([string]::IsNullOrWhiteSpace($path)){
                    throw 'No process image path'
                }
                $path=[System.IO.Path]::GetFullPath($path)
                if([string]::Equals($path,$target,[System.StringComparison]::OrdinalIgnoreCase)) {
                    $found+=,$process
                } else {
                    $process.Dispose()
                }
            } catch {
                # Windows may restrict image queries even for a readable name.
                # Do not guess identity and NEVER close by process name only.
                try {
                    if(-not $process.HasExited){$script:unknownIdentity=$true}
                } catch {$script:unknownIdentity=$true}
                $process.Dispose()
            }
        }
        return @($found)
    }
    # Avoid compiling the helper when there are no ArSonMix candidates.
    $initial=@([System.Diagnostics.Process]::GetProcessesByName('ArSonMix'))
    foreach($process in $initial){$process.Dispose()}
    if($initial.Count -eq 0){exit 0}
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class ArSonMixInstallerWindowShutdown {
    private delegate bool EnumProc(IntPtr hwnd, IntPtr unused);
    [DllImport("kernel32.dll", SetLastError=true)]
    private static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern bool QueryFullProcessImageName(IntPtr handle, int flags, StringBuilder path, ref int length);
    [DllImport("kernel32.dll")]
    private static extern bool GetProcessTimes(IntPtr handle, out long created, out long exited, out long kernel, out long user);
    [DllImport("kernel32.dll")]
    private static extern bool TerminateProcess(IntPtr handle, uint exitCode);
    [DllImport("kernel32.dll")]
    private static extern uint WaitForSingleObject(IntPtr handle, uint milliseconds);
    [DllImport("kernel32.dll")]
    private static extern bool CloseHandle(IntPtr handle);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    private static extern int MessageBox(IntPtr owner, string message, string title, uint flags);

    public static string ImagePath(int pid) {
        IntPtr handle = OpenProcess(0x1000, false, pid);
        if (handle == IntPtr.Zero) return null;
        try {
            int length = 32768;
            var path = new StringBuilder(length);
            return QueryFullProcessImageName(handle, 0, path, ref length) ? path.ToString() : null;
        } finally { CloseHandle(handle); }
    }

    public static bool ConfirmForceClose() {
        // Foreground, topmost, Yes/No, warning, default No.
        return MessageBox(IntPtr.Zero,
            "ArSonMix did not close normally. Audio will stop and unsaved changes may be lost. Force close ArSonMix and continue installing?",
            "ArSonMix Setup", 0x50134) == 6;
    }

    public static bool ForceOriginal(int pid, long expectedCreated, string target) {
        // Query limited information + synchronize + terminate.
        IntPtr handle = OpenProcess(0x101001, false, pid);
        if (handle == IntPtr.Zero) return false;
        try {
            long created, exited, kernel, user;
            int length = 32768;
            var path = new StringBuilder(length);
            if (!GetProcessTimes(handle, out created, out exited, out kernel, out user)
                || created != expectedCreated
                || !QueryFullProcessImageName(handle, 0, path, ref length)
                || !string.Equals(path.ToString(), target, StringComparison.OrdinalIgnoreCase))
                return false;
            // Identity and termination use the same handle, protecting PID reuse.
            if (WaitForSingleObject(handle, 0) == 0) return true;
            return TerminateProcess(handle, 1) && WaitForSingleObject(handle, 5000) == 0;
        } finally { CloseHandle(handle); }
    }

    [DllImport("user32.dll", SetLastError=true)]
    private static extern bool EnumWindows(EnumProc callback, IntPtr unused);
    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
    [DllImport("user32.dll")]
    private static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    private static extern int GetClassName(IntPtr hwnd, StringBuilder name, int length);
    [DllImport("user32.dll", SetLastError=true)]
    private static extern bool PostMessage(IntPtr hwnd, uint message, IntPtr w, IntPtr l);
    public static int CloseTopLevelWindows(int targetPid) {
        int requested=0;
        EnumWindows(delegate(IntPtr hwnd, IntPtr unused) {
            uint owner;
            GetWindowThreadProcessId(hwnd,out owner);
            if (owner != (uint)targetPid || !IsWindowVisible(hwnd)) return true;
            // Windows can assign an invisible owner to the only real app
            // window (e.g. taskbar-hidden WinForms and old JUCE wrappers).
            // Reject actual native dialogs instead of rejecting all owners.
            var windowClass = new StringBuilder(256);
            if (GetClassName(hwnd, windowClass, windowClass.Capacity) == 0
                || windowClass.ToString() == "#32770") return true;
            if (PostMessage(hwnd, 0x0010, IntPtr.Zero, IntPtr.Zero)) {
                ++requested;
                return false;
            }
            return true;
        },IntPtr.Zero);
        return requested;
    }
}
'@ -ErrorAction Stop | Out-Null
    $session=[System.Diagnostics.Process]::GetCurrentProcess().SessionId
    $targets=@(Get-TargetProcesses)
    if($ProbeOnly) {
        $count=$targets.Count
        foreach($process in $targets){$process.Dispose()}
        if($script:unknownIdentity){exit 22}
        if($count -ne 0){exit 21}
        exit 0
    }
    if($script:unknownIdentity){exit 22}
    if($targets.Count -eq 0){exit 0}
    # Some JUCE versions have an ownerless top-level HWND; CloseMainWindow
    # alone reports false. Match HWND -> PID before posting WM_CLOSE.
    $original=@{}
    $handshake=$false
    try {
        # The compatibility event is session-wide. Only signal when the
        # verified installation is the sole mixer executable in scope.
        # Match mixer image names, not the ArSonMix-Windows-x64-Setup
        # process and its Inno loader child, which also start with ArSonMix.
        if($targets.Count -eq 1 -and $targets[0].SessionId -eq $session) {
            $others=[System.Diagnostics.Process]::GetProcesses()
            $ambiguous=$false
            foreach($other in $others) {
                try {
                    if($other.Id -ne $targets[0].Id -and ($other.ProcessName -imatch '^(?:ArSonMix$|ArSonMix-GUI|ArSonMix-Windows-x64-Portable)') -and
                        $other.SessionId -eq $session){$ambiguous=$true}
                } finally {$other.Dispose()}
            }
            if(-not $ambiguous -and -not $targets[0].HasExited) {
                try {
                    $event=[System.Threading.EventWaitHandle]::OpenExisting(
                        'Local\ArSonMix.InstallShutdown.v1',
                        [System.Security.AccessControl.EventWaitHandleRights]::Modify)
                    try { $handshake=$event.Set() } finally { $event.Dispose() }
                } catch [System.Threading.WaitHandleCannotBeOpenedException] {}
            }
        }
    } catch {
        # Legacy/denied event access: use the same exact process WM_CLOSE.
        [Console]::Error.WriteLine($_.Exception.Message)
    }
    foreach($process in $targets) {
        try {
            if($process.HasExited){continue}
            if($process.SessionId -ne $session){exit 22}
            $original[$process.Id]=$process.StartTime.ToUniversalTime().ToFileTimeUtc()
            # JUCE handles WM_CLOSE on its message thread and can save session.
            if($handshake){continue}
            $mainWindowWasNotified=$process.CloseMainWindow()
            if(-not $mainWindowWasNotified) {
                $null=[ArSonMixInstallerWindowShutdown]::CloseTopLevelWindows($process.Id)
            }
        } finally {$process.Dispose()}
    }
    $timer=[System.Diagnostics.Stopwatch]::StartNew()
    do {
        Start-Sleep -Milliseconds 125
        $live=@(Get-TargetProcesses)
        $remaining=@()
        foreach($process in $live) {
            try {
                if(-not $process.HasExited) {
                    $pidKey=$process.Id
                    if(-not $original.ContainsKey($pidKey) -or
                        $original[$pidKey] -ne $process.StartTime.ToUniversalTime().ToFileTimeUtc()){
                        exit 22 # never close a newly launched instance
                    }
                    $remaining+=,$pidKey
                }
            } finally {$process.Dispose()}
        }
        if($remaining.Count -eq 0) {
            if($script:unknownIdentity){exit 22}
            exit 0
        }
    } while($timer.Elapsed.TotalSeconds -lt $WaitSeconds)
    if(-not $OfferForceClose -or $script:unknownIdentity){exit 21}
    if(-not [ArSonMixInstallerWindowShutdown]::ConfirmForceClose()){exit 23}
    foreach($pidKey in $remaining) {
        if(-not [ArSonMixInstallerWindowShutdown]::ForceOriginal(
            $pidKey,$original[$pidKey],$target)) {
            # A normal exit during the consent dialog is also success. Only
            # the installer may proceed, after its exclusive EXE probe.
            $after=@(Get-TargetProcesses)
            $busy=$after.Count -ne 0 -or $script:unknownIdentity
            foreach($process in $after){$process.Dispose()}
            if($busy){exit 22}
        }
    }
    exit 0
} catch {
    # Fail closed: the installer will not attempt to replace a possibly
    # locked executable after an unverified shutdown operation.
    [Console]::Error.WriteLine($_.Exception.Message)
    exit 22
}
