# Dedicated exact packaged EXE startup proof; never open physical audio.
param(
    [Parameter(Mandatory=$true)][string]$OutputDir,
    [Parameter(Mandatory=$true)][string]$EvidenceDir,
    [Parameter(Mandatory=$true)][string]$ExpectedSha,
    [switch]$NativeSvgField,
    [switch]$InstalledLayout
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $OutputDir).Path
$manifest = Get-Content (Join-Path $root 'BUILD_PROVENANCE.json') -Raw | ConvertFrom-Json
if ($InstalledLayout -and !$NativeSvgField) { throw 'INSTALLED_NATIVE_SVG_PROBE_PROFILE_REQUIRED' }
# The versioned RC deliberately excludes private audition effects. Never let
# an arbitrary manifest or caller disable the normal FIELD Multiband probe.
$nativeBeta7Rc = $env:ARMIX_NATIVE_BETA7_RC -ceq 'true'
if ($nativeBeta7Rc -and (!$NativeSvgField -or $env:GITHUB_ACTIONS -cne 'true' -or
    $env:GITHUB_EVENT_NAME -cne 'pull_request' -or $env:GITHUB_REPOSITORY -cne 'masarray/arsonmix' -or
    $env:GITHUB_HEAD_REF -cnotmatch '^qualification/native-windows-beta([789]|10|11|12|13|14|15|16|18|19|20)$' -or
     $env:ARMIX_NATIVE_RC_VERSION -cne ('0.5.0-beta.' + ($env:GITHUB_HEAD_REF -creplace '^qualification/native-windows-beta','')) -or $env:GITHUB_BASE_REF -cne 'main' -or
    $env:EXPECTED_SOURCE_SHA -cne $ExpectedSha -or $manifest.nativeRcAppVersion -cne $env:ARMIX_NATIVE_RC_VERSION -or
    $manifest.nativeFxInventory.exeSha256 -cne $manifest.exeSha256 -or
    'Harmony V2' -cnotin $manifest.nativeFxInventory.nativeFx -or
    'Multiband Dynamics' -cnotin $manifest.nativeFxInventory.nativeFx)) {
    throw 'NATIVE_BETA7_RC_STARTUP_PROFILE_MISMATCH'
}
$exeName = if ($InstalledLayout) {'ArSonMix.exe'} else {'ArSonMix-GUI10CH-P012-Windows-x64.exe'}
$exe = Join-Path $root $exeName
$presentation = if ($NativeSvgField) {'NATIVE_JUCE_PRIMARY__WEBVIEW_FREE_FIELD'} else {'NATIVE_JUCE_PRIMARY__LAZY_COMPATIBILITY'}
if ($manifest.sourceCommit -ne $ExpectedSha -or
    $manifest.mixerPresentation -ne $presentation -or
    (Get-FileHash $exe -Algorithm SHA256).Hash.ToLowerInvariant() -ne $manifest.exeSha256) {
    throw 'NATIVE_PRIMARY_PACKAGE_IDENTITY_MISMATCH'
}
$evidence = New-Item -ItemType Directory -Path $EvidenceDir -Force
$receipt = Join-Path $evidence.FullName 'native-startup.json'
$png = Join-Path $evidence.FullName 'native-startup.png'
$alosis = @('alosis-default-100.png','alosis-default-80.png','alosis-default-120.png') | ForEach-Object { Join-Path $evidence.FullName $_ }
Remove-Item -LiteralPath (@($receipt,$png)+$alosis) -ErrorAction SilentlyContinue
# Exercise ordinary FIELD launch, NOT the updater health route which
# bypasses portable launch. The separate visual-check flag disarms audio
# and uses scratch data; exact compile-time FIELD policy prevents redirect.
$env:ARMIX_NATIVE_MIXER_PILOT = $null
$env:ARSONMIX_UPDATE_PROBE = $null
$env:ARSONMIX_PORTABLE_SUPERVISED = $null
$env:ARMIX_NATIVE_VISUAL_PROBE = [guid]::NewGuid().ToString()
$env:ARMIX_NATIVE_STARTUP_EVIDENCE = $evidence.FullName
$process = $null
# Run an isolated byte-identical copy; the distributable must never acquire
# probe Studio settings, browser cache, or updater health files.
$probeRoot = Join-Path $env:RUNNER_TEMP ('armix-primary-probe-' + $PID)
$probeLocal = Join-Path $probeRoot 'LocalAppData'
$probeApp = Join-Path $probeRoot 'AppData'
$oldLocal = $env:LOCALAPPDATA
$oldApp = $env:APPDATA
try {
    New-Item -ItemType Directory -Path $probeRoot,$probeLocal,$probeApp -Force | Out-Null
    $copy = Join-Path $probeRoot 'portable'
    Copy-Item -LiteralPath $root -Destination $copy -Recurse -Force
    $probeExe = Join-Path $copy $exeName
    if ((Get-FileHash $probeExe -Algorithm SHA256).Hash.ToLowerInvariant() -ne $manifest.exeSha256) { throw 'NATIVE_PRIMARY_PROBE_COPY_MISMATCH' }
    $env:LOCALAPPDATA = $probeLocal
    $env:APPDATA = $probeApp
    # Simulate a managed-launcher marker in the extracted test copy.
    # The dedicated FIELD EXE must remain the exact payload, never delegate
    # to ArSonMixAutoUpdate.ps1 even if a copied folder contains this marker.
    if (!$InstalledLayout) {
        'ARSONMIX_PORTABLE_LAUNCHER_V2' | Set-Content -LiteralPath (Join-Path $copy 'portable_launcher_v2.txt') -Encoding utf8
    }
    $process = Start-Process -FilePath $probeExe -ArgumentList '--native-field-visual-check' -WorkingDirectory $copy -PassThru
    if (-not $process.WaitForExit(45000)) { throw 'NATIVE_PRIMARY_STARTUP_TIMEOUT' }
    if ($process.ExitCode -ne 0) { throw "NATIVE_PRIMARY_PROCESS_FAILED: $($process.ExitCode)" }
    if (!(Test-Path -LiteralPath $receipt) -or !(Test-Path -LiteralPath $png)) {
        throw 'NATIVE_PRIMARY_STARTUP_EVIDENCE_MISSING'
    }
    $r = Get-Content -LiteralPath $receipt -Raw | ConvertFrom-Json
    if ($NativeSvgField -and $r.browserCompiled -ne $false) { throw 'NATIVE_PRIMARY_BROWSER_COMPILED_IN' }
    if ($manifest.PSObject.Properties["browserRuntimeDelivery"] -and
        $r.PSObject.Properties["separateBrowserWorkspaceBuilt"].Value -ne $true) { throw 'NATIVE_SVG_BROWSER_FEATURE_MISSING' }
    # A lean FIELD exercises native startup before a runtime is copied in.
    # Compiled capability must be true without claiming the dock is usable yet.
    if ($manifest.browserRuntimeDelivery -eq "REQUIRED_PENDING_STAGE" -and
        ($r.separateBrowserRuntimeAvailable -ne $false -or $r.separateBrowserActionsAvailable -ne $false)) {
        throw 'NATIVE_SVG_BROWSER_STAGING_STATE_MISMATCH'
    }
    if ($NativeSvgField -and $r.nativeMultibandPickerVerified -ne $true) { throw 'NATIVE_MULTIBAND_PICKER_RECEIPT_MISSING' }
    if ($NativeSvgField -and $r.nativeOwnedPlayerOpenCloseReopen -ne $true) { throw 'NATIVE_PLAYER_OWNED_REOPEN_NOT_VERIFIED' }
    if ($NativeSvgField) {
        if ($r.alosisEditorRasterVerified -ne $true -or $r.alosisSizeButtonsVerified -ne $true) { throw 'NATIVE_ALOSIS_RASTER_RECEIPT_MISSING' }
        foreach ($shot in $alosis) {
            if (!(Test-Path -LiteralPath $shot -PathType Leaf) -or (Get-Item -LiteralPath $shot).Length -lt 1000) {
                throw 'NATIVE_ALOSIS_RASTER_MISSING'
            }
        }
        $r | Add-Member -NotePropertyName alosisRasterSha256 -NotePropertyValue @($alosis | ForEach-Object {
            (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash.ToLowerInvariant()
        }) -Force
    }
    if ($r.sourceCommit -ne $ExpectedSha -or $r.renderer -ne 'NATIVE_JUCE_PRIMARY' -or
        $r.nativeShowing -ne $true -or $r.legacyShowing -ne $false -or
        $r.normalFieldVisualProbe -ne $true -or $r.autoUpdateHealthProbe -ne $false -or
        $r.executableName -ne $exeName -or
        $r.browserCreated -ne $false -or $r.browserReady -ne $false -or
        $r.visibleStrips -lt 1 -or $r.logicalOnly -ne $true -or
        $r.audioDeviceOpened -ne $false -or $r.width -lt 600 -or $r.height -lt 400 -or
        (Get-Item -LiteralPath $png).Length -lt 1000) {
        throw 'NATIVE_PRIMARY_VISIBLE_SURFACE_ASSERTION_FAILED'
    }
    $r | Add-Member -NotePropertyName exeSha256 -NotePropertyValue $manifest.exeSha256 -Force
    $r | Add-Member -NotePropertyName screenshotSha256 -NotePropertyValue (Get-FileHash $png -Algorithm SHA256).Hash.ToLowerInvariant() -Force
    $r | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $receipt -Encoding utf8
    Write-Host "NATIVE_PRIMARY_STARTUP_PASS: $ExpectedSha / $($manifest.exeSha256) / browser never constructed / populated logical workspace / no physical audio"
} finally {
    if ($process -and !$process.HasExited) { Stop-Process -Id $process.Id -Force }
    $env:ARSONMIX_UPDATE_PROBE = $null
    $env:ARMIX_NATIVE_VISUAL_PROBE = $null
    $env:ARMIX_NATIVE_STARTUP_EVIDENCE = $null
    $env:LOCALAPPDATA = $oldLocal
    $env:APPDATA = $oldApp
    if (Test-Path -LiteralPath $probeRoot) { Remove-Item -LiteralPath $probeRoot -Recurse -Force -ErrorAction SilentlyContinue }
}
