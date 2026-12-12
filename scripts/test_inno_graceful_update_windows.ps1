# SPDX-License-Identifier: AGPL-3.0-only
# Fast Windows Inno/Restart Manager smoke, independent of JUCE.
# The staged .exe is a test-only WinForms window, NOT a product release.
Set-StrictMode -Version Latest
# Offline functional policy gate for the actual shipped updater script.
# This mode never reads an install, touches a live process or calls the network.
$updaterPolicy=Join-Path (Resolve-Path .).Path "installer/ArSonMixAutoUpdate.ps1"
$policyOutput=& "$env:WINDIR\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -File $updaterPolicy -OwnerProcessId 1 -PolicySelfTest
if($LASTEXITCODE -ne 0 -or $policyOutput -notcontains 'ARSONMIX_UPDATER_POLICY_PASS' -or
   $policyOutput -notcontains 'ARSONMIX_UPDATER_EXACT_IMAGE_POLICY_PASS' -or
   $policyOutput -notcontains 'ARSONMIX_UPDATER_CACHE_AND_RECOVERY_PASS' -or
   $policyOutput -notcontains 'ARSONMIX_UPDATER_RETRY_POLICY_PASS' -or
   $policyOutput -notcontains 'ARSONMIX_UPDATER_SELF_REPAIR_POLICY_PASS' -or
   $policyOutput -notcontains 'ARSONMIX_UPDATER_STAGED_INTEGRITY_PASS' -or
   $policyOutput -notcontains 'ARSONMIX_UPDATER_AUTONOMOUS_POLICY_PASS' -or
   $policyOutput -notcontains 'ARSONMIX_UPDATER_RESUME_POLICY_PASS' -or
   $policyOutput -notcontains 'ARSONMIX_UPDATER_OFFLINE_ROLLBACK_LEASE_PASS' -or
   $policyOutput -notcontains 'ARSONMIX_UPDATER_ATTESTATION_POLICY_PASS'){
    throw "Smart updater offline version/origin/duplicate-asset policy failed: $policyOutput"
}
Write-Host "ARSONMIX_UPDATER_POLICY_PASS"

# Check the exact shipped WebView2 helper in a pure non-network policy mode.
$webviewPolicy=Join-Path (Resolve-Path .).Path "installer/ArSonMixWebView2Prerequisite.ps1"
$webviewOutput=& "$env:WINDIR\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -File $webviewPolicy -PolicySelfTest
if($LASTEXITCODE -ne 0 -or $webviewOutput -notcontains 'ARSONMIX_WEBVIEW2_PREREQUISITE_POLICY_PASS') {
    throw "WebView2 secure bootstrapper policy failed: $webviewOutput"
}
Write-Host "ARSONMIX_WEBVIEW2_PREREQUISITE_POLICY_PASS"

# Real installed Start-menu diagnostic helper: classify synthetic crash
# evidence without registry access, network, VSTs, audio or Windows 10 VM.
$startupPolicy=Join-Path (Resolve-Path .).Path "installer/ArSonMixStartupDiagnostics.ps1"
$startupOutput=& "$env:WINDIR\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -File $startupPolicy -PolicySelfTest
if($LASTEXITCODE -ne 0 -or $startupOutput -notcontains 'ARSONMIX_STARTUP_DIAGNOSTIC_POLICY_PASS') {
    throw "Startup diagnostics classification regression: $startupOutput"
}
Write-Host "ARSONMIX_STARTUP_DIAGNOSTIC_POLICY_PASS"
$setupPolicy=Get-Content -Raw -LiteralPath 'installer/ArSonMix.iss'
$dependencyPolicy=Get-Content -Raw -LiteralPath $webviewPolicy
$diagnosticPolicy=Get-Content -Raw -LiteralPath $startupPolicy
if ($setupPolicy -match '(?im)^\s*MinVersion\s*=' -or
    $dependencyPolicy -match '(?i)CurrentBuildNumber|Is64BitOperatingSystem' -or
    $diagnosticPolicy -notmatch '\$SafeWebViewProfile -and \$exe -and \$requiresWebView\)') {
    throw 'ArSonMix must not impose a product-specific OS build admission gate'
}
Write-Host 'ARSONMIX_NO_PRODUCT_OS_GATE_PASS'

$ErrorActionPreference="Stop"
# Exercise the same distribution verifier on an actual Windows nested archive.
. (Join-Path $PSScriptRoot "windows_zip_member_paths.ps1")
$zipWork=Join-Path $env:RUNNER_TEMP ("armix-zip-fixture-"+[guid]::NewGuid().ToString("N"))
try{
    $zipRoot=Join-Path $zipWork 'dist'
    $moduleDir=Join-Path $zipRoot 'FactoryFX/ArSonEQ/ArSonEQ.vst3/Contents/x86_64-win'
    New-Item -ItemType Directory -Force -Path $moduleDir | Out-Null
    Set-Content -LiteralPath (Join-Path $zipRoot 'README.md') -Value 'fixture'
    $module=Join-Path $moduleDir 'ArSonEQ.vst3'
    Set-Content -LiteralPath $module -Value 'fixture module bytes'
    $relative=Get-ArSonMixZipRelativePath $zipRoot $module
    if($relative -cne 'FactoryFX/ArSonEQ/ArSonEQ.vst3/Contents/x86_64-win/ArSonEQ.vst3'){throw "Windows nested path normalization failed: $relative"}
    $zipPath=Join-Path $zipWork 'portable.zip'
    Compress-Archive -Path (Join-Path $zipRoot '*') -DestinationPath $zipPath -Force
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip=[IO.Compression.ZipFile]::OpenRead($zipPath)
    try{
        Assert-ArSonMixZipPayload $zip $zipRoot
        Set-Content -LiteralPath $module -Value 'tampered module bytes'
        $rejected=$false
        try{Assert-ArSonMixZipPayload $zip $zipRoot}catch{if($_.Exception.Message -like 'ZIP payload SHA256 mismatch:*'){$rejected=$true}else{throw}}
        if(-not $rejected){throw 'ZIP tamper regression not rejected'}
        Remove-Item -LiteralPath $module
        $rejected=$false
        try{Assert-ArSonMixZipPayload $zip $zipRoot}catch{if($_.Exception.Message -like 'ZIP does not contain exactly*'){$rejected=$true}else{throw}}
        if(-not $rejected){throw 'ZIP extra member regression not rejected'}
    }finally{$zip.Dispose()}
    Write-Host 'FACTORYFX_NESTED_WINDOWS_ZIP_INVENTORY_PASS'
}finally{
    # The isolated ZIP fixture may still have a transient Windows directory
    # handle after the archive is disposed. Use bounded cleanup retries on
    # this unique runner-temp path; never suppress a persistent error or
    # change the actual payload integrity assertions above.
    for($attempt=0;$attempt -lt 8;$attempt++){
        if(-not (Test-Path -LiteralPath $zipWork)){break}
        try{
            [IO.Directory]::Delete($zipWork,$true)
            break
        }catch{
            if(-not (Test-Path -LiteralPath $zipWork)){break}
            if($attempt -eq 7){throw}
            Start-Sleep -Milliseconds 250
        }
    }
    if(Test-Path -LiteralPath $zipWork){throw "ZIP fixture cleanup incomplete: $zipWork"}
}

