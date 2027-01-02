import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';

const read = path => readFileSync(path, 'utf8');
const iss = read('installer/ArSonMix.iss');
const legacyShutdown = read('installer/ArSonMixUpdateShutdown.ps1');
const ps = read('scripts/build_verify_windows_installer.ps1');
const isolatedSmoke = read('scripts/test_inno_graceful_update_windows.ps1');
const fixture = read('tests/fixtures/installer_graceful_close.cs');
const ci = read('.github/workflows/p1-windows.yml');

test('per-user Inno Setup upgrades the same app and retains private Studio data', () => {
  for (const item of [
    'AppId=ArSonMix.LiveStudio', 'PrivilegesRequired=lowest',
    'AppVersion={#SourceAppVersion}', 'AppVerName=ArSonMix {#SourceAppVersion}',
    'DefaultDirName={localappdata}', 'UsePreviousAppDir=yes',
    'ArchitecturesAllowed=x64compatible',
    'DisableWelcomePage=yes', 'DisableDirPage=yes',
    'DisableReadyPage=yes', 'DisableFinishedPage=no',
    'SetupMutex=ArSonMix.PerUserInstaller.SingleInstance',
    'Preview', 'verified-gui.exe', 'BUILD_PROVENANCE.json',
    'THIRD_PARTY_8D_SONKU_HRTF.md'
  ]) assert.ok(iss.includes(item), item);

  // x64 payload compatibility is real; product-specific OS build gating is not.
  assert.doesNotMatch(iss, /^\s*MinVersion\s*=/im);
  assert.doesNotMatch(read('installer/ArSonMixWebView2Prerequisite.ps1'), /CurrentBuildNumber|Is64BitOperatingSystem/);
  assert.match(read('installer/ArSonMixStartupDiagnostics.ps1'), /if \(\$SafeWebViewProfile -and \$exe -and \$requiresWebView\)/);
  assert.doesNotMatch(iss, /^\[UninstallDelete\]/m);
  assert.doesNotMatch(iss, /^Source:.*portable_mode\.txt/m);
  assert.doesNotMatch(iss, /taskkill|Stop-Process|TerminateProcess|CloseApplications=force/i);
  assert.match(iss, /Name: "\{autoprograms\}\\ArSonMix"/);
  assert.match(iss, /FactoryFX\\\*.*skipifsourcedoesntexist/);
  assert.match(ps, /verify_embedded_legal\.py --binary \$installedExe/);
  assert.match(ps, /Installer left a redundant top-level legal document/);
  assert.match(iss, /Source: "\.\.\\docs\\THIRD_PARTY_8D_SONKU_HRTF\.md"; Flags: dontcopy/);
});


