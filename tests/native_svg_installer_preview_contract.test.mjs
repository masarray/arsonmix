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
  assert.match(script,/gh attestation verify[\s\S]+Run-Silent \$baseline\.installer 'Beta\.6 baseline'[\s\S]+Run-Silent \$CandidateInstaller 'Native in-place upgrade'[\s\S]+verify_native_mixer_primary_startup\.ps1[\s\S]+Run-Silent \$baseline\.installer 'Beta\.6 manual rollback'[\s\S]+Verify-InstalledBrowserRuntime \$baseline\.sha 'Beta\.6 manual rollback'/);
  assert.match(script,/automaticRollback='NOT_TESTED'\s+hardwareFat='PENDING'\s+publicRelease=\$false/);
});

test('Native Beta.7 qualifier clears FIELD_PREVIEW for every later step, not just CMake', () => {
  const w = read('.github/workflows/native-mixer-hardware.yml');
  const job = w.slice(w.indexOf('  windows-pilot-field:'), w.indexOf('  windows-native-installer-preview:'));
  assert.match(job, /if \(\$env:ARMIX_NATIVE_BETA7_RC -ceq 'true'\) \{\s+Remove-Item Env:FIELD_PREVIEW[^\n]*\n(?:\s*#[^\n]*\n)*\s*'FIELD_PREVIEW=' >> \$env:GITHUB_ENV\s+cmake[^\n]*ARMIX_NATIVE_WINDOWS_RC=ON/);
  assert.match(job, /--native-beta7-rc/);
});

test('versioned Native startup keeps private FIELD picker proof separate from the RC catalogue',()=>{
  const p=read('scripts/verify_native_mixer_primary_startup.ps1');
  assert.match(p,/\$env:GITHUB_HEAD_REF -cne 'qualification\/native-windows-beta7'[\s\S]+\$manifest.nativeRcAppVersion -cne '0\.5\.0-beta\.7'[\s\S]+\$manifest.nativeFxInventory.exeSha256 -cne \$manifest.exeSha256/);
  assert.match(p,/'Harmony V2' -cnotin \$manifest.nativeFxInventory.nativeFx/);
  assert.match(p,/'Multiband Dynamics' -cin \$manifest.nativeFxInventory.nativeFx/);
  assert.match(p,/if \(\$nativeBeta7Rc -and \$r.nativeMultibandPickerVerified -eq \$true\).*NATIVE_RC_UNEXPECTED_MULTIBAND_PICKER/);
  assert.match(p,/if \(\$NativeSvgField -and !\$nativeBeta7Rc -and \$r.nativeMultibandPickerVerified -ne \$true\).*NATIVE_MULTIBAND_PICKER_RECEIPT_MISSING/);
  assert.match(p,/if \(\$NativeSvgField -and \$r.nativeOwnedPlayerOpenCloseReopen -ne \$true\)/);
  assert.match(p,/\$r.audioDeviceOpened -ne \$false/);
});
