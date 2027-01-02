import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read = path => readFileSync(path, 'utf8');
test('Native SVG Setup is explicit and exact-source; never a publication lane', () => {
  const w = read('.github/workflows/native-mixer-hardware.yml');
  const job = w.slice(w.indexOf('  windows-native-installer-preview:'));
  assert.match(w, /1049 && github\.event\.pull_request\.head\.repo\.full_name == github\.repository/);
  assert.match(w, /\[native-svg-installer-preview\].*installer=true/);
  assert.match(w, /\*'\[native-svg-cutover\]'\*\).*requested=true/);
  assert.match(job, /needs\.cutover-request\.outputs\.installer == 'true'/);
  assert.match(job, /needs: \[cutover-request, windows-pilot-field, windows-browser-companion\]/);
  assert.match(job, /\$app\.sourceCommit -cne \$env:EXPECTED_SOURCE_SHA[\s\S]*\$cef\.sourceCommit -cne \$env:EXPECTED_SOURCE_SHA/);
  assert.match(job, /\$cef\.workspaceReceipt\.adFilterTogglePreservedPcm -ne \$true/);
  assert.match(job, /verify_browser_runtime_tree\.py[\s\S]*-NativeSvgInstallerPreview[\s\S]*actions\/upload-artifact/);
  assert.doesNotMatch(job, /gh release|contents: write|deploy-pages/);
});
test('Native SVG Setup uses actual installed native proof, preserving legacy prerequisites and upgrade checks', () => {
  const i = read('installer/ArSonMix.iss');
  const s = read('scripts/build_verify_windows_installer.ps1');
  const p = read('scripts/verify_native_mixer_primary_startup.ps1');
  assert.match(i, /#ifndef NativeSvgInstallerPreview\s+Source: "ArSonMixWebView2Prerequisite\.ps1"[\s\S]*?#endif/);
  assert.match(i, /#ifndef NativeSvgInstallerPreview\s+Filename: .*Checking Microsoft WebView2 for ArSonMix[\s\S]*?#endif/);
  assert.match(s, /\$env:ARMIX_RELEASE_TAG[\s\S]*?NATIVE_JUCE_PRIMARY__WEBVIEW_FREE_FIELD/);
  assert.match(s, /verify_native_mixer_primary_startup\.ps1 -OutputDir \$install.*-InstalledLayout/);
  assert.match(s, /INNO_GRACEFUL_UPDATE_PASS/);
  assert.match(s, /NATIVE_SVG_PRIVATE_PREVIEW__NOT_PUBLIC_FAT/);
  assert.match(p, /if \(\$InstalledLayout\) \{'ArSonMix\.exe'\}/);
  assert.match(p, /\$r\.legacyShowing -ne \$false/);
});

test('private Native Setup boots after a signed public Beta.6 upgrade and verifies the exact manual rollback',()=>{
  const workflow=read('.github/workflows/native-mixer-hardware.yml');
  const script=read('scripts/test_two_genuine_inno_releases_windows.ps1');
  assert.match(workflow,/build_verify_windows_installer\.ps1[^\n]+NativeSvgInstallerPreview[\s\S]+test_two_genuine_inno_releases_windows\.ps1 -NativeSvgPreview[\s\S]+NATIVE_INSTALLER_MIGRATION\.json/);
  assert.match(script,/tag='v0\.5\.0-beta\.6'\s+sha='b12142f5a624602f5425817a5aa738a211a340bc'\s+installerSha='5a3e080ad170a88a7c3cf96a1fd713f6e872fc595d53a89ad007650e3667be66'/);
  assert.match(script,/gh attestation verify[\s\S]+Run-Silent \$baseline\.installer "\$previous baseline"[\s\S]+Run-Silent \$CandidateInstaller 'Native in-place upgrade'[\s\S]+verify_native_mixer_primary_startup\.ps1[\s\S]+Run-Silent \$baseline\.installer "\$previous manual rollback"[\s\S]+Verify-InstalledBrowserRuntime \$baseline\.sha "\$previous manual rollback"/);
  assert.match(script,/native-beta7-promotion-preflight\.yml[\s\S]*?--predicate-type [^\n]+native-release-custody/);
  assert.match(script,/automaticRollback='NOT_TESTED'\s+hardwareFat='PENDING'\s+publicRelease=\$false/);
});

test('Native Beta.7 qualifier clears FIELD_PREVIEW for every later step, not just CMake', () => {
  const w = read('.github/workflows/native-mixer-hardware.yml');
  const job = w.slice(w.indexOf('  windows-pilot-field:'), w.indexOf('  windows-native-installer-preview:'));
  assert.match(job, /if \(\$env:ARMIX_NATIVE_BETA7_RC -ceq 'true'\) \{\s+Remove-Item Env:FIELD_PREVIEW[^\n]*\n(?:\s*#[^\n]*\n)*\s*'FIELD_PREVIEW=' >> \$env:GITHUB_ENV\s+\$testFlag = if[^\n]+\n\s*cmake[^\n]*ARMIX_NATIVE_WINDOWS_RC=ON/);
  assert.match(job, /--native-beta7-rc/);
});

test('versioned Native startup requires the admitted Multiband catalogue and picker proof',()=>{
  const p=read('scripts/verify_native_mixer_primary_startup.ps1');
  assert.match(p,/\$env:GITHUB_HEAD_REF -cnotmatch [^\n]+native-windows-beta[\s\S]+\$manifest.nativeRcAppVersion -cne \$env:ARMIX_NATIVE_RC_VERSION[\s\S]+\$manifest.nativeFxInventory.exeSha256 -cne \$manifest.exeSha256/);
  assert.match(p,/'Harmony V2' -cnotin \$manifest.nativeFxInventory.nativeFx/);
  assert.match(p,/'Multiband Dynamics' -cnotin \$manifest.nativeFxInventory.nativeFx/);
  assert.match(p,/if \(\$NativeSvgField -and \$r.nativeMultibandPickerVerified -ne \$true\).*NATIVE_MULTIBAND_PICKER_RECEIPT_MISSING/);
  assert.match(p,/if \(\$NativeSvgField -and \$r.nativeOwnedPlayerOpenCloseReopen -ne \$true\)/);
  assert.match(p,/\$r.audioDeviceOpened -ne \$false/);
});

test('Beta.9 offline RC checks the actual Beta.8 installer and explicit rollback', () => {
  const w = read('.github/workflows/native-mixer-hardware.yml');
  const s = read('scripts/test_two_genuine_inno_releases_windows.ps1');
  assert.match(w, /github\.head_ref == 'qualification\/native-windows-beta9'/);
  assert.match(w, /\[native-windows-beta\$\{beta\}-rc\]/);
  assert.match(s, /elseif\(\$nativeBeta9\)\{\s*\$matrix=@\(@\{\s*tag='v0\.5\.0-beta\.8'\s+sha='73bf4fafe67c4d51a89259c2a6efad0b3c483ff2'\s+installerSha='729309276486884e54ac3481b3b49bf2f6718c3246fc8eb5aec91f1bfcf493f5'/);
  assert.match(s, /elseif\(\$nativeBeta9 -and \$tag -ceq 'v0\.5\.0-beta\.8'\)\{\s*& gh attestation verify[^\n]+native-beta8-promotion-preflight\.yml[^\n]+native-release-custody\/v1/);
  assert.match(s, /elseif\(\$nativeBeta9\)\{'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA8'\}/);
});


test('Beta.10 qualifies offline Setup and genuine Beta.9 upgrade and manual rollback', () => {
  const w = read('.github/workflows/native-mixer-hardware.yml');
  const s = read('scripts/test_two_genuine_inno_releases_windows.ps1');
  assert.match(w, /github\.head_ref == 'qualification\/native-windows-beta10'/);
  assert.match(s, /if\(\$nativeBeta10\)\{\s*\$matrix=@\(@\{\s*tag='v0\.5\.0-beta\.9'\s+sha='75619118d4d474f488513c0a32f212b9661bf278'\s+installerSha='724fd87562e18827b6bab02b7bfe50b7d4dd3f0ed4da47cb0e24c5951f6a977e'/);
  assert.match(s, /if\(\$nativeBeta10 -and \$tag -ceq 'v0\.5\.0-beta\.9'\)\{\s*& gh attestation verify[^\n]+native-beta9-promotion-preflight\.yml[^\n]+native-release-custody\/v1/);
  assert.match(s, /elseif\(\$nativeBeta10\)\{'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA9'\}/);
});

test('Beta.11 authenticates the exact public Beta.10 installer and preserves user data on rollback', () => {
  const w = read('.github/workflows/native-mixer-hardware.yml');
  const s = read('scripts/test_two_genuine_inno_releases_windows.ps1');
  assert.match(w, /github\.head_ref == 'qualification\/native-windows-beta11'/);
  assert.match(s, /if\(\$nativeBeta11\)\{\s*\$matrix=@\(@\{\s*tag='v0\.5\.0-beta\.10'\s+sha='a09af5e4a34ecaecb6b2c5d4e83d942b65e48799'\s+installerSha='3db147883a0fdfb53720fe4a73ded6af84d93cd5d229016ba10957c00a5f36b6'/);
  assert.match(s, /if\(\$nativeBeta11 -and \$tag -ceq 'v0\.5\.0-beta\.10'\)\{\s*& gh attestation verify[^\n]+native-beta10-promotion-preflight\.yml[^\n]+native-release-custody\/v1/);
  assert.match(s, /manualRollbackMethod=if\(\$nativeBeta11\)\{'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA10'\}/);
});


test('Beta.12 standard profile is separate, proves filter absence, and never uses held Beta.10/11 in migration', () => {
 const w=read('.github/workflows/native-mixer-hardware.yml');
 const s=read('scripts/test_two_genuine_inno_releases_windows.ps1');
 const p=read('scripts/build_verify_windows_installer.ps1');
 const i=read('installer/ArSonMix.iss');
 assert.match(w,/github\.head_ref == 'qualification\/native-windows-beta12'/);
 assert.match(w,/STANDARD_CEF_INSTALLER_PROFILE_MISMATCH/);
 assert.match(w,/adFilterBraveStandardProfile -ne \$false[\s\S]*adFilterTogglePreservedPcm -ne \$false/);
 assert.match(s,/if\(\$nativeBeta12\)\{[\s\S]*51274164382[\s\S]*STANDARD_CEF_BASELINE_SECURITY_QUALIFICATION_REQUIRED/);
 assert.match(s,/elseif\(\$nativeBeta12\)\{\s*\$matrix=@\(@\{\s*tag='v0\.5\.0-beta\.9'/);
 assert.match(s,/elseif\(\$nativeBeta12 -and \$tag -ceq 'v0\.5\.0-beta\.9'\)[\s\S]*native-beta9-promotion-preflight/);
 assert.match(i,/#ifdef StandardCefProduct[\s\S]*AD-FILTER-NOTICES\.txt[\s\S]*AD-FILTER-SOURCES\.zip[\s\S]*#endif/);
 assert.match(p,/StandardCefProduct=1/);
 assert.match(p,/obsolete optional profile fixture \(not executable\)/);
});

test('Beta.13 keeps standard CEF and verifies only exact scanned Beta.12 migration input', () => {
 const w=read('.github/workflows/native-mixer-hardware.yml');
 const s=read('scripts/test_two_genuine_inno_releases_windows.ps1');
 const p=read('scripts/build_verify_windows_installer.ps1');
 assert.match(w,/github\.head_ref == 'qualification\/native-windows-beta13'/);
 assert.match(w,/\$standard = .*'qualification\/native-windows-beta12','qualification\/native-windows-beta13'/);
 assert.match(p,/\$standardCef=.*'qualification\/native-windows-beta12','qualification\/native-windows-beta13'/);
 assert.match(s,/if\(\$nativeBeta13\)\{[\s\S]*51280980975[\s\S]*51281391148[\s\S]*51284803142[\s\S]*BETA13_BASELINE_SECURITY_QUALIFICATION_REQUIRED/);
 assert.match(s,/elseif\(\$nativeBeta13\)\{\s*\$matrix=@\(@\{\s*tag='v0\.5\.0-beta\.12'\s+sha='a934dbc0c5021a3c2cef1bb799b4a9cf3ec6d5b6'\s+installerSha='06ca42a0eca4db8eb4f49f424984e705fcab0f000297414a94b7ee5d53f8b50e'/);
 assert.match(s,/elseif\(\$nativeBeta13 -and \$tag -ceq 'v0\.5\.0-beta\.12'\)[\s\S]*native-beta12-promotion-preflight/);
 assert.match(s,/elseif\(\$nativeBeta13\)\{'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA12'\}/);
 assert.match(s,/Verify-InstalledBrowserRuntime \$baseline\.sha "\$previous baseline" -CurrentNativeSdk:\(\$nativeBeta13 -or \$nativeBeta14 -or \$nativeBeta15 -or \$nativeBeta16 -or \$nativeBeta18 -or \$nativeBeta19 -or \$nativeBeta20\)/);
 assert.match(s,/Verify-InstalledBrowserRuntime \$baseline\.sha "\$previous manual rollback" -CurrentNativeSdk:\(\$nativeBeta13 -or \$nativeBeta14 -or \$nativeBeta15 -or \$nativeBeta16 -or \$nativeBeta18 -or \$nativeBeta19 -or \$nativeBeta20\)/);
});

test('All versioned native RC gate consumers agree on Beta7–16 and Beta18–20, exact manifest and installer versions', () => {
 const paths=[
   'cmake/NativeWindowsPublicProfile.cmake',
   'scripts/verify_native_mixer_primary_startup.ps1',
   'scripts/build_verify_windows_installer.ps1',
   'scripts/test_two_genuine_inno_releases_windows.ps1'
 ];
 for(const path of paths) {
   const code=read(path);
   const regex=code.match(/\^qualification\/native-windows-beta[^"'\r\n]+\$/);
   assert.ok(regex, path+' must contain a finite native RC branch fence');
   const admit=new RegExp(regex[0]);
   for(const v of [7,8,9,10,11,12,13,14,15,16,18,19,20]) assert.ok(admit.test('qualification/native-windows-beta'+v),path+' missing Beta'+v);
   for(const v of ['6','17','21','180','18x','019','19/extra','']) assert.ok(!admit.test('qualification/native-windows-beta'+v),path+' accepts invalid '+v);
   assert.match(code,/ARMIX_NATIVE_RC_VERSION/,path+' must verify the exact expected version');
 }
 const cmake=read('CMakeLists.txt'),w=read('.github/workflows/native-mixer-hardware.yml');
 const startup=read(paths[1]),installer=read(paths[2]),migration=read(paths[3]);
 const packageScript=read('scripts/verify_windows_spatial_fx_packaging.py'),iss=read('installer/ArSonMix.iss');
 assert.match(cmake,/set\(ARMIX_APP_VERSION "\$ENV\{ARMIX_NATIVE_RC_VERSION\}"\)/);
 assert.match(cmake,/set\(ARMIX_NATIVE_WINDOWS_RC_APP_VERSION "\$\{ARMIX_APP_VERSION\}" CACHE INTERNAL/);
 assert.match(w,/native_rc_version=0\.5\.0-beta\.\$\{beta\}/);
 assert.match(w,/ARMIX_NATIVE_WINDOWS_RC_APP_VERSION:INTERNAL=\$env:ARMIX_NATIVE_RC_VERSION/);
 assert.match(w,/-NotePropertyName nativeRcAppVersion -NotePropertyValue \$env:ARMIX_NATIVE_RC_VERSION/);
 assert.match(startup,/\$manifest\.nativeRcAppVersion -cne \$env:ARMIX_NATIVE_RC_VERSION/);
 assert.match(installer,/\$manifest\.PSObject\.Properties\['nativeRcAppVersion'\]\.Value -cne \$env:ARMIX_NATIVE_RC_VERSION/);
 assert.match(migration,/\$candidateReceipt\.appVersion -cne \$env:ARMIX_NATIVE_RC_VERSION/);
 assert.match(packageScript,/"0\.5\.0-beta\.18", "0\.5\.0-beta\.19"/);
 assert.match(packageScript,/require_native_rc_version\(cache, os\.environ\.get\("ARMIX_NATIVE_RC_VERSION", ""\)\)/);
 assert.match(installer,/\$appVersion=\$env:ARMIX_NATIVE_RC_VERSION/);
 assert.match(installer,/\/DSourceAppVersion=\$appVersion/);
 assert.match(iss,/AppVersion=\{#SourceAppVersion\}/);
});

test('Beta.14 is standard CEF only, migration uses previously scanned Beta.13', () => {
 const w=read('.github/workflows/native-mixer-hardware.yml');
 const s=read('scripts/test_two_genuine_inno_releases_windows.ps1');
 const p=read('scripts/build_verify_windows_installer.ps1');
 assert.match(w,/github\.head_ref == 'qualification\/native-windows-beta14'/);
 assert.match(w,/\$standard = .*'qualification\/native-windows-beta14'/);
 assert.match(p,/\$standardCef=.*'qualification\/native-windows-beta14'/);
 assert.match(s,/if\(\$nativeBeta14\)\{[\s\S]*51613947167[\s\S]*51615113665[\s\S]*51616024078[\s\S]*BETA14_BASELINE_SECURITY_QUALIFICATION_REQUIRED/);
 assert.match(s,/elseif\(\$nativeBeta14\)\{\s*\$matrix=@\(@\{\s*tag='v0\.5\.0-beta\.13'\s+sha='2e0d62ca45c9504869dda0e2594fceca7ba07d61'\s+installerSha='4350b8beaffb38e4101d34723812a5cf0872205505ebe5cdab1b5e4a60bad1e9'/);
 assert.match(s,/elseif\(\$nativeBeta14 -and \$tag -ceq 'v0\.5\.0-beta\.13'\)[\s\S]*native-beta13-promotion-preflight/);
 assert.match(s,/elseif\(\$nativeBeta14\)\{'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA13'\}/);
});

test('Beta.15 is standard CEF only, migration uses previously scanned Beta.14', () => {
 const w=read('.github/workflows/native-mixer-hardware.yml');
 const s=read('scripts/test_two_genuine_inno_releases_windows.ps1');
 const p=read('scripts/build_verify_windows_installer.ps1');
 assert.match(w,/github\.head_ref == 'qualification\/native-windows-beta15'/);
 assert.match(w,/\$standard = .*'qualification\/native-windows-beta15'/);
 assert.match(p,/\$standardCef=.*'qualification\/native-windows-beta15'/);
 assert.match(s,/if\(\$nativeBeta15\)\{[\s\S]*51791202295[\s\S]*51793428255[\s\S]*51793768802[\s\S]*BETA15_BASELINE_SECURITY_QUALIFICATION_REQUIRED/);
 assert.match(s,/elseif\(\$nativeBeta15\)\{\s*\$matrix=@\(@\{\s*tag='v0\.5\.0-beta\.14'\s+sha='143f15feff70b3a5f2502fc5002f3ea939635e61'\s+installerSha='24542d6c660c3eee1098cc074ef4706a1bac02f0f8f38c5631631f2409c7bf01'/);
 assert.match(s,/elseif\(\$nativeBeta15 -and \$tag -ceq 'v0\.5\.0-beta\.14'\)[\s\S]*native-beta14-promotion-preflight/);
 assert.match(s,/elseif\(\$nativeBeta15\)\{'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA14'\}/);
});

test('Beta.16 is standard CEF only, migration uses previously scanned Beta.15', () => {
 const w=read('.github/workflows/native-mixer-hardware.yml');
 const s=read('scripts/test_two_genuine_inno_releases_windows.ps1');
 const p=read('scripts/build_verify_windows_installer.ps1');
 assert.match(w,/github\.head_ref == 'qualification\/native-windows-beta16'/);
 assert.match(w,/\$standard = .*'qualification\/native-windows-beta16'/);
 assert.match(p,/\$standardCef=.*'qualification\/native-windows-beta16'/);
 assert.match(s,/if\(\$nativeBeta16\)\{[\s\S]*52014341307[\s\S]*52016181227[\s\S]*52016178062[\s\S]*BETA16_BASELINE_SECURITY_QUALIFICATION_REQUIRED/);
 assert.match(s,/elseif\(\$nativeBeta16\)\{\s*\$matrix=@\(@\{\s*tag='v0\.5\.0-beta\.15'\s+sha='c7d70b4048f4ffa1593d8ea7e1d25306e463248d'\s+installerSha='e849eb69701c45be1ef50ca0db60e0270e3ca4e63fe286fe49628b6a82f24807'/);
 assert.match(s,/elseif\(\$nativeBeta16 -and \$tag -ceq 'v0\.5\.0-beta\.15'\)[\s\S]*native-beta15-promotion-preflight/);
 assert.match(s,/elseif\(\$nativeBeta16\)\{'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA15'\}/);
});

test('Beta.18 is standard CEF only, migration uses previously scanned Beta.16', () => {
 const w=read('.github/workflows/native-mixer-hardware.yml');
 const s=read('scripts/test_two_genuine_inno_releases_windows.ps1');
 const p=read('scripts/build_verify_windows_installer.ps1');
 assert.match(w,/github\.head_ref == 'qualification\/native-windows-beta18'/);
 assert.match(w,/\$standard = .*'qualification\/native-windows-beta18'/);
 assert.match(p,/\$standardCef=.*'qualification\/native-windows-beta18'/);
 assert.match(s,/if\(\$nativeBeta18\)\{[\s\S]*52212344031[\s\S]*52213338068[\s\S]*52214291609[\s\S]*BETA18_BASELINE_SECURITY_QUALIFICATION_REQUIRED/);
 assert.match(s,/elseif\(\$nativeBeta18\)\{\s*\$matrix=@\(@\{\s*tag='v0\.5\.0-beta\.16'\s+sha='9f619e1419e548d98a4c67534086774663fbe596'\s+installerSha='1cb305762221574ac5d38d6b351a3e8d64de97988695251b34423393d364dec5'/);
 assert.match(s,/elseif\(\$nativeBeta18 -and \$tag -ceq 'v0\.5\.0-beta\.16'\)[\s\S]*native-beta16-promotion-preflight/);
 assert.match(s,/elseif\(\$nativeBeta18\)\{'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA16'\}/);
});

test('Beta.18 qualifies exactly six FX CTests with the same release application build after clean startup and before portable upload', () => {
 const w=read('.github/workflows/native-mixer-hardware.yml');
 assert.match(w,/\$testFlag = if \(\$env:ARMIX_NATIVE_RC_VERSION -cin @\('0\.5\.0-beta\.18','0\.5\.0-beta\.19','0\.5\.0-beta\.20'\)\) \{ 'ON' \} else \{ 'OFF' \}/);
 assert.match(w,/\$expectedTesting = if \(\$env:ARMIX_NATIVE_BETA7_RC -ceq 'true' -and \$env:ARMIX_NATIVE_RC_VERSION -cin @\('0\.5\.0-beta\.18','0\.5\.0-beta\.19','0\.5\.0-beta\.20'\)\) \{ 'BUILD_TESTING:BOOL=ON' \} else \{ 'BUILD_TESTING:BOOL=OFF' \}/);
 assert.match(w,/--target ARMixConsole[\s\S]*--target ARMixDurableMixerSessionTests ARMixPluginCatalogTests ARMixVst3StartupSafetyTests runtime_vst3_process_test[\s\S]*--show-only=json-v1[\s\S]*NATIVE_RC_EXACT_SELECTED_TESTS_REQUIRED[\s\S]*--output-junit[\s\S]*NATIVE_RC_SELECTED_RESULTS_INCOMPLETE[\s\S]*BETA18_FX_QUALIFIED_APP_PAYLOAD_CHANGED[\s\S]*BETA18_FX_QUALIFIED_DIST_INVENTORY_CHANGED[\s\S]*TARGETED_SIX_FX_CTESTS_NOT_FULL_CTEST[\s\S]*Beta18-exact-FX-CTest-[\s\S]*Upload private-to-repository pilot FIELD evidence/);
 assert.match(w,/Canonical portable package[\s\S]*verify_native_mixer_primary_startup\.ps1[\s\S]*verify_native_mixer_normal_launch\.ps1[\s\S]*Qualify the exact Windows Beta18 FX persistence[\s\S]*Upload private-to-repository pilot FIELD evidence/);
 assert.match(w,/Get-Beta18DistFingerprint[\s\S]*ReparsePoint[\s\S]*dist-before\.json[\s\S]*--target ARMixDurableMixerSessionTests[\s\S]*dist-after\.json[\s\S]*\$distAfter -cne \$distBefore[\s\S]*distInventorySha256/);
 assert.match(w,/FIELD_PREVIEW_FULL_CTEST_NOT_RUN/);
});

test('Beta.19 is standard CEF only and upgrades/rolls back using the genuine scanned and attested Beta.18', () => {
  const w=read('.github/workflows/native-mixer-hardware.yml');
  const s=read('scripts/test_two_genuine_inno_releases_windows.ps1');
  const p=read('scripts/build_verify_windows_installer.ps1');
  assert.match(w,/github\.head_ref == 'qualification\/native-windows-beta19'/);
  assert.match(w,/\$standard = .*'qualification\/native-windows-beta18','qualification\/native-windows-beta19'/);
  assert.match(p,/\$standardCef=.*'qualification\/native-windows-beta18','qualification\/native-windows-beta19'/);
  const beta19Negatives=w.match(/github\.head_ref != 'qualification\/native-windows-beta19'/g);
  assert.equal(beta19Negatives?.length,3);
  assert.match(s,/if\(\$nativeBeta19\)\{[\s\S]*52273891337[\s\S]*161657274789[\s\S]*52276728349[\s\S]*161666708916[\s\S]*52277623564[\s\S]*161669694813[\s\S]*BETA19_BASELINE_SECURITY_QUALIFICATION_REQUIRED/);
  assert.match(s,/elseif\(\$nativeBeta19\)\{\s*\$matrix=@\(@\{\s*tag='v0\.5\.0-beta\.18'\s+sha='e69d917573330e4532c0375e8d79beec0e539538'\s+installerSha='f616d9eba73d0399a98cad716a883a21af2569e32c6787fe96afa8e28675e62f'/);
  assert.match(s,/elseif\(\$nativeBeta19 -and \$tag -ceq 'v0\.5\.0-beta\.18'\)[\s\S]*native-beta18-promotion-preflight/);
  assert.match(s,/elseif\(\$nativeBeta19\)\{'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA18'\}/);
});
test('Beta.19 keeps the exact six FX tests plus six P0 tests and distinguishes unavailable physical application input', () => {
  const w=read('.github/workflows/native-mixer-hardware.yml');
  const cmake=read('CMakeLists.txt');
  const block=w.slice(w.indexOf('      - name: Qualify the exact Windows Beta18 FX persistence'),w.indexOf('      - name: Store exact Beta18 FX CTest evidence'));
  assert.match(block,/\$expected = @\('NativePluginCatalogScanFolderPersistence','P0DynamicMixerSessionDocumentAndCrashSafeRecovery','P0LivePortableMixerSaveOverwriteAndRecovery','WavesVst3IdentityAndStartupCrashRecovery','Vst3WaveShellHostContextOrderingFixture','ProductVst3RuntimeProcessStateHangCrash'\)/);
  assert.match(block,/if \(\$beta19\) \{\s*\$expected \+= @\('SessionFxCaptureTransaction','BrowserPcmContinuity','BrowserPcmRcDriftJitterLongSoak','IndependentClockASRCDriftJitterSoak','NonDestructiveAudioSetupRetainsMixerDocument','NativeDeviceApplyPinValidationAndRollbackEvidence'\)/);
  assert.match(block,/\$extraTargets \+= @\('ARMixSessionFxCaptureTransactionTests','ARMixBrowserPcmTests','ARMixVirtualClockSoakTests','ARMixDeviceSessionTransitionTests','ARMixDeviceApplyCoordinatorTests','ARMixApplicationInputCaptureTest'\)/);
  assert.match(block,/Get-Beta18DistFingerprint[\s\S]*--target ARMixDurableMixerSessionTests ARMixPluginCatalogTests ARMixVst3StartupSafetyTests runtime_vst3_process_test @extraTargets[\s\S]*\$names.Count -ne \$expected.Count[\s\S]*\$cases.Count -ne \$expected.Count[\s\S]*\/\/testcase\/skipped[\s\S]*ApplicationInputProcessIsolation[\s\S]*BETA19_APPLICATION_UNEXPECTED_SKIP[\s\S]*NOT_RUN_NO_SUPPORTED_HOST_ENDPOINT[\s\S]*PASS_PROCESS_ISOLATION[\s\S]*BETA19_APPLICATION_RESULT_UNPROVEN[\s\S]*\$distAfter -cne \$distBefore[\s\S]*TARGETED_TWELVE_P0_CTESTS_NOT_FULL_CTEST[\s\S]*\$receipt.applicationInput = \$applicationInput/);
  assert.match(cmake,/add_test\(NAME BrowserPcmRcDriftJitterLongSoak COMMAND ARMixBrowserPcmTests --long-soak\)/);
  assert.match(cmake,/target_compile_options\(ARMixSessionFxCaptureTransactionTests PRIVATE \/UNDEBUG\)[\s\S]*add_test\(NAME SessionFxCaptureTransaction COMMAND ARMixSessionFxCaptureTransactionTests\)/);
  assert.match(w,/Beta19-exact-P0-CTest-[\s\S]*Upload private-to-repository pilot FIELD evidence/);
});

 test('Beta.20 stays private, standard CEF and adds real media PCM qualification and verified Beta.19 migration', () => {
 const w=read('.github/workflows/native-mixer-hardware.yml'), s=read('scripts/test_two_genuine_inno_releases_windows.ps1'), p=read('scripts/build_verify_windows_installer.ps1');
 assert.match(w,/github\.head_ref == 'qualification\/native-windows-beta20'/);
 assert.equal(w.match(/github\.head_ref != 'qualification\/native-windows-beta20'/g)?.length,3);
 assert.match(w,/\$standard = .*'qualification\/native-windows-beta20'/);
 assert.match(p,/\$standardCef=.*'qualification\/native-windows-beta20'/);
 assert.match(w,/if \(\$beta20\) \{\s*\$expected \+= 'NativeGraphLatencyAlignedFanInAndHardwarePCM'\s*\$extraTargets \+= 'ARMixLatencyCompensationTests'/);
 assert.match(w,/TARGETED_THIRTEEN_P0_CTESTS_NOT_FULL_CTEST/);
 assert.match(s,/if\(\$nativeBeta20\)\{[\s\S]*53101048783[\s\S]*164433905123[\s\S]*53103568126[\s\S]*164441669026[\s\S]*53103940139[\s\S]*164442844002[\s\S]*BETA20_BASELINE_SECURITY_QUALIFICATION_REQUIRED/);
 assert.match(s,/elseif\(\$nativeBeta20\)\{\s*\$matrix=@\(@\{\s*tag='v0\.5\.0-beta\.19'\s+sha='f84d8953051905c51b3686507a317512fe02f84f'\s+installerSha='db43f944e24be6a0285aded4bcb2ea5fe15806eb853f484aaf314c96931770bc'/);
 assert.match(s,/elseif\(\$nativeBeta20 -and \$tag -ceq 'v0\.5\.0-beta\.19'\)[\s\S]*native-beta19-promotion-preflight/);
 assert.match(s,/UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA19/);
 });
