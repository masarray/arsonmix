# SPDX-License-Identifier: AGPL-3.0-only
# Windows CI distribution boundary: ONLY the actual JUCE GUI application,
# never a random ARMix* test executable returned by filesystem traversal.
param(
    [string] $BuildDir = "build",
    [string] $OutputDir = "dist",
    [switch] $NativeSvgField,
    [switch] $BrowserRuntimeStaging,
    [switch] $BrowserRuntimeExternal
)
Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

# Only a private FIELD may reuse the tester's already installed runtime.
if ($BrowserRuntimeExternal -and ($BrowserRuntimeStaging -or $env:FIELD_PREVIEW -cne 'true')) { throw 'BROWSER_EXTERNAL_PRIVATE_FIELD_ONLY' }
$browserConfigured = @(Get-Content -LiteralPath (Join-Path $BuildDir "CMakeCache.txt") | Where-Object { $_ -ceq "ARMIX_BROWSER_WORKSPACE:BOOL=ON" }).Count -eq 1
if ($browserConfigured -ne [bool]($BrowserRuntimeStaging -or $BrowserRuntimeExternal)) { throw "BROWSER_RUNTIME_STAGING_PROFILE_MISMATCH" }

# JUCE's PRODUCT_NAME is set in CMakeLists.txt. Fail closed if its build path
# changes rather than silently packaging an ASIO/CTest console application.
$appRelativePath = "ARMixConsole_artefacts/Release/AR MIX Studio.exe"
$app = Join-Path $BuildDir $appRelativePath
if (-not (Test-Path -LiteralPath $app -PathType Leaf)) {
    throw "Missing JUCE GUI executable at expected target: $app"
}
# An earlier 648KB artifact was a test console binary, not the mixer.
# Require a realistic lower bound in addition to exact path and PE subtype:
# small/missing embedded assets or a wrong target must fail the release.
$minimumGuiExeBytes = 4MB
$appBytes = (Get-Item -LiteralPath $app).Length
if ($appBytes -lt $minimumGuiExeBytes) {
    throw "GUI EXE too small ($appBytes bytes). Expected >= $minimumGuiExeBytes bytes with embedded JUCE/WebView UI."
}
# A release/FAT candidate must have feature parity with the owner-approved
# public alpha.26. Generic CMake defaults OMIT ImmerSIB; a successful build
# and 100/100 generic CTests never proved that the shipped FX picker had it.
# Check both the configured flags AND compiled native descriptor/scene bytes.
# The owner-approved acoustic implementation is pinned to public alpha.26:
# every SonKu kernel and ImmerSIB scene/processor source file must match.
& python (Join-Path $PSScriptRoot "verify_immersib_approved_pcm_sources.py")
if ($LASTEXITCODE -ne 0) {
    throw "WINDOWS_FAT_IMMERSIB_SONKU_APPROVED_PCM_SOURCE_MISMATCH"
}
$spatialVerifier = Join-Path $PSScriptRoot "verify_windows_spatial_fx_packaging.py"
$spatialEvidence = @(& python $spatialVerifier --build-dir $BuildDir --exe $app)
$spatialExit = $LASTEXITCODE
$spatialEvidence | Write-Output
$rappsonNative = @($spatialEvidence | Where-Object { $_ -clike "RAPPSON_NATIVE_BINARY_PASS *" }).Count -eq 1
if ($spatialExit -ne 0) {
    throw "WINDOWS_FAT_INCOMPLETE_SPATIAL_FX: ImmerSIB and 8D-SonKu P9.9 must be compiled into the actual GUI"
}


# The pinned sources above remain the public P102.3 reference. The
# audition is a compiler-scoped selection of a different post EQ. Record
# it only when the configure cache and the *actual* shipped PE agree.
$balanceRows = @(Select-String -LiteralPath (Join-Path $BuildDir 'CMakeCache.txt') -Pattern '^ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD:BOOL=(ON|OFF)$')
if ($balanceRows.Count -ne 1) { throw 'IMMER_SIB_AUDITION_CACHE_IDENTITY_MISSING_OR_AMBIGUOUS' }
$naturalBalanceExpected = $balanceRows[0].Line -ceq 'ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD:BOOL=ON'
$marker = 'ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD_AUDITION_V2' + [char]0
$appAscii = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $app).Path))
$naturalBalanceCompiled = $appAscii.IndexOf($marker, [StringComparison]::Ordinal) -ge 0
$staleNaturalBalanceMarker = 'ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD_AUDITION_V1' + [char]0
if ($appAscii.IndexOf($staleNaturalBalanceMarker, [StringComparison]::Ordinal) -ge 0) {
    throw 'IMMER_SIB_AUDITION_STALE_EXE_REBUILD_REQUIRED'
}
Remove-Variable appAscii
if ($naturalBalanceCompiled -ne $naturalBalanceExpected) { throw 'IMMER_SIB_AUDITION_CACHE_TO_EXE_MISMATCH' }
if ($naturalBalanceCompiled -and $env:FIELD_PREVIEW -cne 'true') { throw 'IMMER_SIB_AUDITION_CANNOT_PACKAGE_OUTSIDE_FIELD' }
$immersibAcousticProfile = if ($naturalBalanceCompiled) {
    'NATURAL_BALANCE_PRIVATE_FIELD_AUDITION_V2'
} else {
    'P102_3_OWNER_APPROVED_REFERENCE'
}


