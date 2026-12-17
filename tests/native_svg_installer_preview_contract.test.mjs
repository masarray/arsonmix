import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read = path => readFileSync(path, 'utf8');
test('Native SVG Setup is explicit and exact-source; never a publication lane', () => {
  const w = read('.github/workflows/native-mixer-hardware.yml');
  const job = w.slice(w.indexOf('  windows-native-installer-preview:'));
  assert.match(w, /1049 && github\.event\.pull_request\.head\.repo\.full_name == github\.repository/);
  assert.match(w, /\[native-svg-installer-preview\].*installer=true/);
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