test('installer retires only allowlisted legacy paths and keeps recovery out of the normal launcher', () => {
  const section = name => iss.replace(/\r\n/g,'\n').split('['+name+']\n')[1].split(/^\[/m)[0];
  const legacy = [
    'Start ArSonMix with Recovery Profile', 'Archive ArSonMix Mixer Session',
    'Repair ArSonMix', 'Diagnose ArSonMix Startup',
    'Install optional VB-CABLE (Administrator approval required)'
  ];
  const docs = ['LICENSE','LICENSE-NOTICE.txt','LICENSE-SIGNALSMITH-STRETCH.txt',
    'LICENSE-SIGNALSMITH-LINEAR.txt','OFL-LICENSE-Inter.txt',
    'THIRD_PARTY_8D_SONKU_HRTF.md','README.md'];
  const expected = [
    ...docs.map(n => 'Type: files; Name: "{app}\\'+n+'"'),
    'Type: files; Name: "{app}\\FactoryFX\\ArSonEQ\\ArSonEQ.vst3\\Contents\\x86_64-win\\ArSonEQ.vst3"',
    'Type: files; Name: "{app}\\FactoryFX\\ArSonEQ\\ArSonEQ.vst3\\Contents\\Resources\\moduleinfo.json"',
    'Type: files; Name: "{app}\\FactoryFX\\licenses\\arson-eq.txt"',
    ...legacy.map(n => 'Type: files; Name: "{autoprograms}\\'+n+'.lnk"')
  ];
  const deleteSection = section('InstallDelete');
  const standardOnly = deleteSection.match(/^#ifdef StandardCefProduct\n[\s\S]*?^#endif\s*$/m);
  assert.ok(standardOnly, 'standard CEF profile explicitly retires only obsolete installer-owned optional filter data');
  const standardPaths = [
    'Type: files; Name: "{app}\\BrowserRuntime\\AD-FILTER-NOTICES.txt"',
    'Type: files; Name: "{app}\\BrowserRuntime\\AD-FILTER-SOURCES.zip"'
  ];
  assert.deepEqual(standardOnly[0].split(/\r?\n/).filter(l=>l.startsWith('Type:')), standardPaths);
  assert.deepEqual(deleteSection.replace(standardOnly[0],'').split(/\r?\n/).filter(l=>l.startsWith('Type:')),expected);
  assert.deepEqual(deleteSection.split(/\r?\n/).filter(l=>l.startsWith('Type:')),[...standardPaths,...expected]);
  const icons = section('Icons').split(/\r?\n/).filter(l=>l.startsWith('Name:'));
  assert.deepEqual(icons.map(l=>l.split(';')[0]),[
    'Name: "{autoprograms}\\ArSonMix"',
    ...legacy.slice(2).map(n=>'Name: "{autoprograms}\\ArSonMix Support\\'+n+'"')
  ]);
  assert.doesNotMatch(icons.join('\n'),/--archive-mixer-session|--safe-webview-profile/);
  const main = read('src/Main.cpp'), helper = read('installer/ArSonMixStartupDiagnostics.ps1');
  assert.doesNotMatch(main+helper,/Start ArSonMix with Recovery Profile/);
  assert.match(helper,/Start-Process -FilePath \$exe -ArgumentList '--safe-webview-profile'/);
  assert.match(isolatedSmoke,/INNO_START_MENU_MIGRATION_PASS/);
});

test('interactive Setup checks for VB-CABLE automatically without checkboxes or waiting on UAC', () => {
  const m = JSON.parse(read('config/vbcable-official-package.json'));
  const pack = read('scripts/prepare_vbcable_package.ps1');
  const bootstrap = read('installer/ArSonMixVBCableInstall.ps1');
  const notice = read('installer/VB-CABLE-NOTICE.txt');
  assert.equal(m.filename, 'VBCABLE_Driver_Pack45.zip');
  assert.match(m.url, /^https:\/\/download\.vb-audio\.com\/Download_CABLE\//);
  assert.match(m.sha256, /^[a-f0-9]{64}$/);
  assert.match(m.proof, /actions\/runs\/43079930924/);
  assert.match(iss, /^PrivilegesRequired=lowest$/m);
  assert.doesNotMatch(iss, /^\[Tasks\]$/m);
  assert.match(iss, /VBCABLE_Driver_Pack45\.zip/);
  const run = iss.slice(iss.indexOf('[Run]'), iss.indexOf('[Code]'));
  const entries = run.split(/\r?\n/).filter(line => line.startsWith('Filename:'));
  assert.equal(entries.length, 3);
  assert.match(entries[0], /ArSonMixWebView2Prerequisite\.ps1/);
  assert.match(entries[0], /Flags: runasoriginaluser skipifsilent waituntilterminated runhidden/);
  assert.match(entries[1], /ArSonMixVBCableInstall\.ps1/);
  assert.match(entries[1], /Flags: skipifsilent nowait runasoriginaluser runhidden; Check: IsInteractiveUserSetup$/);
  assert.doesNotMatch(entries[1], /waituntilterminated|runascurrentuser/);
  assert.match(entries[2], /^Filename: "\{app\}\\ArSonMix\.exe"/);
  assert.match(entries[2], /Flags: nowait runasoriginaluser skipifsilent; Check: IsInteractiveUserSetup$/);
  assert.doesNotMatch(run, /\b(postinstall|showcheckbox|unchecked)\b|Set up VB-CABLE if missing/i);
  assert.match(iss, /function IsInteractiveUserSetup: Boolean;\s*begin\s*Result := not WizardSilent and not IsArSonMixAutoUpdate and not IsArSonMixRecovery;/);
  const gateExisting=bootstrap.indexOf('if($all.Count -gt 0)');
  const vendorLaunch=bootstrap.indexOf('-Verb RunAs');
  assert.ok(gateExisting>0&&vendorLaunch>gateExisting, 'inspect device state before requesting elevation');
  assert.match(bootstrap.slice(gateExisting,vendorLaunch), /ALREADY_PRESENT[^\n]*\s+exit 0/);
  assert.match(bootstrap, /PENDING_REBOOT[^\n]*\s+exit 0/);
  assert.match(bootstrap, /\[IO\.FileShare\]::None/);
  assert.ok(bootstrap.indexOf('[IO.FileShare]::None') < bootstrap.indexOf('$hadPreviousStatus='));
  assert.match(bootstrap, /finally \{\s*\$lease\.Dispose\(\)/);
  assert.match(iss, /Install optional VB-CABLE \(Administrator approval required\)/);
  assert.match(iss, /-File ""\{app\}\\ThirdParty\\VB-Audio\\ArSonMixVBCableInstall\.ps1""/);
  assert.doesNotMatch(entries[0], /;\s*(Check|Tasks):/i);
  assert.match(iss, /^RestartIfNeededByRun=no$/m);
  assert.doesNotMatch(iss + bootstrap, /VBCableRestart|RestartMarker|CanLaunchMixer|function NeedRestart/);
  assert.match(iss, /-ExpectedSha256 ""\{#VBCableSha256\}""/);
  assert.match(ps, /prepare_vbcable_package\.ps1/);
  assert.match(ps, /DVBCableSha256=/);
  assert.match(pack, /Get-FileHash[\s\S]*?-cne \$m\.sha256/);
  assert.match(pack, /OFFICIAL_VBCABLE_BUNDLE_VERIFIED/);
  assert.match(bootstrap, /Get-AuthenticodeSignature/);
  assert.match(bootstrap, /\$sig\.Status -ne "Valid"/);
  // Official 2024 Pack45 signs as "BUREL VINCENT Entrepreneur individuel",
  // while older VB-Audio signatures used "Vincent Burel". Both must be
  // recognized, but an unsigned or invalid executable is NEVER accepted.
  assert.match(bootstrap, /Vincent\\s\+Burel/);
  assert.match(bootstrap, /Burel\\s\+Vincent/);
  assert.match(bootstrap, /Get-PnpDevice -PresentOnly/);
  assert.match(bootstrap, /Get-PnpDevice -ErrorAction Stop/);
  assert.match(bootstrap, /Get-CimInstance Win32_OperatingSystem/);
  assert.match(bootstrap, /previousState -eq 'PENDING_REBOOT'/);
  assert.match(bootstrap, /previous\.PSObject\.Properties\['bootUtc'\]/);
  assert.match(bootstrap, /PENDING_REBOOT.*Restart Windows|Record "PENDING_REBOOT"/);
  assert.match(bootstrap, /Record "REPAIR_REQUIRED"/);
  // Interrupted vendor/UAC attempts must not be treated as fresh installs;
  // rerunning the vendor GUI can switch into destructive REMOVE mode.
  assert.match(bootstrap, /previousState -notin/);
  assert.match(bootstrap, /\$driverAttemptUncertain\)\{/);
  assert.match(bootstrap, /\$vendorHandoffAttempted=\$true/);
  assert.match(bootstrap, /if\(\$vendorHandoffAttempted\)/);
  assert.match(bootstrap, /Vendor handoff\/install result uncertain/);
  assert.ok(bootstrap.indexOf('Record "AWAITING_UAC"') <
            bootstrap.indexOf('$vendorHandoffAttempted=$true') &&
            bootstrap.indexOf('$vendorHandoffAttempted=$true') <
            bootstrap.indexOf('Start-Process -FilePath $setups[0].FullName'),
            'vendor handoff must become fail-closed before invoking ShellExecute');
  assert.match(isolatedSmoke, /interrupted-uac-missing/);
  assert.match(isolatedSmoke, /interrupted-uac-present/);
  assert.match(isolatedSmoke, /corrupt-status-but-healthy/);
  assert.match(isolatedSmoke, /cable-vendor-handoff/);
  assert.match(isolatedSmoke, /ArSonMixTestVendorHandoffCount -eq 1/);
  assert.match(bootstrap, /if\(\$all.Count -gt 0\)\{[\s\S]*?\$present \| Where-Object[\s\S]*?Record "ALREADY_PRESENT"[\s\S]*?exit 0/);
  assert.ok(bootstrap.indexOf("previousState -eq 'PENDING_REBOOT'") <
            bootstrap.indexOf('Start-Process -FilePath $setups[0].FullName'),
            'pending reboot must be checked before launching a setup that can remove installed cable');
  assert.match(bootstrap, /-Verb RunAs/);
  assert.match(bootstrap, /WaitForExit\(180000\)/);
  assert.match(bootstrap, /\$vendorStillRunning/);
  assert.doesNotMatch(bootstrap, /-Verb RunAs -Wait/);
  assert.match(bootstrap, /PENDING_REBOOT/);
  assert.doesNotMatch(bootstrap + iss, /certutil\s+-addstore|Add-TrustedPublisher\s*\(|SetDefaultEndpoint\s*\(|pnputil\s+\/delete-driver|Uninstall-PnpDevice\s|LocalMachine\\TrustedPublisher/i);
  assert.match(notice, /donationware/i);
  assert.match(notice, /professional/i);
  assert.match(notice, /www\.vb-cable\.com/);
  assert.match(notice, /A\+B and C\+D/);
  assert.match(iss, /Flags: runasoriginaluser skipifsilent waituntilterminated/);
});

test('Setup verifies the installed optional driver bytes on fresh install and upgrade', () => {
  const payload = ps.slice(ps.indexOf('function Assert-InstalledVBCablePayload'), ps.indexOf('function Test-InstalledFactoryFxScanner'));
  assert.match(payload, /ThirdParty\/VB-Audio/);
  assert.match(payload, /Get-FileHash[\s\S]*?-cne \$vendor\.sha256/);
  assert.match(payload, /VB-CABLE-NOTICE\.txt/);
  assert.match(payload, /ArSonMixVBCableInstall\.ps1/);
  assert.match(ps, /Assert-InstalledVBCablePayload "fresh-install"/);
  assert.match(ps, /Assert-InstalledVBCablePayload "in-place-upgrade"/);
  assert.match(ps, /vbCableArchiveSha256=\$vendor\.sha256/);
  assert.doesNotMatch(payload, /Start-Process|RunAs/);
  const landing=read('site/index.html');
  assert.match(landing, /Start Menu → ArSonMix Support → Install optional VB-CABLE/);
  assert.match(landing, /Portable does not include or install the driver/);
});

test('WebView2 GUI prerequisite runs only on interactive setup from Microsoft-signed bootstrapper', () => {
  const helper=read('installer/ArSonMixWebView2Prerequisite.ps1');
  assert.match(iss, /Source: "ArSonMixWebView2Prerequisite\.ps1"; DestDir: "\{app\}"/);
  assert.match(helper, /ARSONMIX_WEBVIEW2_PREREQUISITE_POLICY_PASS/);
  assert.match(helper, /go\.microsoft\.com\/fwlink\/p\/\?LinkId=2124703/);
  assert.match(helper, /Get-AuthenticodeSignature/);
  assert.match(helper, /Microsoft-Signer/);
  assert.match(helper, /Microsoft-Uri \$response\.ResponseUri/);
  assert.match(helper, /-ArgumentList @\('\/silent','\/install'\)/);
  assert.match(helper, /WaitForExit\(120000\)/);
  assert.match(helper, /\$bootstrapperStillRunning/);
  assert.doesNotMatch(helper, /-ArgumentList @\('\/silent','\/install'\) -Wait/);
  assert.match(helper, /ARSONMIX_WEBVIEW2_ALREADY_PRESENT/);
  assert.match(helper, /ARSONMIX_WEBVIEW2_INSTALLED/);
  assert.match(helper, /NEEDS_ATTENTION/);
  assert.ok(helper.indexOf('if($installed)') < helper.indexOf('$request.GetResponse()'));
  assert.ok(helper.indexOf('Get-AuthenticodeSignature') < helper.indexOf('Start-Process -FilePath $file'));
  assert.doesNotMatch(helper, /vcredist|vc_redist|TrustedPublisher|SetDefaultEndpoint|--safe-webview-profile/i);
  assert.match(read('scripts/test_inno_graceful_update_windows.ps1'), /ARSONMIX_WEBVIEW2_PREREQUISITE_POLICY_PASS/);
});

test('Start Menu diagnostics distinguish host loader, vendor VST3, WebView2 and unsupported OS without mutation', () => {
  const helper=read('installer/ArSonMixStartupDiagnostics.ps1');
  assert.match(iss, /Diagnose ArSonMix Startup/);
  assert.match(helper, /ARSONMIX_STARTUP_DIAGNOSTIC_POLICY_PASS/);
  for (const cls of [
    'UNSUPPORTED_WINDOWS', 'HOST_EXE_MISSING', 'VC_RUNTIME_RELATED_ERROR',
    'THIRD_PARTY_PLUGIN_CRASH_SUSPECTED', 'EARLY_DLL_LOADER_FAILURE_SUSPECTED',
    'WEBVIEW2_OR_PROFILE_STARTUP_FAILURE', 'WEBVIEW2_RUNTIME_NOT_VERIFIED',
    'WINDOWS_APP_FAILURE_NEEDS_FAULT_MODULE', 'NO_FATAL_STARTUP_CAUSE_IDENTIFIED'
  ]) assert.ok(helper.includes(cls), cls);
  assert.match(helper, /Faulting module name: VCRUNTIME140_1\.dll/);
  assert.match(helper, /0xc0000135/);
  assert.match(helper, /msedgewebview2\.exe/);
  assert.match(helper, /-MaxEvents 1200/);
  assert.match(helper, /STARTUP_DIAGNOSIS:/);
  assert.match(helper, /RECOMMENDED_ACTION:/);
  assert.match(helper, /No diagnostics are uploaded/);
  assert.match(helper, /if \(\$PolicySelfTest\)/);
  assert.match(isolatedSmoke, /ARSONMIX_STARTUP_DIAGNOSTIC_POLICY_PASS/);
  assert.doesNotMatch(helper, /Invoke-WebRequest|Invoke-RestMethod|Start-BitsTransfer|Remove-Item|Stop-Process|taskkill|SetDefaultEndpoint|certutil/i);
});

test('single installer preflight requests graceful shutdown; Restart Manager cannot force old mixer', () => {
  assert.match(iss, /^CloseApplications=no$/m);
  assert.doesNotMatch(iss, /^CloseApplicationsFilter=/m);
  assert.match(iss, /^RestartApplications=no$/m);
  // Never prevent upgrades while the mixer is open: no AppMutex.
  assert.doesNotMatch(iss, /^AppMutex=/m);
  assert.match(iss, /Source: "\{#SourceRoot\}\\verified-gui\.exe"; DestDir: "\{app\}"; DestName: "ArSonMix\.exe"/);
});

test('interactive Setup launches the mixer once without a Finish-page checkbox', () => {
  assert.equal((iss.match(/^\[Run\]$/gm) ?? []).length, 1);
  assert.equal((iss.match(/^Filename: "\{app\}\\ArSonMix\.exe"/gm) ?? []).length, 1);
  const runLine = iss.split('\n').find(s => s.startsWith('Filename: "{app}\\ArSonMix.exe"'));
  assert.ok(runLine, '[Run] must invoke the installed mixer');
  for (const flag of ['nowait', 'runasoriginaluser', 'skipifsilent']) {
    assert.ok(runLine.includes(flag), flag);
  }
  assert.doesNotMatch(runLine, /\bunchecked\b|\brunhidden\b|\bpostinstall\b/);
  // Interactive setup launches automatically after installing the app.
  // Silent enterprise/CI installs: never open an audio device in Session 0.
  assert.match(iss, /^DisableFinishedPage=no$/m);
  assert.match(iss, /^RestartApplications=no$/m);
});

test('Windows FAT actually repeats the installer while a graceful WM_CLOSE test mixer is running', () => {
  for (const item of [
    'manifest.sourceCommit', 'manifest.exeSha256', 'manifest.fatStatus',
    '/DSourceAppVersion=$appVersion', 'project\\(ARMixConsole VERSION',
    'assets/icon/arsonmix-app.ico', 'FactoryFX',
    'Start-Process -FilePath $setup', 'Start-Process -FilePath $installedExe',
    'installer_graceful_close.cs', 'WM_CLOSE_SAVED', 'WINDOW_READY',
    '/NOCLOSEAPPLICATIONS',
    'INNO_GRACEFUL_UPDATE_PASS', 'Test-Path -LiteralPath $installSentinel',
    'Test-Path -LiteralPath $sentinel', 'INSTALLER_PROVENANCE.json',
    'OWNER_FIELD_AUDIO_LISTENING_REPORTED'
  ]) assert.ok((ps + fixture).includes(item), item);
  assert.equal((ps.match(/Start-Process -FilePath \$setup/g) ?? []).length, 2);
  assert.match(fixture, /FormClosing/);
  assert.match(fixture, /WM_QUERYENDSESSION/);
  assert.match(fixture, /WM_ENDSESSION/);
  assert.match(ps, /RM_QUERY_SAVED/);
  assert.match(ps, /RM_ENDSESSION_SAVED/);
  assert.match(ps, /INSTALLER_HANDSHAKE_SAVED/);
  assert.match(iss, /PrepareToInstall/);
  assert.match(legacyShutdown, /EventWaitHandle\]::OpenExisting/);
  assert.match(legacyShutdown, /\$targets\[0\]\.SessionId -eq \$session/);
  const mixerPattern=legacyShutdown.match(/-imatch '([^']+)'/)?.[1];
  assert.ok(mixerPattern, 'installer handshake needs a mixer image filter');
  const mixerImage=new RegExp(mixerPattern,'i');
  assert.equal(mixerImage.test('ArSonMix'),true);
  assert.equal(mixerImage.test('ArSonMix-GUI10CH-P012-Windows-x64'),true);
  assert.equal(mixerImage.test('ArSonMix-Windows-x64-Setup-Preview'),false);
  assert.equal(mixerImage.test('ArSonMix-Windows-x64-Setup-Preview.tmp'),false);
  assert.match(iss, /CheckForMutexes/);
  assert.match(fixture, /ArSonMix\.InstallShutdown/);
  assert.match(fixture, /ArSonMix\.MixerRunning/);
  assert.match(fixture, /Application\.Run\(window\)/);
  // No fixture is packaged: only the verified native EXE ships.
  assert.doesNotMatch(iss, /installer_graceful_close|\.cs"/);
});

test('Legacy pre-handshake mixer process is shut down before Inno touches its EXE', () => {
  // Never close by name. Match the exact image and avoid a broadcast.
  assert.match(iss, /^Source: "ArSonMixUpdateShutdown\.ps1"; Flags: dontcopy$/m);
  assert.match(iss, /ExtractTemporaryFile\('ArSonMixUpdateShutdown\.ps1'\)/);
  assert.match(iss, /PrepareToInstall/);
  assert.match(iss, /OpenExclusiveFile/);
  assert.match(iss, /InstalledExeReplaceable\(Target\)/);
  assert.match(iss, /if ExitCode <> 0 then/);
  assert.match(legacyShutdown, /GetProcessesByName\('ArSonMix'\)/);
  assert.match(legacyShutdown, /QueryFullProcessImageName/);
  assert.match(legacyShutdown, /OrdinalIgnoreCase/);
  assert.match(legacyShutdown, /CloseMainWindow/);
  assert.match(legacyShutdown, /EnumWindows/);
  assert.match(legacyShutdown, /GetWindowThreadProcessId/);
  assert.match(legacyShutdown, /PostMessage/);
  assert.doesNotMatch(legacyShutdown + iss, /(?:^|\\n)\\s*(?:taskkill|Stop-Process|TerminateProcess|CloseApplications=force)\\b/im);
  assert.match(isolatedSmoke, /INNO_LEGACY_NO_HANDSHAKE_UPGRADE_PASS/);
  assert.match(isolatedSmoke, /INNO_BLOCKED_FAIL_CLOSED_PASS/);
  assert.match(fixture, /args\[2\] == "legacy"/);
  assert.match(fixture, /args\[2\] == "blocked"/);
  assert.doesNotMatch(iss, /DestName:\s*"ArSonMixUpdateShutdown\.ps1"/);
});

test('installer packaging is gated by the exact SHA FAT verifier', () => {
  const verify = ci.indexOf('      - name: Independently verify release ZIP and embedded GUI/engine before upload');
  const installer = ci.indexOf('      - name: Compile and validate per-user Windows RC installer from exact FAT PE');
  assert.ok(verify >= 0 && installer > verify);
  assert.match(ci, /ArSonMix-Windows-Installer-Preview/);
  assert.match(ci, /tests\/windows_installer_contract_test\.mjs/);
});


test('Smart Auto Updater uses an independent process and strict release gates', () => {
  const updater = read('installer/ArSonMixAutoUpdate.ps1');
  const native = read('src/Main.cpp');
  assert.match(iss, /^Source: "ArSonMixAutoUpdate\.ps1"; DestDir: "\{app\}"; Flags: ignoreversion$/m);
  assert.match(native, /getChildFile \("ArSonMixAutoUpdate\.ps1"\)/);
  assert.match(native, /juce::ChildProcess supervisor/);
  assert.match(native, /ARSONMIX_UPDATE_PROBE/);
  assert.match(native, /GUI_READY_NO_AUDIO/);
  // JUCE 8.0.15 Uuid::toString() is un-dashed; PS .NET Guid.ToString("D") is dashed.
  assert.match(native, /juce::Uuid \(probe\)\.toDashedString\(\) == probe/);
  assert.doesNotMatch(native, /juce::Uuid \(probe\)\.toString\(\) == probe/);
  assert.match(updater, /api\.github\.com\/repos\/masarray\/arsonmix\/releases\?per_page=100/);
  assert.match(updater, /Download-Release-Verified/);
  assert.match(updater, /INSTALLER_PROVENANCE\.json/);
  assert.match(updater, /SHA256SUMS\.txt/);
  assert.match(updater, /Get-FileHash -LiteralPath \$part -Algorithm SHA256/);
  assert.match(updater, /WaitForExit\(120000\)/);
  assert.match(native, /launchSmartUpdater \(true\)/);
  assert.match(native, /launchSmartUpdater \(false\)/);
  assert.match(updater, /\[switch\]\$ApplyStaged/);
  assert.match(updater, /exit 0 # Checker ends here/);
  assert.match(updater, /DEFER_NEW_SESSION/);
  assert.match(updater, /Local\\ArSonMix\.AutoUpdater\.v1/);
  assert.match(updater, /PREVIOUS_FAILURE_BLOCKED/);
  assert.match(updater, /ROLLED_BACK/);
  assert.match(updater, /Never terminate a hung GUI/);
  assert.match(updater, /ARSONMIX_UPDATER_POLICY_PASS/);
  assert.match(isolatedSmoke, /ARSONMIX_UPDATER_POLICY_PASS/);
  assert.doesNotMatch(updater, /\b(?:taskkill|Stop-Process|TerminateProcess)\b/);
  assert.doesNotMatch(updater, /ArSonMix\.InstallShutdown\.v1|SetEvent\(/);
});


test('automatic Inno update never closes a newly active mixer', () => {
  assert.match(iss, /function IsArSonMixAutoUpdate: Boolean;/);
  assert.match(iss, /CompareText\(ParamStr\(I\), '\/ARSONMIXAUTOUPDATE'\)/);
  assert.match(iss, /if IsArSonMixAutoUpdate then/);
  assert.match(iss, /-ProbeOnly/);
  assert.match(iss, /automatic update deferred/i);
  assert.match(legacyShutdown, /\[switch\]\$ProbeOnly/);
  assert.match(legacyShutdown, /if\(\$ProbeOnly\) \{/);
  assert.match(legacyShutdown, /if\(\$count -ne 0\)\{exit 21\}/);
  assert.match(read('installer/ArSonMixAutoUpdate.ps1'), /\/ARSONMIXAUTOUPDATE/);
  assert.match(isolatedSmoke, /INNO_AUTO_UPDATE_LIVE_SESSION_PRESERVED_PASS/);
});


test('auto updater cannot race a still-running installer or Windows shutdown', () => {
  const updater = read('installer/ArSonMixAutoUpdate.ps1');
  const native = read('src/Main.cpp');
  assert.match(updater, /PriorityClass\s*=\s*\n\s*\[Diagnostics\.ProcessPriorityClass\]::BelowNormal/);
  assert.match(updater, /Installer is still running after timeout; no relaunch or rollback/);
  assert.match(updater, /UPDATED_EXE_FAILED_TO_START/);
  assert.match(native, /GetSystemMetrics \(SM_SHUTTINGDOWN\) == 0/);
});

test('Windows updater executes byte-level offline stage integrity fixtures', () => {
  const updater = read('installer/ArSonMixAutoUpdate.ps1');
  const smoke = read('scripts/test_inno_graceful_update_windows.ps1');
  assert.match(updater, /function Test-StagedAsset\(/);
  assert.match(updater, /function Test-InstallableAssetPair\(/);
  assert.match(updater, /Test-StagedAsset \$newPath \$newAsset/);
  assert.match(updater, /Test-StagedAsset \$oldPath \$oldAsset/);
  assert.match(updater, /Test-InstallableAssetPair \$newPath \$state\.newAsset \$oldPath \$state\.previousAsset/);
  assert.doesNotMatch(updater, /foreach\(\$pair in @\(@\(/);
  assert.match(updater, /Tampered staged EXE accepted/);
  assert.match(updater, /Short staged EXE accepted/);
  assert.match(updater, /Missing staged EXE accepted/);
  assert.match(updater, /ARSONMIX_UPDATER_STAGED_INTEGRITY_PASS/);
  assert.match(smoke, /ARSONMIX_UPDATER_STAGED_INTEGRITY_PASS/);
});

test('updater recovers after crash and offers only verified same-version repair', () => {
  const s = read('installer/ArSonMixAutoUpdate.ps1');
  for (const rule of [
    'Get-InstalledImageStatus', 'exeSha256', 'guiExeBytes',
    'Classify-InterruptedTransaction', 'previous-retained',
    'candidate-unverified', 'INVALID_UPDATER_STATE_QUARANTINED',
    "operation='repair'", 'STAGING_VERIFIED_SAME_VERSION_REPAIR',
    'Clear-StagedVendorFiles', 'ARSONMIX_UPDATER_SELF_REPAIR_POLICY_PASS',
    'TotalMinutes -lt $attemptCooldown', 'TotalHours -lt 6'
  ]) assert.ok(s.includes(rule), rule);
  assert.doesNotMatch(s, /Remove-Item -LiteralPath \$stage -Recurse/);
  assert.doesNotMatch(s, /\bunins000\.exe\b/);
});

test('cached installers are byte-verified and revoked releases cannot loop indefinitely', () => {
  const ps = read('installer/ArSonMixAutoUpdate.ps1');
  const smoke = read('scripts/test_inno_graceful_update_windows.ps1');
  for (const marker of [
    'Test-CompleteStagedTransaction', 'STAGED_CACHE_INVALID_REDOWNLOAD',
    'STAGED_READY_FOR_NORMAL_EXIT', 'RELEASE_REVOKED_UPDATE_DEFERRED',
    'ARSONMIX_UPDATER_CACHE_AND_RECOVERY_PASS'
  ]) assert.ok(ps.includes(marker), marker);
  assert.match(smoke, /ARSONMIX_UPDATER_CACHE_AND_RECOVERY_PASS/);
});

test('transient Inno failure allows one delayed retry, never a reinstall loop', () => {
  const ps = read('installer/ArSonMixAutoUpdate.ps1');
  const smoke = read('scripts/test_inno_graceful_update_windows.ps1');
  for (const x of ['Should-RetryInstaller','installAttempts','retryAfterUtc','AddMinutes(30)',
    'INSTALLER_RETRY_DEFERRED_COOLDOWN','INSTALLER_TRANSIENT_FAILURE_RETRY_NEXT_EXIT',
    'ARSONMIX_UPDATER_RETRY_POLICY_PASS']) assert.ok(ps.includes(x), x);
  assert.match(smoke,/ARSONMIX_UPDATER_RETRY_POLICY_PASS/);
});

test('Windows Inno fixture proves unattended in-place repair after binary corruption', () => {
  const smoke = read('scripts/test_inno_graceful_update_windows.ps1');
  assert.match(smoke,/INNO_AUTO_REPAIR_CORRUPT_EXE_PASS/);
  assert.match(smoke,/Same-version repair did not restore verified EXE/);
  assert.match(smoke,/Same-version repair erased Studio or install-local user files/);
});

test('one-click recovery can restore main EXE without a live app', () => {
  const updater = read('installer/ArSonMixAutoUpdate.ps1');
  assert.match(iss, /Name: "\{autoprograms\}\\ArSonMix Support\\Repair ArSonMix"/);
  assert.match(iss, /-RecoveryMode/);
  assert.match(iss, /function IsArSonMixRecovery: Boolean;/);
  assert.match(iss, /if not FileExists\(Target\) and not IsArSonMixRecovery then/);
  assert.match(updater, /\[switch\]\$RecoveryMode/);
  assert.match(updater, /Restore-InstalledRelease/);
  assert.match(updater, /-AllowMissingExeRecovery/);
  assert.match(updater, /\/ARSONMIXRECOVERY/);
  assert.match(updater, /ABANDONED_MUTEX_RECLAIMED/);
  assert.match(updater, /Test-NoActiveMixer/);
  assert.match(isolatedSmoke, /INNO_MISSING_EXE_RECOVERY_PASS/);
  assert.doesNotMatch(updater, /\bStop-Process\b|\btaskkill\b/);
});

test('updater script has one coherent main try/finally and no duplicated tail', () => {
  const script = read('installer/ArSonMixAutoUpdate.ps1').replace(/\r\n/g, '\n');
  const tail = [
    '} finally {',
    '    if($null -ne $portableOwner){$portableOwner.Dispose()}',
    '    if($null -ne $rollbackGuard){$rollbackGuard.Dispose()}',
    '    if($locked -and $null -ne $mutex){$mutex.ReleaseMutex()}',
    '    if($null -ne $mutex){$mutex.Dispose()}',
    '}',
  ].join('\n');
  assert.equal(script.split(tail).length - 1, 1, 'duplicate main-script terminator');
  assert.ok(script.trimEnd().endsWith(tail), 'script has garbage after terminator');
  assert.equal(script.split('function Restore-InstalledRelease').length - 1, 1);
  assert.equal(script.split('if($PolicySelfTest)').length - 1, 1);
});

test('healthy install, repair and rollback require real EXE SHA, not provenance commit alone', () => {
  const script = read('installer/ArSonMixAutoUpdate.ps1');
  const smoke = read('scripts/test_inno_graceful_update_windows.ps1');
  assert.match(script, /function Test-InstalledRelease\(/);
  assert.match(script, /Get-InstalledImageStatus \$manifest/);
  assert.match(script, /Repair did not restore exact authenticated EXE and source manifest/);
  assert.match(script, /if\(\$upgradeOK -and \(Test-InstalledRelease/);
  assert.match(script, /if\(Test-InstalledRelease \$installedSha\)/);
  assert.match(script, /GUI_READY_NO_AUDIO' -and\s*\n\s*\(Test-InstalledRelease \$expectedSha\)/);
  assert.match(script, /Same source with changed EXE accepted/);
  assert.match(smoke, /ARSONMIX_UPDATER_EXACT_IMAGE_POLICY_PASS/);
});

test('two genuine release installers upgrade and roll back only in disposable Windows FAT', () => {
  const real = read('scripts/test_two_genuine_inno_releases_windows.ps1');
  const ci = read('.github/workflows/p1-windows.yml');
  assert.match(real, /REAL_RELEASE_FAT_REQUIRES_DISPOSABLE_GITHUB_WINDOWS_RUNNER/);
  assert.match(real, /v0\.5\.0-alpha\.4/);
  assert.match(real, /v0\.5\.0-alpha\.5/);
  assert.match(real, /GENUINE_RELEASE_BASELINE_PASS/);
  assert.match(real, /GENUINE_RELEASE_UPGRADE_PASS/);
  assert.match(real, /GENUINE_RELEASE_ROLLBACK_PASS/);
  assert.match(real, /INSTALLER_PROVENANCE\.json/);
  assert.match(real, /SHA256SUMS\.txt/);
  assert.match(real, /sourceCommit/);
  assert.match(real, /exeSha256/);
  assert.match(real, /guiExeBytes/);
  assert.match(real, /proof-user-session\.smix/);
  assert.match(ci, /Prove two authentic historical Inno releases upgrade and roll back/);
  assert.match(ci, /scripts\/test_two_genuine_inno_releases_windows\.ps1/);
  // API requests from shared runner IPs must not silently fail at 60/hour.
  // The workflow already has contents:read. Only the metadata lookup gets
  // the scoped Actions token; downloadable release assets stay hash checked.
  assert.match(real, /GENUINE_RELEASE_METADATA_AUTH_REQUIRED/);
  assert.match(real, /Authorization="Bearer \$env:GITHUB_TOKEN"/);
  assert.match(real, /Invoke-RestMethod -Uri \$uri -Headers \$releaseHeaders/);
  assert.match(ci, /GITHUB_TOKEN:\s*\$\{\{ github\.token \}\}/);
  assert.match(ci, /permissions:\s*\n\s*contents: read/);
  assert.doesNotMatch(real, /Invoke-WebRequest -Uri \$url -Headers \$releaseHeaders/);
  assert.doesNotMatch(real, /(?:Stop-Process|taskkill|Remove-Item\s+-LiteralPath\s+\$install\s+-Recurse)/);
});

test('auto apply authenticates the published rollback asset as well as the new release', () => {
  const source = read('installer/ArSonMixAutoUpdate.ps1');
  assert.match(source, /\$approvedOld=Approved-Installer \$release/);
  assert.match(source, /\$release\.tag_name -ceq \$state\.previousTag/);
  assert.match(source, /\$release\.target_commitish -ceq \$state\.previousSha/);
  assert.match(source, /\$approvedOld\.name -cne \$state\.previousAsset\.name/);
  assert.match(source, /\$approvedOld\.digest -cne \$state\.previousAsset\.digest/);
  assert.match(source, /ROLLBACK_RELEASE_UNAVAILABLE_UPDATE_DEFERRED/);
  assert.ok(source.indexOf('ROLLBACK_RELEASE_UNAVAILABLE_UPDATE_DEFERRED') <
            source.indexOf("$state.phase='installing'"));
});

test('updater paginates published releases, matching exact legacy source across pages', () => {
  const script=read('installer/ArSonMixAutoUpdate.ps1');
  assert.match(script, /function Read-PublishedReleases\(\[hashtable\]\$headers\)/);
  assert.match(script, /for\(\[int\]\$page=1; \$page -le 10; \$page\+\+\)/);
  assert.match(script, /\$uri=if\(\$page -eq 1\)\{\$api\}else\{\$api\+'&page='\+\$page\}/);
  assert.match(script, /\$batch=Invoke-RestMethod -Uri \$uri/);
  assert.match(script, /\$rows=@\(\$batch\)/);
  assert.equal(script.split('$releases=Read-PublishedReleases $headers').length - 1, 2);
  assert.match(script, /\$liveReleases=Read-PublishedReleases \$headers/);
  assert.match(script, /GitHub release history exceeds 1000 entries/);
  assert.match(script, /foreach\(\$release in \$releases\)/);
  assert.match(script, /foreach\(\$release in \$liveReleases\)/);
});

test('WebView2 error screen cannot acknowledge healthy GUI; staging retries after 20m', () => {
  const script=read('installer/ArSonMixAutoUpdate.ps1');
  const native=read('src/Main.cpp');
  assert.match(native,/if \(stage == 2 && probe\.length\(\) == 36/);
  assert.match(native,/if \(stage >= 2\)/); // still dismiss error splash
  assert.match(native,/onStartupStage_ \(3\)/); // error stage must not set marker
  assert.match(script, /\$state\.phase='staging-retry'\s*\n\s*\$state\.lastCheckUtc=''/);
  assert.match(script, /\$state\.phase='staged'\s*\n\s*\$state\.lastCheckUtc=\[DateTime\]::UtcNow\.ToString\('o'\)/);
  assert.match(script, /TotalMinutes -lt \$attemptCooldown/);
});


test('acknowledged one-click upgrade is deferred until the exact candidate is approved', () => {
  const updater = read('installer/ArSonMixAutoUpdate.ps1');
  const native = read('src/Main.cpp');
  assert.match(updater, /\$approvalPath=Join-Path \$root 'approved\.json'/);
  assert.match(updater, /UPDATE_WAITING_FOR_USER_OK/);
  assert.match(updater, /function Test-UserApproval\(/);
  assert.match(updater, /ARSONMIX_UPDATER_USER_ACK_POLICY_PASS/);
  assert.match(updater, /if\(-not \(Test-UserApproval \$approval \$state\)\)/);
  assert.match(updater, /\$state\.operation -ceq 'upgrade'/);
  for (const name of ['candidateSha','candidateTag','previousSha'])
    assert.ok(updater.includes('[string]$approval.'+name+' -ceq [string]$transaction.'+name));
  assert.ok(updater.indexOf('UPDATE_WAITING_FOR_USER_OK') < updater.indexOf("    $state.phase='installing'"),
    'consent must gate the installer before any replacement');
  assert.match(native, /void serviceSmartUpdateAcknowledgement\(bool explicitReview=false\)/);
  assert.match(native, /if \(\+\+updatePromptTicks_ % 40 == 0\)/);
  assert.match(native, /class ArSonMixUpdateNotice final : public juce::DocumentWindow/);
  assert.match(native, /ArSonNoticeButton ok \{"OK",true\}/);
  assert.match(native, /class ArSonNoticeButton final : public juce::TextButton/);
  assert.match(native, /void closeButtonPressed\(\) override \{ setVisible \(false\); \}/);
  assert.match(native, /std::make_unique<ArSonMixUpdateNotice>/);
  assert.doesNotMatch(native, /juce::NativeMessageBox::showAsync \(options/);
  assert.match(native, /approved\.json/);
  assert.match(native, /lastUpdatePromptedSha_ == candidate/);
  assert.doesNotMatch(updater, /(?:Stop-Process|taskkill|TerminateProcess)/);
});

test('GUI-only updater probe does not strand pre-window WebView2 startup failures', () => {
  const native = read('src/Main.cpp');
  const app=native.indexOf('class ConsoleApp final');
  const init=native.indexOf('void initialise (const juce::String& commandLine) override',app);
  const shutdown=native.indexOf('void shutdown() override',init);
  assert.ok(app>=0&&init>app&&shutdown>init);
  const startup=native.slice(init,shutdown);
  const failures = [
    'Cannot create the browser-cache folder:',
    'The native browser backend could not be initialized on this machine.'
  ];
  for (const message of failures) {
    const failureAt = startup.indexOf(message);
    assert.ok(failureAt > 0, message);
    const preceding = startup.slice(Math.max(0, failureAt - 285), failureAt);
    assert.match(preceding, /if \(isAutoUpdateHealthProbe\(\)\)\s*\{\s*systemRequestedQuit\(\);\s*return;\s*\}/);
  }
});

test('silent post-install GUI probe cannot automatically arm ASIO or save a user session', () => {
  const main = read('src/Main.cpp');
  const updater = read('installer/ArSonMixAutoUpdate.ps1');
  assert.match(main, /static bool isAutoUpdateHealthProbe\(\)/);
  assert.match(main, /if \(updaterProbeMode_ && audioEngineStarted_\)\s*return;/);
  const guard=main.indexOf('diagnostics_.record ("UPDATER_GUI_PROBE"');
  const engine=main.indexOf('startupError_ = engine_.start (saved.get());', guard);
  assert.ok(guard >= 0 && engine > guard, 'GUI-only return must precede audio device startup');
  assert.match(main.slice(guard,engine), /return;\s*\}\s*auto saved/);
  assert.match(main, /if \(!updaterProbeMode_ && !closeCheckpointHandled_ &&\s*\(static_cast<bool>\(lab\.getProperty/);
  assert.match(main, /if \(!isAutoUpdateHealthProbe\(\)\)\s*launchSmartUpdater \(false\)/);
  assert.match(main, /if \(hadMixerWindow && !recoveryOnly_ && !innoIsClosing && !isAutoUpdateHealthProbe\(\) &&/);
  assert.match(main, /updateProbeCompleteTick_ >= 3500u/);
  assert.match(updater, /GUI_READY_NO_AUDIO/);
  assert.match(updater, /PREVIOUS_EXE_RETAINED_FOR_NEXT_MANUAL_LAUNCH/);
  // Explicit manual Repair mode may still relaunch on request.
  const afterApply = updater.slice(updater.indexOf('# Post-close supervisor'));
  assert.doesNotMatch(afterApply, /\[Diagnostics\.Process\]::Start\(\$exe\)/);
});

test('updater notice is nonmodal, dismissal cannot approve and shutdown cleans up', () => {
  const s=read('src/Main.cpp');
  const notice=s.slice(s.indexOf('class ArSonMixUpdateNotice final'),s.indexOf('class ConsoleApp final'));
  assert.match(notice, /juce::DocumentWindow/);
  assert.match(notice, /panel_\.ok\.onClick = \[this\]/);
  assert.match(notice, /if \(onAccept_ && onAccept_\(\)\)/);
  assert.match(notice, /panel_\.ok\.setButtonText \("Retry"\)/);
  assert.match(s, /return approvalFile\.replaceWithText \(/);
  assert.match(notice, /void closeButtonPressed\(\) override \{ setVisible \(false\); \}/);
  assert.doesNotMatch(notice, /enterModalState|runModalLoop|NativeMessageBox/);
  assert.match(s, /updateNotice_\.reset\(\);\s*#endif\s*window_\.reset\(\)/);
});

test('updater rechecks both verified installer binaries before execution and rollback', () => {
  const script=read('installer/ArSonMixAutoUpdate.ps1');
  assert.match(script, /function Test-InstallableAssetPair\(/);
  assert.match(script, /ARSONMIX_UPDATER_LAST_MILE_PAIR_PASS/);
  const lastCheck=script.indexOf('# Reverify after GitHub re-query');
  const transition=script.indexOf("$state.phase='installing'",lastCheck);
  const execution=script.indexOf('$upgradeOK=Run-Installer $newPath',transition);
  assert.ok(lastCheck>=0 && transition>lastCheck && execution>transition);
  assert.match(script.slice(lastCheck,transition), /Test-InstallableAssetPair \$newPath \$state.newAsset \$oldPath \$state.previousAsset/);
  assert.match(script, /if\(-not \(Test-StagedAsset \$oldPath \$oldAsset\)\)/);
  assert.match(script, /INSTALLER_BYTES_CHANGED_UPDATE_DEFERRED/);
});


test('P0 Windows 10 fresh install needs no VC redistributable and reports missing WebView2',()=>{
  const cmake=read('CMakeLists.txt'),native=read('src/Main.cpp');
  assert.match(cmake,/if \(MSVC AND WIN32 AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY\)/);
  assert.match(cmake,/set\(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded\$<\$<CONFIG:Debug>:Debug>"\)/);
  assert.ok(cmake.indexOf('set(CMAKE_MSVC_RUNTIME_LIBRARY')<
    cmake.indexOf('add_subdirectory("${JUCE_ROOT}"'),
    'static CRT must apply to JUCE and app as one ABI');
  const emergency=native.slice(native.indexOf('class ArSonRecoveryNotice final'),native.indexOf('class ConsoleWindow final'));
  assert.match(emergency, /"Repair WebView2","Close",\[\]\(bool accepted\)/);
  assert.match(emergency, /if\(accepted\)juce::URL\("https:\/\/developer\.microsoft\.com\/en-us\/microsoft-edge\/webview2\/"\)\s*\.launchInDefaultBrowser\(\)/);
  assert.match(emergency, /panel_\.primary\.onClick=\[this\]\{finish\(true\);\}/);
  assert.match(emergency, /panel_\.cancel\.onClick=\[this\]\{finish\(false\);\}/);
  assert.match(emergency, /void closeButtonPressed\(\) override \{finish\(false\);\}/);
  assert.doesNotMatch(emergency.slice(0,emergency.indexOf('void showMixerStartupError')), /NativeMessageBox|runModalLoop|enterModalState/);
  assert.match(iss,/^RestartIfNeededByRun=no$/m);
  const packaged=read('scripts/build_verify_windows_installer.ps1');
  const pe=read('scripts/verify_win10_pe_runtime.py');
  assert.match(packaged,/verify_win10_pe_runtime\.py --exe \$exe/);
  assert.match(pe,/WIN10_STATIC_CRT_PE_PASS/);
  assert.match(pe,/delay-import descriptors|delay-import|Delay-load descriptors/i);
  assert.match(pe,/vcruntime/);
  assert.match(pe,/msvcp/);
  assert.match(pe,/WEBVIEW2_RUNTIME_REQUIRED_SEPARATELY_NOT_PROVEN/);
});

test('ZBSH08 all installer execution requires independent cryptographic identity',()=>{
  const source=read('installer/ArSonMixAutoUpdate.ps1');
  const run=source.slice(source.indexOf('function Run-Installer('),source.indexOf('function Launch-WithHealth('));
  assert.match(run,/Assert-InstallerAttestation \$file \$tag \$sha/);
  assert.ok(run.indexOf('Assert-InstallerAttestation')<run.indexOf('[Diagnostics.Process]::Start'));
  assert.match(run,/\[IO.FileShare\]::Read/);
  assert.match(source,/--signer-workflow masarray\/arsonmix\/\.github\/workflows\/alpha-preview-publish\.yml/);
  assert.match(source,/--source-digest/);
  assert.match(source,/--signer-digest/);
  assert.match(source,/--deny-self-hosted-runners/);
  assert.match(source,/Test-ReleaseTransition \$state.operation \$baselineRelease \$candidateRelease/);
  assert.match(source,/ARSONMIX_UPDATER_ATTESTATION_POLICY_PASS/);
  assert.doesNotMatch(source,/AllowAutoRedirect=\$true/);
  assert.match(source,/Assert-InstallerAttestation \$oldPath/);
});


test("cold-start mixer archive requires confirmation and bypasses normal startup and updater",()=>{
  const main=read("src/Main.cpp"),store=read("src/NativeMixerSessionStore.h"),iss=read("installer/ArSonMix.iss");
  const at=main.indexOf('if(commandLine.trim()=="--archive-mixer-session" && !isAutoUpdateHealthProbe())');
  const end=main.indexOf('// Paint the approved dark native splash',at);
  assert.ok(at>0&&end>at);
  const recovery=main.slice(at,end);
  assert.match(recovery,/recoveryOnly_=true/);
  assert.match(recovery,/"Archive session","Cancel",\[this\]\(bool accepted\)/);
  assert.match(recovery,/if\(!accepted\)\{systemRequestedQuit\(\);return;\}/);
  assert.ok(recovery.indexOf('if(!accepted)') < recovery.indexOf('quarantineForStartupRecovery(archived)'));
  assert.match(recovery,/quarantineForStartupRecovery\(archived\)/);
  assert.match(recovery,/\}\);\s*return;\s*\}/);
  assert.doesNotMatch(recovery,/engine_\.start|startTimer|make_unique<ConsoleWindow>|launchSmartUpdater/);
  const method=store.slice(store.indexOf("juce::String quarantineForStartupRecovery"),store.indexOf("static constexpr juce::int64 maxJson"));
  assert.match(method,/root_\.getSiblingFile\("MixerSession-Recovery-"\+id\)/);
  assert.match(method,/!root_\.moveFileTo\(target\)/);
  assert.doesNotMatch(method,/deleteRecursively|deleteFile|commit\(/);
  assert.doesNotMatch(iss,/Parameters: "--(?:archive-mixer-session|safe-webview-profile)"/);
  assert.match(main,/getCommandLineParameterArray\(\)\.contains\("--safe-webview-profile"\)/);
});

test('Autonomous updater bundles a pinned verifier and never uses user GitHub credentials', () => {
  const u=read('installer/ArSonMixAutoUpdate.ps1');
  const iss=read('installer/ArSonMix.iss');
  const build=read('scripts/build_verify_windows_installer.ps1');
  const intake=read('scripts/prepare_update_verifier.ps1');
  const pin=JSON.parse(read('config/update-verifier-package.json'));
  assert.equal(pin.version,'2.106.0');
  assert.equal(pin.sha256,'d406f442ca0baa3d3e9c695e9cded1aa48e67dad3294b8947e5ab84f980b4844');
  assert.ok(u.includes(pin.sha256));
  assert.ok(u.includes(pin.exeSha256));
  assert.match(intake,/test_public_update_attestation\.ps1/);
  assert.match(read('scripts/test_public_update_attestation.ps1'),/ARSONMIX_ANONYMOUS_REAL_ATTESTATION_PASS/);
  assert.match(u,/function Read-PublicAttestation/);
  assert.match(u,/sourceRepositoryIdentifier/);
  assert.match(u,/--custom-trusted-root/);
  assert.match(u,/GH_CONFIG_DIR/);
  assert.match(u,/EnvironmentVariables\.Remove\(\$key\)/);
  assert.doesNotMatch(u,/ProgramFiles|Get-Command gh|Trusted GitHub CLI missing/);
  assert.match(u,/ARSONMIX_UPDATER_AUTONOMOUS_POLICY_PASS/);
  assert.match(iss,/UpdateVerifier\\gh\.exe/);
  assert.match(iss,/UpdateVerifier\\THIRD-PARTY-LICENSES\.txt/);
  assert.match(build,/prepare_update_verifier\.ps1/);
  assert.match(intake,/Get-FileHash/);
  assert.match(intake,/\.ExtractToFile|::ExtractToFile/);
});

test('Update Center is a bounded message-thread presentation and scheduler, never audio intent',()=>{
  const native=read('src/Main.cpp'), bridge=read('web/approved-native-bridge.js'), u=read('installer/ArSonMixAutoUpdate.ps1');
  assert.match(native,/withEventListener \("arMixUpdateCenterIntent"/);
  assert.match(native,/lastSmartUpdateCheckTick_ >= 6u \* 60u \* 60u \* 1000u/);
  assert.match(native,/launchSmartUpdater\(false,true\)/);
  assert.match(native,/serviceSmartUpdateAcknowledgement\(true\)/);
  assert.match(native,/!explicitReview && lastUpdatePromptedSha_ == candidate/);
  assert.match(native,/command\.add \("-CheckNow"\)/);
  assert.match(u,/\[switch\]\$CheckNow/);
  assert.match(u,/if\(\$CheckNow -and \(\$ApplyStaged -or \$RecoveryMode -or \$PolicySelfTest\)\)/);
  assert.match(u,/\$attemptCooldown=if\(\$CheckNow\)\{1\}else\{20\}/);
  assert.match(u,/if\(-not \$CheckNow -and \$imageStatus/);
  const center=bridge.slice(bridge.indexOf('function installUpdateCenter('),bridge.indexOf('function installFirstSoundMenu('));
  assert.match(center,/dialog\.show\(\)/);
  assert.doesNotMatch(center,/showModal|arMixAction|arMixConsoleIntent|fetch\(/);
  assert.match(center,/window\.clearInterval\(poll\)/);
  assert.match(center,/state\?\.requestId!==latest/);
});

test('Resume uses digest-scoped partials, exact HTTP range, and full hash before promotion',()=>{
  const u=read('installer/ArSonMixAutoUpdate.ps1');
  assert.match(u,/function Get-ResumeResponseMode/);
  assert.match(u,/Get-PartialAssetPath \$destination \$expectedHash/);
  assert.match(u,/\$request\.AddRange\(\$offset\)/);
  assert.match(u,/Content-Range/);
  assert.match(u,/if\(\$mode -ceq 'restart'\)/);
  assert.match(u,/if\(\$hash -cne \$expectedHash\)\{\$discard=\$true;Fail/);
  assert.match(u,/ARSONMIX_UPDATER_RESUME_POLICY_PASS/);
});
test('Rollback survives verifier replacement and offline network only under same-process verified lease',()=>{
  const u=read('installer/ArSonMixAutoUpdate.ps1');
  const at=u.indexOf('$rollbackGuard=[IO.File]::Open($oldPath');
  const sign=u.indexOf('Assert-InstallerAttestation $oldPath',at);
  const proof=u.indexOf('$rollbackProof=[pscustomobject]',sign);
  const install=u.indexOf('$upgradeOK=Run-Installer $newPath',proof);
  assert.ok(at>0&&sign>at&&proof>sign&&install>proof);
  assert.match(u,/Run-Installer \$oldPath .* -UseVerifiedRollback/);
  assert.match(u,/Test-RollbackProof \$rollbackProof \$rollbackGuard/);
  assert.match(u,/ARSONMIX_UPDATER_OFFLINE_ROLLBACK_LEASE_PASS/);
  assert.match(u,/if\(\$null -ne \$rollbackGuard\)\{\$rollbackGuard\.Dispose\(\)\}/);
});

test('Portable release handoff downloads an attested ZIP but cannot apply or modify Studio',()=>{
  const u=read('installer/ArSonMixAutoUpdate.ps1'),n=read('src/Main.cpp'),bridge=read('web/approved-native-bridge.js');
  const work=u.slice(u.indexOf('function Invoke-PortableUpdateCheck'),u.indexOf('function Expand-PortablePayload'));
  assert.match(work,/Download-PortableVerified/);
  assert.ok(work.indexOf('Download-PortableVerified $candidate $asset $stageFile')<work.indexOf('Publish-VerifiedPortableDownload $stageFile $destination $asset'));
  assert.match(u,/Portable download destination already exists with different bytes/);
  assert.doesNotMatch(work,/Run-Installer|Expand-Archive|Start-Process|Remove-Item|Studio/);
  assert.match(u,/if\(\$portable -and \(\$ApplyStaged -or \$RecoveryMode\)\)\{exit 0\}/);
  assert.match(u,/Assert-InstallerAttestation \$destination \$tag \$sha -PortableZip/);
  assert.match(u,/ARSONMIX_PORTABLE_DOWNLOAD_POLICY_PASS/);
  assert.match(n,/command.add \(portable \? "-PreparePortable" : "-ApplyStaged"\)/);
  assert.match(bridge,/Portable download only/);
  const workflow=read('.github/workflows/alpha-preview-publish.yml');
  assert.match(workflow,/\$portableUpdater=@\{IncludePortableUpdater=\(\$env:ARMIX_RELEASE_TAG -cnotin @\('v0\.5\.0-beta\.4','v0\.5\.0-beta\.5','v0\.5\.0-beta\.6'\)\)\}/);
  assert.match(workflow,/build_verify_windows_installer\.ps1 -OutputDir dist -InstallerOutput installer-output @portableUpdater/);
  assert.match(read('scripts/build_verify_windows_installer.ps1'),/PORTABLE_RELEASE_UPDATE_DOWNLOADER_STAGED/);
});


test('Portable preparation is post-exit, authenticated under a lease, and delegates guarded activation',()=>{
  const u=read('installer/ArSonMixAutoUpdate.ps1');
  const p=u.slice(u.indexOf('function Invoke-PortablePreparation'),u.indexOf('function Test-StagedAsset'));
  assert.match(p,/WaitForExit\(120000\)/);
  assert.match(p,/FileShare\]::Read/);
  assert.ok(p.indexOf('Assert-InstallerAttestation $zipPath')<p.indexOf('Expand-PortablePayload $lease'));
  assert.ok(p.indexOf('Expand-PortablePayload $lease')<p.indexOf('[IO.Directory]::Move($scratch,$target)'));
  assert.doesNotMatch(p,/Run-Installer|Start-Process|Launch-WithHealth|Move-Item/);
  assert.match(u,/Portable archive contains private workspace/);
  assert.match(u,/Portable file\/directory collision/);
  assert.match(u,/ARSONMIX_PORTABLE_PAYLOAD_PREPARATION_PASS/);
});


test('cached portable payload cannot be reused without exact archive member revalidation',()=>{
  const u=read('installer/ArSonMixAutoUpdate.ps1');
  assert.match(u,/Expand-PortablePayload \$lease \$target \$sha -VerifyOnly/);
  assert.match(u,/Cached portable member hash mismatch/);
  assert.match(u,/Unexpected portable file/);
  assert.match(u,/Unexpected portable directory/);
  assert.match(u,/Unsafe cached portable tree/);
  assert.match(u,/Write-AtomicUpdateJson \(Join-Path \$root 'prepared.json'\)/);
  assert.match(u,/ARSONMIX_PORTABLE_CACHE_REVALIDATION_PASS/);
});


test('all updater state writes use a flushed atomic replacement with a real backup path',()=>{
  const u=read('installer/ArSonMixAutoUpdate.ps1');
  assert.match(u,/function Write-State\(\[object\]\$value\) \{\s*Write-AtomicUpdateJson \$statePath \$value/);
  assert.match(u,/\[IO.File\]::Replace\(\$temp,\$path,\$backup\)/);
  assert.doesNotMatch(u,/\[IO.File\]::Replace\([^\r\n]*,\$null\)/);
  assert.match(u,/Updater state atomic replacement failed/);
});


test('portable activation requires exact consent, cryptographic proof, clean probe exit and durable selector',()=>{
  const u=read('installer/ArSonMixAutoUpdate.ps1'),n=read('src/Main.cpp'),w=read('src/PortableWorkspace.h');
  const activate=u.slice(u.indexOf('function Commit-PortableCandidate'),u.indexOf('function Invoke-PortableLaunch'));
  assert.match(activate,/Test-PortableApproval/);
  assert.ok(activate.indexOf('Assert-InstallerAttestation $zipPath')<activate.indexOf('Get-VerifiedPortableImage $version'));
  assert.ok(activate.indexOf('Test-PortableCandidateHealth $binary')<activate.indexOf('Write-PortableSelection $selected $version'));
  assert.match(u,/Assert-PortableOfflineProof \$zipPath \$version/);
  assert.match(u,/--custom-trusted-root/);
  assert.match(u,/Get-PortableSelection/);
  assert.match(u,/Write-PortableSelection \$selected \$selected.previous/);
  assert.match(u,/ARSONMIX_PORTABLE_ACTIVATION_RECOVERY_PASS/);
  assert.match(n,/"-LaunchPortable","-OwnerProcessId"/);
  assert.match(w,/getChildFile\("ArSonMix\/Updates\/probes"\)/);
  assert.match(read('scripts/build_verify_windows_installer.ps1'),/ARSONMIX_PORTABLE_LAUNCHER_V2/);
});


test('normal close receipt recovers vanished PID and interrupted updater without widening trust',()=>{
  const u=read('installer/ArSonMixAutoUpdate.ps1'),n=read('src/Main.cpp');
  assert.match(n,/command.add\("-ExitReceipt"\);command.add\(token\)/);
  assert.match(n,/getChildFile\("normal-exit.json"\)/);
  assert.match(u,/Test-PortableExitReceipt/);
  assert.match(u,/Read-PortableExitReceipt \$ExitReceipt \$OwnerProcessId/);
  assert.match(u,/Invoke-PortablePreparation \$null \$intent/);
  assert.match(u,/Stale or wrong normal exit receipt accepted/);
  assert.match(read('tests/portable_launcher_smoke.ps1'),/ARSONMIX_PORTABLE_BOOTSTRAP_LAUNCH_PASS/);
});


test('failed portable image is not offered again and launcher smoke exercises actual rollback',()=>{
  const u=read('installer/ArSonMixAutoUpdate.ps1');
  const check=u.slice(u.indexOf('function Invoke-PortableUpdateCheck'),u.indexOf('function Expand-PortablePayload'));
  assert.ok(check.indexOf('$selected.blockedDigest -ceq $asset.digest')<check.indexOf('Download-PortableVerified $candidate $asset $stageFile'));
  assert.match(check,/PREVIOUS_FAILURE_BLOCKED/);
  assert.match(read('tests/portable_launcher_smoke.ps1'),/ARSONMIX_PORTABLE_ROLLBACK_LAUNCH_PASS/);
});


test('cached executable hash is reused only while the executable read lease remains held',()=>{
  const u=read('installer/ArSonMixAutoUpdate.ps1');
  const fn=u.slice(u.indexOf('function Expand-PortablePayload'),u.indexOf('function Write-AtomicUpdateJson'));
  assert.match(fn,/\$binaryLease=\[IO.File\]::Open\(\$dest,[^\n]*\[IO.FileShare\]::Read\)/);
  assert.match(fn,/if\(\$actualHash -cne \$expectedHash\)/);
  assert.match(fn,/if\(\$isBinary\)\{\$binaryHash=\$actualHash\}/);
  assert.match(fn,/\$binaryHash -cne \$build.exeSha256/);
  assert.ok(fn.indexOf('$binaryLease.Dispose()')>fn.indexOf('Portable payload provenance mismatch'));
  assert.match(read('tests/portable_verifier_profile.ps1'),/ARSONMIX_PORTABLE_PROFILE_PASS/);
});


test('FactoryFX installation proves native discovery using the same verified installed executable',()=>{
  const build=read('scripts/build_verify_windows_installer.ps1');
  const worker=read('src/Vst3ScanIsolation.h');
  assert.match(worker,/--arsonmix-vst3-scan-worker/);
  const scan=build.slice(build.indexOf('function Test-InstalledFactoryFxScanner'),build.indexOf('$fixtureProcess=$null'));
  assert.match(scan,/--arsonmix-vst3-scan-worker/);
  assert.match(scan,/\$child\.WaitForExit\(40000\)/);
  assert.match(scan,/DtdProcessing\]::Prohibit/);
  assert.match(scan,/ARSONMIX_VST3_SCAN_V1/);
  assert.match(scan,/GetAttribute\('nonce'\)/);
  assert.match(scan,/GetAttribute\('path'\)/);
  assert.match(scan,/\[Convert\]::ToInt32\(\$uid,16\) -eq \[int\]\$row\.hostUniqueId/);
  assert.match(scan,/GetAttribute\('version'\) -ceq \[string\]\$row\.pluginVersion/);
  assert.match(scan,/production-two.*\$count -ne 2/);
  assert.match(scan,/production-three.*\$count -ne 3/);
  assert.match(scan,/production-four.*\$count -ne 4/);
  assert.match(build,/Assert-InstalledFactoryFx "fresh-install"\s+\$factoryFxScanCount=Test-InstalledFactoryFxScanner \$installedExe/);
  assert.match(build,/factoryFxInstalledScanCount=\$factoryFxScanCount/);
});

test('M9 installer FAT pins the authentic Alpha .34 bridge before either installer runs', () => {
  const real = read('scripts/test_two_genuine_inno_releases_windows.ps1');
  assert.match(real, /\$candidateTag=if\(\$M9Beta\)\{'v0\.5\.0-beta\.1'\}/);
  assert.match(real, /\$candidateRef="releases\/alpha\/\$candidateTag"/);
  assert.match(real, /\$exactCandidate=if\(\$NativeSvgPreview\)\{\s*\(git rev-parse HEAD\)\.Trim\(\) -ceq \$CandidateSource\s*\}else\{\s*\$CandidateSource -ceq \$env:GITHUB_SHA -and \$env:GITHUB_REF_NAME -ceq \$candidateRef\s*\}/);
  assert.match(real, /-not \$exactCandidate -or\s+\$env:GITHUB_REPOSITORY -cne \$repo/);
  assert.match(real, /if\(\$QualificationOnly\)\{\s*if\(-not \$M9Beta -or \$env:ARMIX_RELEASE_TAG\)/);
  assert.match(real, /\$candidateRef='qualification\/m9-beta-windows-rc'/);
  assert.match(real, /\$env:GITHUB_REPOSITORY -cne \$repo/);
  assert.match(real, /tag='v0\.5\.0-alpha\.34';sha='58188e19ea63894cc78ead0b3be1539c59be418f'/);
  assert.match(real, /\$candidateReceipt\.sourceCommit -cne \$CandidateSource/);
  assert.match(real, /\$candidateReceipt\.installerSha256 -cne \(Get-FileHash/);
  assert.match(real, /--source-ref "refs\/heads\/releases\/alpha\/\$tag" --source-digest \$item\.sha --signer-digest \$item\.sha --deny-self-hosted-runners/);
  const attested = real.indexOf('& gh attestation verify');
  const initial = real.indexOf('Run-Silent $downloaded[0].installer "$baselineTag initial"');
  const upgrade = real.indexOf('Verify-Installed $CandidateSource "$candidateLabel upgrade"');
  const policy = real.indexOf('ARSONMIX_UNIFIED_UPDATE_POLICY_PASS');
  const rollback = real.indexOf('Verify-Installed $downloaded[0].sha "$baselineTag rollback"');
  assert.ok(attested >= 0 && attested < initial && initial < upgrade && upgrade < policy && policy < rollback);
  assert.match(real, /if\(\$bridge\)\{Join-Path \$env:APPDATA 'AR-MIX-Studio'\}/);
  assert.match(real, /M9_GENUINE_34_UPGRADE_PASS/);
  assert.match(real, /M9_GENUINE_34_ROLLBACK_PASS/);
});

test('owner RC uses Beta.0 privately, without enabling publishing or weakening gates', () => {
  const cmake = read('CMakeLists.txt');
  const installer = read('scripts/build_verify_windows_installer.ps1');
  const workflow = read('.github/workflows/m9-integrated-release-readiness.yml');
  const job = workflow.split('  beta-windows-preflight:')[1];
  const sealer = read('scripts/seal_m9_owner_rc.ps1');
  assert.match(cmake, /if\(ARMIX_M9_PRIVATE_RC\)\s*if\(NOT ARMIX_M9_BETA_QUALIFICATION OR ARMIX_RELEASE_TAG/);
  assert.match(cmake, /set\(ARMIX_APP_VERSION "\${PROJECT_VERSION}-beta\.0"\)/);
  assert.match(installer, /ARMIX_M9_RC_APP_VERSION:INTERNAL=\(0\\\.5\\\.0-beta\\\.0\)/);
  assert.match(installer, /\$env:GITHUB_SHA -cne \$sha -or \$env:ARMIX_RELEASE_TAG/);
  assert.match(job, /-DBUILD_TESTING=ON -DARMIX_M9_PRIVATE_RC=ON/);
  assert.match(job, /ctest --test-dir build -C Release --output-on-failure --no-tests=error/);
  assert.match(job, /M9-Owner-RC\.cms/);
  assert.doesNotMatch(job.split('actions/upload-artifact')[1], /(?:\.exe|\.zip|dist\/\*)/);
  assert.doesNotMatch(job, /(?:gh release|contents: write|attestations: write)/);
  assert.match(sealer, /m9-owner-field-recipient\.cer\.b64/);
  assert.match(sealer, /\$sealed\.Encrypt/);
});

test('interactive upgrade may force only the confirmed original image; silent update cannot', () => {
  const preflight=iss.slice(iss.indexOf('function PrepareToInstall'));
  assert.ok(preflight.indexOf('-ProbeOnly') < preflight.indexOf('-OfferForceClose'));
  assert.match(preflight, /if not WizardSilent then\s+Params := Params \+ ' -OfferForceClose'/);
  assert.match(legacyShutdown, /if\(-not \$OfferForceClose[^\n]+exit 21[^]*?ConfirmForceClose\(\)\)\{exit 23\}/);
  assert.match(legacyShutdown, /created != expectedCreated[^]*?QueryFullProcessImageName\(handle[^]*?return TerminateProcess\(handle/);
  assert.match(legacyShutdown, /0x50134/); // foreground, topmost, default No
  assert.match(isolatedSmoke, /INNO_FORCE_EXACT_IMAGE_PRIMITIVE_PASS/);
});

test('installer retries only bounded transient EXE locks and logs actual Windows error', () => {
  assert.match(iss, /Result := DLLGetLastError/);
  assert.match(iss, /for Attempt := 0 to 32 do[^]*?Sleep\(125\)/);
  assert.match(iss, /WinError := WaitForInstalledExe\(Target\)/);
  assert.match(iss, /WinError = 5[^]*?Windows denied access/);
  assert.match(isolatedSmoke, /INNO_TRANSIENT_EXE_LOCK_RETRY_PASS/);
});

test('only unavailable embedded browser backend offers to repair WebView2', () => {
  const native = read('src/Main.cpp');
  const recovery = native.slice(native.indexOf('void showMixerStartupError'), native.indexOf('class Browser final'));
  assert.match(recovery, /if \(!browserBackendUnavailable\)/);
  assert.match(recovery, /writeStartupDiagnostic\(reason,detail\)/);
  assert.equal((native.match(/"WEBVIEW_BACKEND_UNAVAILABLE", true/g) || []).length, 1);
  assert.doesNotMatch(native, /Startup preparation did not finish/);
  assert.match(native, /STARTUP_GUI_REVEAL_WITHOUT_FRAME_RECEIPT/);
});

test('Native Beta.7 can publish only from the owner-dispatched main lane after draft custody proof', () => {
  const workflow = read('.github/workflows/native-beta7-promotion-preflight.yml')
    .replace(/\r\n/g, '\n').replace(/\\\n[ \t]*/g, ' ');
  const [validation, publication] = workflow.split('\n  publish:\n');
  assert.ok(publication);
  assert.match(validation, /permissions:\s+actions: read\s+contents: read\s+pull-requests: read/);
  assert.doesNotMatch(validation, /contents: write|pull_request_target|gh release (?:create|edit)/);
  assert.match(publication, /needs: verify-candidate/);
  for (const token of ["github.event_name == 'workflow_dispatch'",
                       "github.ref == 'refs/heads/main'", "github.actor_id == '258017373'",
                       "github.triggering_actor == 'masarray'", "inputs.mode == 'publish-manual-beta'"])
    assert.ok(publication.includes(token), token);
  assert.match(publication, /gh attestation verify[\s\S]+gh release create[^\n]+--draft[\s\S]+check-remote release[^\n]+ draft[\s\S]+gh release edit[^\n]+--draft=false[\s\S]+check-remote release[^\n]+ public/);
  assert.doesNotMatch(publication, /--clobber|workflow run pages|update.feed/i);
});