# Structural PE check: AMD64 + PE32+ + Windows GUI subsystem (2).
# Our previous wildcard packaging accidentally shipped a valid x64 CONSOLE
# test binary (subsystem 3). File names, build success and CTest alone are
# NOT sufficient proof of the distributable executable's target identity.
$stream = [System.IO.File]::OpenRead((Resolve-Path -LiteralPath $app).Path)
try {
    if ($stream.Length -lt 512) { throw "Truncated Windows executable" }
    $reader = [System.IO.BinaryReader]::new($stream)
    if ($reader.ReadUInt16() -ne 0x5a4d) { throw "Not a DOS/PE executable" }
    $stream.Position = 0x3c
    $peOffset = $reader.ReadInt32()
    if ($peOffset -lt 64 -or $peOffset -gt $stream.Length - 128) {
        throw "Invalid PE header offset"
    }
    $stream.Position = $peOffset
    if ($reader.ReadUInt32() -ne 0x00004550) { throw "Invalid PE signature" }
    $machine = $reader.ReadUInt16()
    if ($machine -ne 0x8664) { throw "Expected AMD64 executable, machine=0x$($machine.ToString('x'))" }
    $stream.Position = $peOffset + 24
    $magic = $reader.ReadUInt16()
    if ($magic -ne 0x020b) { throw "Expected PE32+ optional header" }
    $stream.Position = $peOffset + 24 + 68
    $subsystem = $reader.ReadUInt16()
    if ($subsystem -ne 2) {
        throw "Expected Windows GUI subsystem 2, got $subsystem (a test console EXE is NOT the app)"
    }
} finally {
    $stream.Dispose()
}

$gitSha = (& git rev-parse HEAD).Trim()
if ($LASTEXITCODE -ne 0 -or $gitSha -notmatch '^[0-9a-f]{40}$') {
    throw "Cannot attest packaged source Git commit"
}
# Refuse a valid PE/CTest artifact which embeds the WRONG browser renderer.
# This is the source/asset attestation for the exact approved Pages GUI.
$approvedGuiDir = Join-Path $BuildDir "approved_gui"
. (Join-Path $PSScriptRoot "resolve_approved_gui_python.ps1")
$approvedGuiPython = Resolve-ArSonMixApprovedGuiPython -BuildDir $BuildDir
# Validate the ACTUAL compiled Windows taskbar/EXE icon against the approved
# committed PNG, not merely CMake resource names or an unverified .ico.
& $approvedGuiPython scripts/verify_windows_pe_brand_icon.py --exe $app --approved assets/icon/arsonmix-256.png
if ($LASTEXITCODE -ne 0) { throw "WINDOWS BRAND PE ICON MISMATCH: compiled app icon differs from approved ArSonMix" }
if ($NativeSvgField) {
    $nativeReceipt = & $approvedGuiPython scripts/verify_windows_native_svg_field.py --build-dir $BuildDir --exe $app
    if ($LASTEXITCODE -ne 0) { throw "NATIVE SVG FIELD BUILD/BINARY CHECK FAILED" }
    $nativeReceipt = $nativeReceipt | ConvertFrom-Json
} else {
    & $approvedGuiPython scripts/build_approved_native_gui.py --out $approvedGuiDir --verify
    if ($LASTEXITCODE -ne 0) { throw "APPROVED GUI PROVENANCE MISMATCH: generated bundle differs from Pages" }
    $approvedGuiManifestPath = Join-Path $approvedGuiDir "approved-gui-manifest.json"
    $approvedGui = Get-Content -LiteralPath $approvedGuiManifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($approvedGui.authoritativePagesRoute -ne "/preview/" -or
        $approvedGui.authoritativePagesOutput -ne "preview/index.html" -or
        $approvedGui.adapterState -ne "SCAFFOLD_ONLY__NOT_LIVE_PCM") {
        throw "Native GUI bundle does not match approved Pages renderer and truthful M1 status"
    }
}
New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
$exeName = "ArSonMix-GUI10CH-P012-Windows-x64.exe"
$destination = Join-Path $OutputDir $exeName
Copy-Item -LiteralPath $app -Destination $destination -Force
$readme = if ($NativeSvgField) {"docs/NATIVE_SVG_FIELD_README.md"} else {"README.md"}
$fatGuide = "docs/FIRST_SOUND_FAT_QUICKSTART_20261101.md"
if (-not (Test-Path -LiteralPath $fatGuide -PathType Leaf)) {
    throw "Missing hardware FAT guide"
}
Copy-Item -LiteralPath $readme -Destination (Join-Path $OutputDir "README.md")
# Verify *compiled* JUCE BinaryData, not loose legal documents in the ZIP.
& python scripts/verify_embedded_legal.py --binary $destination
if ($LASTEXITCODE -ne 0) { throw "Compiled native mixer lacks the exact-source embedded legal texts" }
Copy-Item -LiteralPath $fatGuide -Destination (Join-Path $OutputDir "HARDWARE_FAT_GUIDE.md")
Copy-Item -LiteralPath "installer/ArSonMixStartupDiagnostics.ps1" -Destination $OutputDir
# Selective FAT-only extraction from parked #270, no PCM or GUI production code.
$fatBundleFiles = @("collect_hardware_fat_windows.ps1", "m3e_fat_evidence_gate.mjs")
foreach ($file in $fatBundleFiles) {
    $source = Join-Path "scripts" $file
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
        throw "Missing reviewed M3-E FAT tool: $source"
    }
    Copy-Item -LiteralPath $source -Destination (Join-Path $OutputDir $file) -Force
}
# Same executable, same features. Portable ZIP selects the adjacent Studio/
# data root; installed apps without this file continue using legacy AppData.
"ARSONMIX_PORTABLE_WORKSPACE_V1" |
    Set-Content -LiteralPath (Join-Path $OutputDir "portable_mode.txt") -Encoding utf8