$root=(Resolve-Path .).Path
$work=Join-Path $env:RUNNER_TEMP ("arsonmix-inno-smoke-"+[guid]::NewGuid().ToString("N"))
$stage=Join-Path $work "stage"
$out=Join-Path $work "compiled"
$install=Join-Path $work "installed"
$ready=Join-Path $work "ready.marker"
$closed=Join-Path $work "closed.marker"
$log=Join-Path $work "upgrade.log"
$studio=Join-Path $env:APPDATA "AR-MIX-Studio"
$fixtureProcess=$null
$unrelatedLink=$null
$privateSentinel=Join-Path $studio ("installer-smoke-"+[guid]::NewGuid().ToString("N")+".keep")

function Assert-Condition([bool]$condition,[string]$message) {
    if(-not $condition){throw $message}
}
function Test-VBCableSmartDetection {
    $bootstrap=Join-Path $root "installer/ArSonMixVBCableInstall.ps1"
    $originalAppData=$env:APPDATA
    $boot=[DateTime]::SpecifyKind([DateTime]"2026-11-01", [DateTimeKind]::Utc)
    function Get-CimInstance {
        [CmdletBinding()] param([string]$ClassName)
        [pscustomobject]@{LastBootUpTime=$boot}
    }
    function Get-PnpDevice {
        [CmdletBinding()] param([switch]$PresentOnly)
        if ($case.Device -eq 'error') { throw "Fixture PnP query denied" }
        if ($case.Device -eq 'absent' -or ($case.Device -eq 'offline' -and $PresentOnly)) { return }
        [pscustomobject]@{FriendlyName="CABLE Output (VB-Audio Virtual Cable)";Status="OK"}
    }
    # Mock vendor handoff: no real device, driver, elevation, or external EXE.
    $global:ArSonMixTestVendorHandoffCount=0
    function Start-Process {
        $global:ArSonMixTestVendorHandoffCount++
        throw "Fixture vendor handoff failure before process handle"
    }
    function Get-AuthenticodeSignature {
        [CmdletBinding()] param([string]$LiteralPath)
        [pscustomobject]@{Status='Valid';SignerCertificate=[pscustomobject]@{Subject='CN=VB-Audio'}}
    }
    try {
        foreach ($case in @(
            @{Name='healthy'; Device='present'; Expected='ALREADY_PRESENT'},
            @{Name='offline'; Device='offline'; Expected='REPAIR_REQUIRED'},
            @{Name='pending'; Device='absent'; Expected='PENDING_REBOOT'; RecordedBoot=$boot},
            @{Name='pending-query-denied'; Device='error'; Expected='PENDING_REBOOT'; RecordedBoot=$boot},
            @{Name='after-reboot'; Device='present'; Expected='ALREADY_PRESENT'; RecordedBoot=$boot.AddDays(-1)},
            @{Name='missing-after-reboot'; Device='absent'; Expected='REPAIR_REQUIRED'; RecordedBoot=$boot.AddDays(-1)},
            @{Name='missing'; Device='absent'; Expected='FAILED'; Reason='Bundled driver ZIP absent'},
            @{Name='query-failure'; Device='error'; Expected='FAILED'; Reason='Fixture PnP query denied'},
            @{Name='interrupted-uac-missing'; Device='absent'; Expected='REPAIR_REQUIRED'; PreviousState='AWAITING_UAC'},
            @{Name='interrupted-uac-present'; Device='present'; Expected='ALREADY_PRESENT'; PreviousState='AWAITING_UAC'},
            @{Name='repair-missing'; Device='absent'; Expected='REPAIR_REQUIRED'; PreviousState='REPAIR_REQUIRED'},
            @{Name='unknown-state-missing'; Device='absent'; Expected='REPAIR_REQUIRED'; PreviousState='UNKNOWN'},
            @{Name='corrupt-status'; Device='absent'; Expected='REPAIR_REQUIRED'; Corrupt=$true},
            @{Name='corrupt-status-but-healthy'; Device='present'; Expected='ALREADY_PRESENT'; Corrupt=$true},
            @{Name='empty-json-status'; Device='absent'; Expected='REPAIR_REQUIRED'; PreviousState=''}
        )) {
            $env:APPDATA=Join-Path $work ("cable-"+$case.Name)
            $status=Join-Path $env:APPDATA "AR-MIX-Studio/VB-CABLE-STATUS.json"
            $statusFixture=@{}
            if ($case.ContainsKey('RecordedBoot')) {
                $statusFixture.state='PENDING_REBOOT'
                $statusFixture.bootUtc=$case.RecordedBoot.ToString('o')
            }
            if ($case.ContainsKey('PreviousState')) { $statusFixture.state=$case.PreviousState }
            if ($statusFixture.Count -gt 0 -or $case.ContainsKey('Corrupt')) {
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent $status) | Out-Null
                if ($case.ContainsKey('Corrupt')) {
                    '{ invalid incomplete installer status' | Set-Content -LiteralPath $status
                } else {
                    $statusFixture | ConvertTo-Json | Set-Content -LiteralPath $status
                }
            }
            # Deliberately absent payload: the missing-device case alone should
            # check for the archive. Presence and pending must return earlier.
            & $bootstrap -Archive (Join-Path $work 'absent-vendor.zip') -ExpectedSha256 ('0'*64)
            $result=Get-Content -LiteralPath $status -Raw | ConvertFrom-Json
            Assert-Condition ($result.state -ceq $case.Expected) "VB-CABLE state mismatch for $($case.Name): $($result.state) ($($result.reason))"
            if ($case.ContainsKey('Reason')) {
                Assert-Condition ($result.reason -ceq $case.Reason) "VB-CABLE reason mismatch for $($case.Name)"
            }
        }
        Assert-Condition ($global:ArSonMixTestVendorHandoffCount -eq 0) "Preflight PnP fixtures unexpectedly launched vendor"
        # Simulate the shortcut racing the Setup finish action.
        $env:APPDATA=Join-Path $work 'cable-occupied'
        $state=Join-Path $env:APPDATA 'AR-MIX-Studio'
        New-Item -ItemType Directory -Force -Path $state | Out-Null
        $lease=[IO.File]::Open((Join-Path $state 'VB-CABLE-INSTALL.lock'),
            [IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
        try {
            & $bootstrap -Archive (Join-Path $work 'absent-vendor.zip') -ExpectedSha256 ('0'*64)
            Assert-Condition ($LASTEXITCODE -eq 4) "Concurrent VB-CABLE action did not decline"
            Assert-Condition (-not (Test-Path -LiteralPath (Join-Path $state 'VB-CABLE-STATUS.json'))) "Concurrent action touched the first driver's transaction record"
        } finally { $lease.Dispose() }
        # Use a synthetic ZIP and a mocked signature to enter the *real*
        # setup handoff code without ever executing a driver or showing UAC.
        $source=Join-Path $work 'vendor-handoff-source'
        New-Item -ItemType Directory -Force -Path $source | Out-Null
        foreach($name in @('VBCABLE_Setup_x64.exe','README.txt','LICENSE.txt','setup.ini','manifest.txt')){
            [IO.File]::WriteAllText((Join-Path $source $name), "FAKE_FIXTURE_ONLY_$name")
        }
        $archive=Join-Path $work 'synthetic-vendor.zip'
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        [IO.Compression.ZipFile]::CreateFromDirectory($source,$archive)
        $sha=(Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash
        $env:APPDATA=Join-Path $work 'cable-vendor-handoff'
        $record=Join-Path $env:APPDATA 'AR-MIX-Studio/VB-CABLE-STATUS.json'
        & $bootstrap -Archive $archive -ExpectedSha256 $sha
        $outcome=Get-Content -LiteralPath $record -Raw | ConvertFrom-Json
        Assert-Condition ($outcome.state -ceq 'REPAIR_REQUIRED') "Failed vendor handoff became retryable: $($outcome.state)"
        Assert-Condition ($global:ArSonMixTestVendorHandoffCount -eq 1) "Fixture did not reach single mocked vendor handoff"
        & $bootstrap -Archive $archive -ExpectedSha256 $sha
        $outcome=Get-Content -LiteralPath $record -Raw | ConvertFrom-Json
        Assert-Condition ($outcome.state -ceq 'REPAIR_REQUIRED') "Repeated setup did not remain fail-closed"
        Assert-Condition ($global:ArSonMixTestVendorHandoffCount -eq 1) "Repeat setup incorrectly relaunched uncertain vendor installer"
    } finally {
        $env:APPDATA=$originalAppData
        Remove-Variable -Name ArSonMixTestVendorHandoffCount -Scope Global -ErrorAction SilentlyContinue
    }
    Write-Host 'VBCABLE_SMART_DETECTION_PASS'
}
function Show-UpgradeDiagnostics([string]$logFile){
    if(Test-Path -LiteralPath $logFile){
        Get-Content -LiteralPath $logFile |
          Select-String -Pattern 'Restart Manager|close application|closing application|file in use|ArSonMix|error|installing' |
          Select-Object -Last 45 |
          ForEach-Object {Write-Host "INNO_RESTART_MANAGER_LOG: $($_.Line)"}
    }else{Write-Host "INNO_RESTART_MANAGER_LOG_MISSING"}
}
try {
    Test-VBCableSmartDetection
    New-Item -ItemType Directory -Force -Path $stage,$out,$install,$studio | Out-Null
    "private-user-data" | Set-Content -LiteralPath $privateSentinel
    $csc=Join-Path $env:WINDIR "Microsoft.NET/Framework/v4.0.30319/csc.exe"
    Assert-Condition (Test-Path -LiteralPath $csc -PathType Leaf) "Windows C# compiler missing"
    & $csc "/nologo" "/target:winexe" "/reference:System.Windows.Forms.dll" "/out:$(Join-Path $stage 'verified-gui.exe')" (Join-Path $root "tests/fixtures/installer_graceful_close.cs")
    Assert-Condition ($LASTEXITCODE -eq 0) "Test-only WinForms fixture failed to compile"
    Copy-Item -LiteralPath (Join-Path $root "assets/icon/arsonmix-app.ico") -Destination (Join-Path $stage "arsonmix-app.ico")
    # Source legal texts are embedded in the Setup executable by Inno itself;
    # the test-only staged EXE deliberately has no JUCE resources.
    '{"sourceCommit":"TEST_FIXTURE_ONLY","fatStatus":"NOT_A_PRODUCT"}' | Set-Content -LiteralPath (Join-Path $stage "BUILD_PROVENANCE.json")
    # Contract fixture, NEVER vendor bytes: /VERYSILENT has the optional
    # vendor step skipped in silent mode. This proves ordinary repair/upgrade can
    # run without administrator UAC or third-party device side effects.
    # Only the production FAT path downloads and SHA-verifies official ZIP.
    [IO.File]::WriteAllBytes((Join-Path $stage "VBCABLE_Driver_Pack45.zip"),
        [Text.Encoding]::ASCII.GetBytes("TEST_FIXTURE_ONLY_NOT_A_VB_AUDIO_DRIVER"))
    Copy-Item -LiteralPath (Join-Path $root "installer/VB-CABLE-NOTICE.txt") -Destination (Join-Path $stage "VB-CABLE-NOTICE.txt")
    & ./scripts/prepare_update_verifier.ps1 -StageDirectory $stage
    $found=Get-Command ISCC.exe -ErrorAction SilentlyContinue
    $iscc=if($found){$found.Source}else{"C:\Program Files (x86)\Inno Setup 6\ISCC.exe"}
    Assert-Condition (Test-Path -LiteralPath $iscc -PathType Leaf) "ISCC.exe missing"
    & $iscc "/Qp" "/DSourceRoot=$stage" "/DOutputRoot=$out" "/DSourceAppVersion=0.5.0" "/DVBCableSha256=$('0'*64)" (Join-Path $root "installer/ArSonMix.iss")
    Assert-Condition ($LASTEXITCODE -eq 0) "Cannot compile Inno fixture setup"
    $setup=Join-Path $out "ArSonMix-Windows-x64-Setup-Preview.exe"
    Assert-Condition (Test-Path -LiteralPath $setup -PathType Leaf) "Compiled Inno test installer missing"
    $setupArgs=@("/VERYSILENT","/SUPPRESSMSGBOXES","/NORESTART","/CURRENTUSER","/NOCLOSEAPPLICATIONS","/DIR=$install")
    $firstLog=Join-Path $work "vbcable-silent-install.log"
    $first=Start-Process -FilePath $setup -ArgumentList ($setupArgs+('/LOG="'+$firstLog+'"')) -Wait -PassThru
    if($first.ExitCode -ne 0){Show-UpgradeDiagnostics $firstLog}
    Assert-Condition ($first.ExitCode -eq 0) ("First test install exit="+$first.ExitCode)
    $welcomeFile=Join-Path $install "browser-welcome.ini"
    $firstWelcome=Get-Content -LiteralPath $welcomeFile -Raw
    Assert-Condition ($firstWelcome -match '(?m)^Generation=\d{14}-\d+\s*$') "Missing Browser welcome generation after first install"
    $firstLogText=Get-Content -LiteralPath $firstLog -Raw
    # Installed payload may be logged. A Parameters entry would mean execution.
    Assert-Condition ($firstLogText -notmatch '(?im)^.*Parameters:.*ArSonMixVBCableInstall\.ps1') "Silent Inno setup executed the driver helper"
    Write-Host 'INNO_VBCABLE_SILENT_SKIP_PASS'
    $installedExe=Join-Path $install "ArSonMix.exe"
    Assert-Condition (Test-Path -LiteralPath $installedExe -PathType Leaf) "Installed fixture missing"
    foreach($item in @("gh.exe","verifier.json","LICENSE.txt","THIRD-PARTY-LICENSES.txt")){
        $staged=Join-Path (Join-Path $stage "UpdateVerifier") $item
        $actual=Join-Path (Join-Path $install "UpdateVerifier") $item
        Assert-Condition ((Get-FileHash -LiteralPath $staged).Hash -ceq (Get-FileHash -LiteralPath $actual).Hash) "Installed verifier payload differs: $item"
    }
    # No top-level loose legal documents should be installed. The real FAT
    # separately scans the actual JUCE PE for the seven full embedded texts.
    foreach($name in @("LICENSE","LICENSE-NOTICE.txt",
        "LICENSE-SIGNALSMITH-STRETCH.txt","LICENSE-SIGNALSMITH-LINEAR.txt",
        "OFL-LICENSE-Inter.txt","THIRD_PARTY_8D_SONKU_HRTF.md")){
        Assert-Condition (-not (Test-Path -LiteralPath (Join-Path $install $name))) "Installer left redundant legal file: $name"
    }
    $fixtureHash=(Get-FileHash -LiteralPath (Join-Path $stage "verified-gui.exe") -Algorithm SHA256).Hash
    Assert-Condition ((Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash -eq $fixtureHash) "First install changed test executable bytes"
    # Real Windows shell links: current-user Start Menu, exact retired names only.
    $programs=[Environment]::GetFolderPath([Environment+SpecialFolder]::Programs)
    $support=Join-Path $programs 'ArSonMix Support'
    $legacyLinks=@('Start ArSonMix with Recovery Profile','Archive ArSonMix Mixer Session',
        'Repair ArSonMix','Diagnose ArSonMix Startup','Install optional VB-CABLE (Administrator approval required)')
    $unrelatedLink=Join-Path $programs ("ArSonMix personal shortcut-"+[guid]::NewGuid().ToString("N")+".lnk")
    $shell=New-Object -ComObject WScript.Shell
    function Assert-CleanStartMenu {
        foreach($name in $legacyLinks){
            Assert-Condition (-not (Test-Path -LiteralPath (Join-Path $programs ($name+'.lnk')))) "Retired Start Menu link survived: $name"
        }
        $normal=$shell.CreateShortcut((Join-Path $programs 'ArSonMix.lnk'))
        Assert-Condition ((Test-Path -LiteralPath (Join-Path $programs 'ArSonMix.lnk')) -and $normal.TargetPath -ieq $installedExe -and [string]::IsNullOrEmpty($normal.Arguments)) 'Normal launcher missing or has recovery arguments'
        foreach($name in $legacyLinks[2..4]){
            Assert-Condition (Test-Path -LiteralPath (Join-Path $support ($name+'.lnk')) -PathType Leaf) "Support action missing: $name"
        }
        Assert-Condition (Test-Path -LiteralPath $unrelatedLink -PathType Leaf) 'Unrelated personal shortcut removed'
    }
    function New-LegacyStartMenuLinks {
        foreach($name in $legacyLinks){
            $link=$shell.CreateShortcut((Join-Path $programs ($name+'.lnk')))
            $link.TargetPath=$installedExe
            $link.Save()
        }
    }
    $personal=$shell.CreateShortcut($unrelatedLink)
    $personal.TargetPath=$installedExe
    $personal.Save()
    Assert-CleanStartMenu
    New-LegacyStartMenuLinks
    # Simulate an actual installed alpha.24 or earlier footprint.
    # Same-version in-place upgrade must remove only these known old files.
    $legacyLooseFiles=@("LICENSE","LICENSE-NOTICE.txt",
        "LICENSE-SIGNALSMITH-STRETCH.txt","LICENSE-SIGNALSMITH-LINEAR.txt",
        "OFL-LICENSE-Inter.txt","THIRD_PARTY_8D_SONKU_HRTF.md","README.md")
    foreach($name in $legacyLooseFiles){
        "legacy-installer-document" | Set-Content -LiteralPath (Join-Path $install $name)
    }
    $userFile=Join-Path $install "user-file.keep"
    "user-file-must-survive" | Set-Content -LiteralPath $userFile
    $fixtureProcess=Start-Process -FilePath $installedExe -ArgumentList @(('"' + $ready + '"'),('"' + $closed + '"')) -PassThru
    for($i=0;$i -lt 60 -and -not (Test-Path -LiteralPath $ready);$i++){
        $fixtureProcess.Refresh()
        if($fixtureProcess.HasExited){break}
        Start-Sleep -Milliseconds 200
    }
    Assert-Condition (Test-Path -LiteralPath $ready) "Fixture window did not start"
    $upgrade=Start-Process -FilePath $setup -ArgumentList ($setupArgs + @('/LOG="' + $log + '"')) -Wait -PassThru
    $fixtureProcess.Refresh()
    $exited=$fixtureProcess.HasExited
    $marker=Test-Path -LiteralPath $closed
    $markerText=if($marker){(Get-Content -LiteralPath $closed -Raw).Trim()}else{"MISSING"}
    $newHash=(Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash
    Write-Host "INNO_UPGRADE_DIAG exit=$($upgrade.ExitCode) exited=$exited marker=$markerText hashOk=$($newHash -eq $fixtureHash)"
    Show-UpgradeDiagnostics $log
    Assert-Condition ($upgrade.ExitCode -eq 0) "Silent Inno upgrade returned error"
    $nextWelcome=Get-Content -LiteralPath $welcomeFile -Raw
    Assert-Condition ($nextWelcome -match '(?m)^Generation=\d{14}-\d+\s*$' -and $nextWelcome -ne $firstWelcome) "Reinstall did not refresh Browser welcome generation"
    $acceptedSaves=@("WM_CLOSE_SAVED","RM_QUERY_SAVED","RM_ENDSESSION_SAVED","INSTALLER_HANDSHAKE_SAVED")
    Assert-Condition ($exited -and $marker -and ($acceptedSaves -contains $markerText)) "Inno did not request a saved, graceful Windows session close"
    Assert-Condition ($newHash -eq $fixtureHash) "Updated installed fixture hash mismatch"
    Assert-Condition ((Test-Path -LiteralPath $userFile) -and (Test-Path -LiteralPath $privateSentinel)) "Update removed user data"
    foreach($name in $legacyLooseFiles){
        Assert-Condition (-not (Test-Path -LiteralPath (Join-Path $install $name))) "Legacy legal file survived upgrade: $name"
    }
    Assert-CleanStartMenu
    Write-Host "INNO_START_MENU_MIGRATION_PASS: obsolete links gone, normal and grouped support links present, personal link retained"
    # Upgrade from a PRE-HANDSHAKE ArSonMix.exe, exactly the case the old
    # test omitted and which caused DeleteFile failed; code 5 in the field.
    # Its FormClosing marker proves an old GUI was asked to quit normally.
    Remove-Item -LiteralPath $ready,$closed -Force -ErrorAction SilentlyContinue
    $fixtureProcess=Start-Process -FilePath $installedExe -ArgumentList @(
        ('"' + $ready + '"'),('"' + $closed + '"'),"legacy") -PassThru
    for($i=0;$i -lt 75 -and -not (Test-Path -LiteralPath $ready);$i++){
        $fixtureProcess.Refresh()
        if($fixtureProcess.HasExited){break}
        Start-Sleep -Milliseconds 200
    }
    Assert-Condition (Test-Path -LiteralPath $ready) "Legacy pre-handshake fixture never became ready"
    Assert-Condition ((Get-Content -LiteralPath $ready -Raw).Trim() -eq "WINDOW_READY_LEGACY") "Legacy fixture did not receive mode argument"
    $legacy=Start-Process -FilePath $setup -ArgumentList ($setupArgs + @('/LOG="' + (Join-Path $work 'legacy-upgrade.log') + '"')) -Wait -PassThru
    $fixtureProcess.Refresh()
    $legacyMarker=if(Test-Path -LiteralPath $closed){(Get-Content -LiteralPath $closed -Raw).Trim()}else{"MISSING"}
    Write-Host "INNO_LEGACY_DIAG exit=$($legacy.ExitCode) exited=$($fixtureProcess.HasExited) marker=$legacyMarker"
    Assert-Condition ($legacy.ExitCode -eq 0 -and $fixtureProcess.HasExited) "Legacy running GUI did not close before EXE replacement"
    Assert-Condition ($legacyMarker -eq "WM_CLOSE_SAVED") "Legacy GUI did not receive WM_CLOSE and save"
    Assert-Condition ((Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash -eq $fixtureHash) "Legacy upgrade changed verified EXE hash"
    Assert-Condition ((Test-Path -LiteralPath $userFile) -and (Test-Path -LiteralPath $privateSentinel)) "Legacy upgrade damaged Studio/user files"
    Write-Host "INNO_LEGACY_NO_HANDSHAKE_UPGRADE_PASS: exact exe process requested WM_CLOSE before replacement"
    $fixtureProcess.Dispose();$fixtureProcess=$null

    # Automatic update MUST NOT close even a healthy existing mixer.
    # Legacy and native-style active processes both fail before [Files].
    Remove-Item -LiteralPath $ready,$closed -Force -ErrorAction SilentlyContinue
    $fixtureProcess=Start-Process -FilePath $installedExe -ArgumentList @(
        ('"' + $ready + '"'),('"' + $closed + '"'),"legacy") -PassThru
    for($i=0;$i -lt 75 -and -not (Test-Path -LiteralPath $ready);$i++){
        $fixtureProcess.Refresh()
        if($fixtureProcess.HasExited){break}
        Start-Sleep -Milliseconds 200
    }
    Assert-Condition (Test-Path -LiteralPath $ready) "Auto-update active-session fixture not ready"
    New-LegacyStartMenuLinks
    $autoAttempt=Start-Process -FilePath $setup -ArgumentList ($setupArgs + @('/ARSONMIXAUTOUPDATE')) -Wait -PassThru
    $fixtureProcess.Refresh()
    Assert-Condition ($autoAttempt.ExitCode -ne 0 -and -not $fixtureProcess.HasExited) "Auto updater closed/overwrote an active mixer"
    Assert-Condition (-not (Test-Path -LiteralPath $closed)) "Auto updater unexpectedly sent WM_CLOSE"
    Assert-Condition ((Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash -eq $fixtureHash) "Auto updater modified a locked executable"
    Assert-Condition ((Test-Path -LiteralPath $userFile) -and (Test-Path -LiteralPath $privateSentinel)) "Auto updater damaged user data"
    foreach($name in $legacyLinks){Assert-Condition (Test-Path -LiteralPath (Join-Path $programs ($name+'.lnk'))) "Blocked update changed shortcuts: $name"}
    Write-Host "INNO_AUTO_UPDATE_LIVE_SESSION_PRESERVED_PASS: no WM_CLOSE, EXE untouched, Studio retained"
    # Close ONLY this test fixture through the pre-existing exact-path
    # graceful GUI helper. This is test teardown after proving that the
    # automatic mode itself NEVER requested WM_CLOSE.
    $helper=Join-Path $root "installer/ArSonMixUpdateShutdown.ps1"
    & "$env:WINDIR\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -File $helper -TargetPath $installedExe -WaitSeconds 10
    Assert-Condition ($LASTEXITCODE -eq 0 -and $fixtureProcess.WaitForExit(10000)) "Auto-update test fixture did not close normally"
    $fixtureProcess.Dispose();$fixtureProcess=$null
    # A stopped ArSonMix should be eligible for auto update without a
    # manual dialog, WM_CLOSE, replacement errors or stale-process bias.
    $autoSuccess=Start-Process -FilePath $setup -ArgumentList ($setupArgs + @('/ARSONMIXAUTOUPDATE')) -Wait -PassThru
    Assert-Condition ($autoSuccess.ExitCode -eq 0) "Automatic update rejected an exited ArSonMix installation"
    Assert-Condition ((Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash -eq $fixtureHash) "Auto-install changed expected product bytes"
    Assert-Condition ((Test-Path -LiteralPath $userFile) -and (Test-Path -LiteralPath $privateSentinel)) "Auto-install erased user data"
    Assert-CleanStartMenu
    Write-Host "INNO_AUTO_UPDATE_AFTER_NORMAL_EXIT_PASS: silent setup, correct EXE, user data intact"

    # Test-only synthetic corruption: byte-level repair of vendor-owned EXE.
    # Never run this on a user installation or private Studio content.
    [IO.File]::WriteAllBytes($installedExe,(New-Object byte[] 4096))
    Assert-Condition ((Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash -ne $fixtureHash) "Corrupt fixture unexpectedly matched original binary"
    $repair=Start-Process -FilePath $setup -ArgumentList ($setupArgs + @('/ARSONMIXAUTOUPDATE')) -Wait -PassThru
    Assert-Condition ($repair.ExitCode -eq 0) "Automatic same-version repair installer failed"
    Assert-Condition ((Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash -eq $fixtureHash) "Same-version repair did not restore verified EXE"
    Assert-Condition ((Test-Path -LiteralPath $userFile) -and (Test-Path -LiteralPath $privateSentinel)) "Same-version repair erased Studio or install-local user files"
    Write-Host "INNO_AUTO_REPAIR_CORRUPT_EXE_PASS: exact verified EXE restored, private Studio and user files retained"

    # Recovery when app EXE cannot start. This is a test-only isolated
    # installation. User program files must never be deliberately deleted.
    Remove-Item -LiteralPath $installedExe -Force
    Assert-Condition (-not (Test-Path -LiteralPath $installedExe)) "Could not remove synthetic EXE"
    $ordinary=Start-Process -FilePath $setup -ArgumentList ($setupArgs + @('/ARSONMIXAUTOUPDATE')) -Wait -PassThru
    Assert-Condition ($ordinary.ExitCode -ne 0) "Ordinary auto-update accepted a missing program EXE"
    Assert-Condition (-not (Test-Path -LiteralPath $installedExe)) "Normal auto-update restored EXE without explicit recovery"
    $repaired=Start-Process -FilePath $setup -ArgumentList ($setupArgs + @('/ARSONMIXAUTOUPDATE','/ARSONMIXRECOVERY')) -Wait -PassThru
    Assert-Condition ($repaired.ExitCode -eq 0) "Missing EXE recovery installer failed"
    Assert-Condition ((Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash -eq $fixtureHash) "Missing EXE recovery did not restore exact SHA"
    Assert-Condition ((Test-Path -LiteralPath $userFile) -and (Test-Path -LiteralPath $privateSentinel)) "Missing EXE recovery erased user data"
    Write-Host "INNO_MISSING_EXE_RECOVERY_PASS: exact EXE recovered, app and Studio retained"



    # Busy/hung GUI: it REFUSES WM_CLOSE and has no newer handshake.
    # Upgrade must fail before [Files], leave old EXE and Studio untouched.
    Remove-Item -LiteralPath $ready,$closed -Force -ErrorAction SilentlyContinue
    $fixtureProcess=Start-Process -FilePath $installedExe -ArgumentList @(
        ('"' + $ready + '"'),('"' + $closed + '"'),"blocked") -PassThru
    for($i=0;$i -lt 75 -and -not (Test-Path -LiteralPath $ready);$i++){
        $fixtureProcess.Refresh()
        if($fixtureProcess.HasExited){break}
        Start-Sleep -Milliseconds 200
    }
    Assert-Condition (Test-Path -LiteralPath $ready) "Unresponsive fixture never became ready"
    Assert-Condition ((Get-Content -LiteralPath $ready -Raw).Trim() -eq "WINDOW_READY_BLOCKED") "Unresponsive fixture did not receive block mode argument"
    $blocked=Start-Process -FilePath $setup -ArgumentList ($setupArgs + @('/LOG="' + (Join-Path $work 'blocked-upgrade.log') + '"')) -Wait -PassThru
    $fixtureProcess.Refresh()
    Write-Host "INNO_BLOCKED_DIAG exit=$($blocked.ExitCode) stillRunning=$(-not $fixtureProcess.HasExited)"
    Show-UpgradeDiagnostics (Join-Path $work 'blocked-upgrade.log')
    Assert-Condition ($blocked.ExitCode -ne 0 -and -not $fixtureProcess.HasExited) "Installer improperly replaced a live GUI that refused to close"
    Assert-Condition ((Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash -eq $fixtureHash) "Blocked upgrade unexpectedly modified installed EXE"
    Assert-Condition ((Test-Path -LiteralPath $userFile) -and (Test-Path -LiteralPath $privateSentinel)) "Blocked upgrade removed personal files"
    Assert-Condition (-not (Test-Path -LiteralPath $closed)) "Blocked fixture unexpectedly wrote a saved-close marker"
    Write-Host "INNO_BLOCKED_FAIL_CLOSED_PASS: live process stays running, no overwrite, Studio intact"
    # Directly exercise the exact production force primitive against a test
    # fixture only. The earlier silent run proves it is NOT called silently.
    # Interactive consent itself remains a manual UI acceptance case.
    $forceSource=[regex]::Match((Get-Content -LiteralPath $helper -Raw),"(?ms)^    Add-Type -TypeDefinition @'\r?\n(.*?)\r?\n'@")
    Assert-Condition ($forceSource.Success) 'Could not find production exact-image close implementation'
    Add-Type -TypeDefinition $forceSource.Groups[1].Value -ErrorAction Stop
    $created=$fixtureProcess.StartTime.ToUniversalTime().ToFileTimeUtc()
    $otherPath=Join-Path $work 'other\ArSonMix.exe'
    Assert-Condition (-not [ArSonMixInstallerWindowShutdown]::ForceOriginal($fixtureProcess.Id,$created,$otherPath)) 'Different image path should never be terminated'
    Assert-Condition (-not [ArSonMixInstallerWindowShutdown]::ForceOriginal($fixtureProcess.Id,($created-1),$installedExe)) 'Different creation time should never be terminated'
    Assert-Condition (-not $fixtureProcess.HasExited) 'Wrong target identity stopped the fixture'
    Assert-Condition ([ArSonMixInstallerWindowShutdown]::ForceOriginal($fixtureProcess.Id,$created,$installedExe)) 'Exact hung fixture could not be closed'
    Assert-Condition ($fixtureProcess.WaitForExit(5000)) 'Exact hung fixture did not exit'
    Write-Host 'INNO_FORCE_EXACT_IMAGE_PRIMITIVE_PASS: wrong identity refused, verified synthetic hung mixer exited'

    $fixtureProcess.Dispose();$fixtureProcess=$null

    # A scanner-like lock remains after the old mixer is gone. Observe the
    # exact preflight entering its retry loop, then release the real handle.
    $transientLog=Join-Path $work 'transient-exe-lock.log'
    $fileLock=[IO.File]::Open($installedExe,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    $retrySetup=$null
    try {
        $retrySetup=Start-Process -FilePath $setup -ArgumentList ($setupArgs + @('/LOG="' + $transientLog + '"')) -PassThru
        $waiting=$false
        $watch=[Diagnostics.Stopwatch]::StartNew()
        do {
            if(Test-Path -LiteralPath $transientLog){
                $logStream=[IO.File]::Open($transientLog,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::ReadWrite)
                try {
                    $logReader=[IO.StreamReader]::new($logStream)
                    try { $waiting=$logReader.ReadToEnd().Contains('Waiting for ArSonMix.exe to be replaceable') }
                    finally { $logReader.Dispose() }
                } finally { $logStream.Dispose() }
            }
            if($waiting -or $retrySetup.HasExited){break}
            Start-Sleep -Milliseconds 75
        } while($watch.Elapsed.TotalSeconds -lt 30)
    } finally { $fileLock.Dispose() }
    Assert-Condition ($retrySetup.WaitForExit(30000)) 'Transient lock setup hung'
    Assert-Condition ($waiting -and $retrySetup.ExitCode -eq 0) 'Installer did not wait for and recover from transient EXE lock'
    Assert-Condition ((Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash -eq $fixtureHash) 'Transient retry changed the expected fixture bytes'
    Assert-Condition ((Test-Path -LiteralPath $userFile) -and (Test-Path -LiteralPath $privateSentinel)) 'Transient retry removed personal files'
    $retrySetup.Dispose()
    Write-Host 'INNO_TRANSIENT_EXE_LOCK_RETRY_PASS: one setup resumed after lock cleared, Studio intact'

    # Independent second version: actual Inno upgrade then downgrade, with
    # the old setup file held read-only for the entire transaction. Test-only
    # rotated verifier receipt represents replacement; no production trust
    # is inferred from these unsigned WinForms fixtures.
    $nextOut=Join-Path $work 'next-setup'
    New-Item -ItemType Directory -Force -Path $nextOut|Out-Null
    $nextSource=Join-Path $work 'next-fixture.cs'
    $source=Get-Content -LiteralPath (Join-Path $root 'tests/fixtures/installer_graceful_close.cs') -Raw
    $source=$source.Replace('ArSonMix Upgrade Graceful-Close FAT Fixture','ArSonMix Second Version FAT Fixture')
    [IO.File]::WriteAllText($nextSource,$source)
    & $csc "/nologo" "/target:winexe" "/reference:System.Windows.Forms.dll" "/out:$(Join-Path $stage 'verified-gui.exe')" $nextSource
    Assert-Condition ($LASTEXITCODE -eq 0) "Second version fixture failed to compile"
    $nextHash=(Get-FileHash -LiteralPath (Join-Path $stage 'verified-gui.exe') -Algorithm SHA256).Hash
    Assert-Condition ($nextHash -cne $fixtureHash) "Two fixtures unexpectedly have identical executable hashes"
    $verifierReceipt=Join-Path $stage 'UpdateVerifier\verifier.json'
    $oldReceiptHash=(Get-FileHash -LiteralPath $verifierReceipt -Algorithm SHA256).Hash
    '{"testOnly":"rotated verifier receipt"}'|Set-Content -LiteralPath $verifierReceipt
    '{"sourceCommit":"TEST_FIXTURE_SECOND_VERSION","fatStatus":"NOT_A_PRODUCT"}'|Set-Content -LiteralPath (Join-Path $stage 'BUILD_PROVENANCE.json')
    & $iscc "/Qp" "/DSourceRoot=$stage" "/DOutputRoot=$nextOut" "/DSourceAppVersion=0.5.1" "/DVBCableSha256=$('0'*64)" (Join-Path $root "installer/ArSonMix.iss")
    Assert-Condition ($LASTEXITCODE -eq 0) "Cannot compile distinct second Inno fixture"
    $nextSetup=Join-Path $nextOut 'ArSonMix-Windows-x64-Setup-Preview.exe'
    $oldSetupLease=[IO.File]::Open($setup,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try {
        $nextInstall=Start-Process -FilePath $nextSetup -ArgumentList ($setupArgs+@('/ARSONMIXAUTOUPDATE')) -Wait -PassThru
        Assert-Condition ($nextInstall.ExitCode -eq 0) "Second fixture installation failed"
        Assert-Condition ((Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash -ceq $nextHash) "Second version not installed"
        Assert-Condition ((Get-FileHash -LiteralPath (Join-Path $install 'UpdateVerifier\verifier.json') -Algorithm SHA256).Hash -cne $oldReceiptHash) "Verifier receipt was not rotated"
        $rollback=Start-Process -FilePath $setup -ArgumentList ($setupArgs+@('/ARSONMIXAUTOUPDATE')) -Wait -PassThru
        Assert-Condition ($rollback.ExitCode -eq 0) "Previous fixture installer rejected rollback"
        Assert-Condition ((Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash -ceq $fixtureHash) "Rollback failed to restore old EXE bytes"
        Assert-Condition ((Get-FileHash -LiteralPath (Join-Path $install 'UpdateVerifier\verifier.json') -Algorithm SHA256).Hash -ceq $oldReceiptHash) "Rollback failed to restore old verifier receipt"
        Assert-Condition ((Get-Content -LiteralPath $userFile -Raw).Trim() -ceq 'user-file-must-survive') "Rollback changed private local file"
        Assert-Condition ((Get-Content -LiteralPath $privateSentinel -Raw).Trim() -ceq 'private-user-data') "Rollback changed Studio sentinel"
        Write-Host 'INNO_DISTINCT_VERSION_ROLLBACK_PASS: two different EXEs and verifier receipts, old setup lease, private data retained'
    } finally {$oldSetupLease.Dispose()}

    $uninstaller=Join-Path $install "unins000.exe"
    Assert-Condition (Test-Path -LiteralPath $uninstaller) "Uninstaller missing"
    $uninstall=Start-Process -FilePath $uninstaller -ArgumentList @("/VERYSILENT","/SUPPRESSMSGBOXES","/NORESTART") -Wait -PassThru
    Assert-Condition ($uninstall.ExitCode -eq 0) "Uninstall failed"
    Assert-Condition (Test-Path -LiteralPath $privateSentinel) "Uninstall erased Studio"
    Assert-Condition (Test-Path -LiteralPath $unrelatedLink) "Uninstall removed personal shortcut"
    Assert-Condition (-not (Test-Path -LiteralPath (Join-Path $programs 'ArSonMix.lnk'))) "Uninstall left normal launcher"
    foreach($name in $legacyLinks[2..4]){Assert-Condition (-not (Test-Path -LiteralPath (Join-Path $support ($name+'.lnk')))) "Uninstall left support shortcut: $name"}
    Write-Host "INNO_GRACEFUL_SMOKE_PASS: handshake + legacy GUI close, hung GUI fail-closed, same-path SHA, Studio retention, uninstall"
} finally {
    # Test-only cleanup; never used by production Inno Setup.
    if($null -ne $fixtureProcess){
        try{
            $fixtureProcess.Refresh()
            if(-not $fixtureProcess.HasExited){Stop-Process -Id $fixtureProcess.Id -Force -ErrorAction SilentlyContinue}
        }catch{}
        $fixtureProcess.Dispose()
    }
    if($unrelatedLink -and (Test-Path -LiteralPath $unrelatedLink)){Remove-Item -LiteralPath $unrelatedLink -Force}
    if(Test-Path -LiteralPath $privateSentinel){Remove-Item -LiteralPath $privateSentinel -Force}
    if(Test-Path -LiteralPath $work){Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue}
}
