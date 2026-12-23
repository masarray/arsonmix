# SPDX-License-Identifier: AGPL-3.0-only
# Read-only qualification check. Never changes exclusions, path choice, or policy.
function Assert-DefenderPolicy($pref) {
    if ($null -eq $pref.DisableArchiveScanning) { throw 'ARCHIVE_POLICY_UNKNOWN_STOP' }
    $pathCount=@($pref.ExclusionPath | Where-Object {$_}).Count
    $extensionCount=@($pref.ExclusionExtension | Where-Object {$_}).Count
    $processCount=@($pref.ExclusionProcess | Where-Object {$_}).Count
    Write-Host "DEFENDER_POLICY_READBACK archiveDisabled=$($pref.DisableArchiveScanning) pathEntries=$pathCount extensionEntries=$extensionCount processEntries=$processCount"
    if ($pref.DisableArchiveScanning) { throw 'ARCHIVE_SCAN_DISABLED_STOP' }
    # A file path check alone cannot prove arbitrary contextual/process exclusion
    # behavior for all build, packaging, renderer and scanner subprocesses.
    if ($processCount) { throw 'PROCESS_EXCLUSIONS_UNRESOLVED_STOP' }
    if (@($pref.ExclusionPath | Where-Object {$_ -match '\{|\}|(?i)Process:|ScanType:'}).Count) { throw 'CONTEXTUAL_EXCLUSION_UNRESOLVED_STOP' }
}
function Assert-DefenderPaths([string[]]$paths) {
    $platform=Join-Path $env:ProgramData 'Microsoft/Windows Defender/Platform'
    $cmd=Get-ChildItem -LiteralPath $platform -Directory -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending | ForEach-Object {Join-Path $_.FullName 'MpCmdRun.exe'} |
        Where-Object {Test-Path -LiteralPath $_ -PathType Leaf} | Select-Object -First 1
    if (!$cmd) {$cmd=Join-Path $env:ProgramFiles 'Windows Defender/MpCmdRun.exe'}
    if (!(Test-Path -LiteralPath $cmd -PathType Leaf)) { throw 'DOCUMENTED_EXCLUSION_CHECK_UNAVAILABLE_STOP' }
    # Defender may return a nonzero status for a negative answer; explicit
    # English "is not excluded" for this exact path is required either way.
    $PSNativeCommandUseErrorActionPreference=$false
    foreach ($path in ($paths | Select-Object -Unique)) {
        $normal=[IO.Path]::GetFullPath($path)
        $reply=@(& $cmd -CheckExclusion -Path $normal 2>&1 | ForEach-Object {"$_"})
        $rc=$LASTEXITCODE
        $pattern=[regex]::Escape($normal)+'"?\s+is not excluded\b'
        if ($rc -notin @(0,1) -or !($reply | Where-Object {$_ -match $pattern}) -or ($reply | Where-Object {$_ -match '\bis excluded\b'})) {
            Write-Host "FIXED_PATH_NOT_PROVEN_NOT_EXCLUDED $normal exit=$rc"
            throw 'FIXED_CANDIDATE_PATH_EXCLUSION_OR_UNCERTAIN_STOP'
        }
    }
}