$manifest = [ordered]@{
    schema = "arsonmix.native-artifact-provenance.v1"
    sourceCommit = $gitSha
    gui = "10 SOURCE CHANNELS + STEREO MASTER (PR #73)"
    engine = "R0B VERIFIED DIRECT 10CH PLUS FOUR AUX PREPARED NATIVE MIXER__PREVIEW"
    nativeDSP = "NATIVE_TEN_INPUT_CHANNELS_FOUR_DEDICATED_STEREO_AUX_RETURNS_MASTER__EXPLICIT_PATCH_ACK"
    storageMode = "PORTABLE_MARKER__USER_STUDIO_EMPTY_AT_RELEASE"
    guiExeBytes = $appBytes
    guiExeMinimumBytes = $minimumGuiExeBytes
    runtimeDependency = $(if ($NativeSvgField) {"NO_WEBVIEW2_RUNTIME"} else {"MICROSOFT_EDGE_WEBVIEW2_RUNTIME_REQUIRED_ON_HARDWARE"})
    webView2LoaderMode = $(if ($NativeSvgField) {"JUCE_WEB_BROWSER_COMPILED_OUT"} else {"JUCE_WEBVIEW2_LOADER_STATIC_LINKED_V1"})
    guiStartupVerification = $(if ($NativeSvgField) {"NATIVE_PRIMARY_STARTUP_VERIFICATION_REQUIRED"} else {"WEBVIEW2_PREFLIGHT_AND_AR_MIX_GUI_READY_HANDSHAKE"})
    appTarget = "ARMixConsole"
    expectedTargetPath = $appRelativePath
    executable = $exeName
    peMachine = "AMD64 (0x8664)"
    peFormat = "PE32+"
    peSubsystem = "WINDOWS_GUI (2)"
    exeSha256 = (Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash.ToLowerInvariant()
    startupDiagnosticsSha256 = (Get-FileHash -LiteralPath (Join-Path $OutputDir "ArSonMixStartupDiagnostics.ps1") -Algorithm SHA256).Hash.ToLowerInvariant()
    fatCollectorSha256 = (Get-FileHash -LiteralPath (Join-Path $OutputDir "collect_hardware_fat_windows.ps1") -Algorithm SHA256).Hash.ToLowerInvariant()
    fatGateSha256 = (Get-FileHash -LiteralPath (Join-Path $OutputDir "m3e_fat_evidence_gate.mjs") -Algorithm SHA256).Hash.ToLowerInvariant()
    legalEmbedding = "JUCE_BINARYDATA_OFFLINE_LEGAL_CENTER_V1"
    hrirNoticeSha256 = (Get-FileHash -LiteralPath "docs/THIRD_PARTY_8D_SONKU_HRTF.md" -Algorithm SHA256).Hash.ToLowerInvariant()
    licenseTextSha256 = (Get-FileHash -LiteralPath "LICENSE" -Algorithm SHA256).Hash.ToLowerInvariant()
    licenseNoticeSha256 = (Get-FileHash -LiteralPath "LICENSE-NOTICE.txt" -Algorithm SHA256).Hash.ToLowerInvariant()
    signalsmithStretchLicenseSha256 = (Get-FileHash -LiteralPath "third_party/signalsmith/LICENSE-STRETCH.txt" -Algorithm SHA256).Hash.ToLowerInvariant()
    signalsmithLinearLicenseSha256 = (Get-FileHash -LiteralPath "third_party/signalsmith/LICENSE-LINEAR.txt" -Algorithm SHA256).Hash.ToLowerInvariant()
    interOflLicenseSha256 = (Get-FileHash -LiteralPath "web/assets/fonts/OFL-LICENSE-Inter.txt" -Algorithm SHA256).Hash.ToLowerInvariant()
    vbCableNoticeSha256 = (Get-FileHash -LiteralPath "installer/VB-CABLE-NOTICE.txt" -Algorithm SHA256).Hash.ToLowerInvariant()
    spatialFxBuild = "SONKU_P99_AND_IMMERSIB_NATIVE_CATALOG_PLUS_SIX_EMBEDDED_SCENES_VERIFIED"
    spatialFxCatalogId = "armix.builtin.imersip.v1"
    immersibAcousticProfile = $immersibAcousticProfile
    rappsonNative = $rappsonNative
    rappsonNativeField = ($env:FIELD_PREVIEW -ceq "true")
    fatStatus = "SOFTWARE_VERIFIED_PREVIEW_CANDIDATE"
    note = "No assertion of clean 0-FX sound, measured round-trip latency or native render-hardware XRUN."
}
if ($NativeSvgField) {
    if ($nativeReceipt.exeSha256 -cne $manifest.exeSha256) { throw 'NATIVE_SVG_FIELD_PE_RECEIPT_MISMATCH' }
    $manifest['mixerPresentation'] = 'NATIVE_JUCE_PRIMARY__WEBVIEW_FREE_FIELD'
    $manifest['nativeSvgBinaryEvidence'] = $nativeReceipt
} else {
    $manifest['approvedGuiRoute'] = $approvedGui.authoritativePagesRoute
    $manifest['approvedGuiOutput'] = $approvedGui.authoritativePagesOutput
    $manifest['approvedGuiCanonicalSource'] = $approvedGui.canonicalSource
    $manifest.approvedGuiCanonicalSha256 = $approvedGui.canonicalSourceSha256
    $manifest.approvedGuiPagesSha256 = $approvedGui.approvedPagesHtmlSha256
    $manifest.approvedGuiNativeHtmlSha256 = $approvedGui.nativeHtmlSha256
    $manifest.approvedGuiManifestSha256 = (Get-FileHash -LiteralPath $approvedGuiManifestPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $manifest['approvedGuiResourceCount'] = @($approvedGui.files).Count
    $manifest['approvedGuiSource'] = "site/preview-v2 DOM + site/preview-buttons approved PNG skin (deterministic JUCE BinaryData)"
    $manifest['approvedGuiAdapterStatus'] = "SCAFFOLD_ONLY__NOT_LIVE_PCM"
    $manifest['guiCalibration'] = "APPROVED_PAGES_VISUAL_PROVENANCE_ONLY__M1_NOT_PRODUCT_READY"
}
# Use the same offline CC0 pack for native FIELD and installed builds.
$nativeMixerPrimary = @(Get-Content -LiteralPath (Join-Path $BuildDir "CMakeCache.txt") | Where-Object { $_ -ceq "ARMIX_NATIVE_MIXER_PRIMARY:BOOL=ON" }).Count -eq 1
if ($nativeMixerPrimary) {
    $starterSource = Join-Path $PSScriptRoot "../assets/soundpad-starter"
    $starterTarget = Join-Path $OutputDir "SoundPad Starter"
    New-Item -ItemType Directory -Force -Path $starterTarget | Out-Null
    $starterDigests = [ordered]@{}
    foreach ($name in @("gasp.wav","wah-wah.wav","laugh.wav","cartoon-punch.wav","SOURCE-NOTICE.txt")) {
        $source = Join-Path $starterSource $name
        $target = Join-Path $starterTarget $name
        Copy-Item -LiteralPath $source -Destination $target -Force
        $starterDigests[$name] = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant()
    }
    $manifest["soundPadStarterSha256"] = $starterDigests
}
if ($BrowserRuntimeStaging) { $manifest["browserRuntimeDelivery"] = "REQUIRED_PENDING_STAGE" }
if ($BrowserRuntimeExternal) { $manifest["browserRuntimeDelivery"] = "EXTERNAL_EXISTING_RUNTIME_PRIVATE_FIELD" }
$manifest | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath (Join-Path $OutputDir "BUILD_PROVENANCE.json") -Encoding utf8
Write-Host "Verified JUCE Windows GUI executable (not a test binary): $app"
Write-Host "Package source commit: $gitSha"
Write-Host "App SHA256: $($manifest.exeSha256)"
