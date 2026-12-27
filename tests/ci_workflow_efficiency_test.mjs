// SPDX-License-Identifier: AGPL-3.0-only
// CI cost policy: file-change -> relevant check. No new workflow or duplicate audio engine.
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {execFileSync} from 'node:child_process';
import {classifyVocalHarmonyChanges} from '../scripts/vocal_harmony_ci_scope.mjs';
// Native Actions path filters (not a legacy PR owner classifier) select lanes.

const read = path => readFileSync(path, 'utf8').replace(/\r\n/g, '\n');
const native = read('.github/workflows/p1-windows.yml');
const ui = read('.github/workflows/ui-smoke.yml');
const pages = read('.github/workflows/pages-publish.yml');
const factory = read('.github/workflows/factoryfx-release-watch.yml');

// Restrict extraction to GitHub Actions path blocks, not arbitrary matching strings.
function pathsFor(yaml, event, nextEvent) {
  const start = yaml.indexOf('\n  ' + event + ':\n');
  const end = yaml.indexOf('\n  ' + nextEvent + ':\n', start + 1);
  assert.ok(start >= 0 && end > start, 'Missing trigger block: ' + event);
  const section = yaml.slice(start, end);
  const paths = [...section.matchAll(/^      - '([^']+)'$/gm)].map(match => match[1]);
  assert.ok(paths.length > 0, 'Missing path filters for ' + event);
  return paths;
}

function globMatches(pattern, filename) {
  let regex = '^';
  for (let i = 0; i < pattern.length; i++) {
    const char = pattern[i];
    if (char === '*' && pattern[i + 1] === '*') {
      regex += '.*';
      i++;
    } else if (char === '*') regex += '[^/]*';
    else if ('\\.+?^$()[]{}|'.includes(char)) regex += '\\' + char;
    else regex += char;
  }
  return new RegExp(regex + '$').test(filename);
}

const windowsPush = pathsFor(native, 'push', 'pull_request');
const windowsPR = pathsFor(native, 'pull_request', 'workflow_dispatch');
const uiPush = pathsFor(ui, 'push', 'pull_request');
const uiPR = pathsFor(ui, 'pull_request', 'workflow_dispatch');
const selected = (paths, file) => paths.some(p => globMatches(p, file));
const nativePrSelected = filename => selected(windowsPR, filename);
const uiPRSelected = filename => selected(uiPR, filename);

test('visual GUI changes never consume Windows native runner on a PR or on main', () => {
  for (const filename of [
    'site/preview-v2/index.html', 'site/preview-v2/assets/mixer-fader-assembly.css',
    'web/mixer-layout.js', 'web/mixer-io.js',
    'AR-MIX-Live-FX-Host-Standalone-v0.3.html'
  ]) {
    assert.ok(uiPRSelected(filename), filename + ' must run frontend PR checks');
    assert.ok(selected(uiPush, filename), filename + ' must qualify Pages');
    assert.equal(nativePrSelected(filename), false, filename + ' wrongly triggers native PR');
    assert.equal(selected(windowsPush, filename), false, filename + ' wrongly triggers native main');
  }
});

test('native device changes use fast contracts and retain explicit Windows CTest, without Chromium', () => {
  for (const filename of [
    'src/LiveAudioEngine.h', 'engine/core/DynamicPreparedMixerBlock.h',
    'tests/channel_routing_contract_test.cpp'
  ]) {
    assert.ok(nativePrSelected(filename), filename + ' must qualify native PR');
    assert.ok(selected(windowsPush, filename), filename + ' must run native Main source contracts');
    assert.equal(uiPRSelected(filename), false, filename + ' wrongly triggers browser PR');
    assert.equal(selected(uiPush, filename), false, filename + ' wrongly triggers browser main');
  }
  assert.match(native, /ctest --test-dir build -C Release --output-on-failure/);
});

test('global Windows FAT is feature-neutral; scoped development never impersonates full release',()=>{
  // Production FAT always compiles full mixer/PCM tests + real installer.
  assert.match(native,/\$tests = if \(\$env:FIELD_PREVIEW -eq 'true'\) \{ 'OFF' \} else \{ 'ON' \}/);
  assert.match(native,/"-DBUILD_TESTING=\$tests"/);
  assert.match(native,/FAT_SPATIAL_PRODUCTS/);
  assert.match(native,/-DARMIX_IMMERSIB_RELEASE_CANDIDATE=ON/);
  assert.match(native,/-DARMIX_SONKU_APPROVED_P99_MAIN=ON/);
  assert.match(native,/WINDOWS_FAT_SPATIAL_CONFIG_VERIFIED/);
  assert.match(native,/Build portable Windows field preview[\s\S]*?--target ARMixConsole/);
  assert.match(native,/FIELD_PREVIEW_FULL_CTEST_NOT_RUN/);
  assert.match(native,/Upload portable Windows field preview[\s\S]*?name: ArSonMix-Windows-Field-Preview-/);
  const fullBuild=native.indexOf('run: cmake --build build --config Release --parallel 2\n');
  const fullCTest=native.indexOf('run: ctest --test-dir build -C Release --output-on-failure');
  assert.ok(fullBuild>=0&&fullCTest>fullBuild);
  assert.match(native,/Run full realtime CTest \(release or nativeFull\)/);
  assert.match(native,/Windows MSVC \/ realtime CTest/);
  assert.match(native,/Windows FEATURE scoped native CTest \(NOT full\)/);
  assert.match(native,/FEATURE_CANNOT_PACKAGE_OR_PREVIEW/);
  assert.match(native,/Feature-scoped Windows MSVC targets \(development ONLY\)/);
  assert.match(native,/Run feature-scoped CTests \(development ONLY\)/);
  assert.match(native,/--target \$targets/);
  assert.match(native,/FULL_SUITE_NOT_CLAIMED|FEATURE_COMPILED=/);
  assert.doesNotMatch(native,/focused_harmony_fat|FOCUSED_HARMONY_FAT|focused vocal harmony/i);
  const dispatcher=read('scripts/chat_ci_dispatch.mjs');
  assert.doesNotMatch(dispatcher,/focusedHarmonyFileScope|focused_harmony_fat/);
  assert.match(dispatcher,/selectWindowsFeatureScope\(files\)/);
  assert.match(dispatcher,/CI_FEATURE_SCOPE_UNSUPPORTED_OR_MIXED/);
  assert.match(dispatcher,/workflowRef=target\.lane==='ui'\?target\.branch:'main'/);
});

test('generic feature CMake and CTest preflight is before the focused compilation',()=>{
  const start=native.indexOf('- name: Configure audited feature CTest registry');
  const build=native.indexOf('- name: Feature-scoped Windows MSVC targets (development ONLY)',start);
  assert.ok(start>0&&build>start);
  const section=native.slice(start,build);
  assert.match(section,/FEATURE_MISSING_CTEST/);
  assert.match(section,/ctest --test-dir build -C Release --show-only=json-v1/);
  assert.match(section,/FEATURE_CTEST_CATALOG_FAILED/);
  assert.match(native,/FEATURE_UNDECLARED_CMAKE_TARGET/);
  assert.match(native,/feature_scope:/);
  assert.match(native,/scripts\/windows_feature_scope\.mjs/);
});

test('approved Pages to JUCE build seam is a native gate, never an unrelated CSS-only job', () => {
  for (const filename of [
    'web/approved-native-bridge.js',
    'web/approved-native-contract.js',
    'tests/approved_native_m2_contract.test.cjs',
    'scripts/build_approved_native_gui.py',
    'tests/approved_native_gui_bundle_test.py'
  ]) {
    assert.ok(nativePrSelected(filename), filename+' must run native build on PR');
    assert.ok(selected(windowsPush,filename), filename+' must rebuild native main bundle');
  }
  assert.match(native,/Check approved Pages GUI provenance before costly JUCE checkout/);
});

test('native WebView bridge and integration genuinely require both owners', () => {
  for (const filename of [
    'web/bridge.js', 'web/monitor.js', 'integration/console-v6/contract.json'
  ]) {
    for (const paths of [windowsPush, uiPush]) {
      assert.ok(selected(paths, filename), filename + ' needs native+GUI checks');
    }
    assert.ok(uiPRSelected(filename),filename+' needs PR Chromium tests');
    assert.ok(nativePrSelected(filename),filename+' needs PR native tests');
  }
});

test('docs and isolated CI tests do not fan out into unrelated builds', () => {
  const paths = [windowsPush, uiPush];
  for (const filename of [
    'README.md', 'docs/workstreams/START_HERE_WIRE_FIRST_20261104.md'
  ]) {
    assert.ok(paths.every(p => !selected(p, filename)), 'Doc triggered CI: ' + filename);
    assert.equal(uiPRSelected(filename),false,'Doc only needs lightweight PR admission: '+filename);
    assert.equal(nativePrSelected(filename),false,'Doc must not compile native: '+filename);
  }
  for (const filename of [
    'tests/pages_wire_first_canonical_main_smoke.py',
    'tests/wire_graph_canonical_model.test.cjs',
    'tests/wire_main_native_handoff_contract.test.cjs'
  ]) {
    assert.equal(nativePrSelected(filename), false);
    assert.equal(selected(windowsPush, filename), false);
    assert.equal(uiPRSelected(filename), true);
    assert.equal(selected(uiPush, filename), true);
  }
});

test('ordinary GUI PR and main use current targeted checks; full history is explicit', () => {
  assert.match(ui, /group: ui-smoke-/);
  assert.match(ui, /cancel-in-progress: \$\{\{ github\.event_name != 'workflow_dispatch' \}\}/);
  assert.match(ui, /python tests\/pages_wire_first_canonical_main_smoke.py/);
  assert.match(ui, /python tests\/pages_v55_context_wire_fader_smoke.py/);
  assert.match(ui, /node tests\/wire_main_native_handoff_contract.test.cjs/);
  assert.match(ui, /python tests\/pages_v51_portrait_led_peak_hold_smoke.py/);
  assert.match(ui,/historical_css:\n\s+description:.*\n\s+type: boolean\n\s+required: false\n\s+default: false/);
  const start=ui.indexOf('      - name: Mount pinned V24 historical CSS fixture');
  const end=ui.indexOf('      - name: Verify V28 exact approved /preview/ source');
  assert.ok(start>0&&end>start,'archived fixtures and current product checks must remain distinct');
  const archived=ui.slice(start,end).split(/(?=      - name: )/).filter(s=>s.trim());
  assert.equal(archived.length,28,'all archived tests and mount/restore steps remain available');
  for(const step of archived)
    assert.match(step,/if: \$\{\{ github\.event_name == 'workflow_dispatch' && inputs\.historical_css == true \}\}/);
  // Real product functional/geometry/provenance checks must never inherit
  // the historical opt-in or disappear with the old fixture mounts.
  for(const file of ['pages_wire_incoming_v43_smoke.py','preview_v15_drag_wire_smoke.py',
    'pages_m1_meter_gain_calibration_smoke.py','pages_m3_operator_visual_interaction_smoke.py',
    'pages_wire_v44_finish_smoke.py','pages_wire_v45_socket_layout_smoke.py',
    'pages_wire_v46_precision_smoke.py']) {
    const step=ui.split(/(?=      - name: )/).find(s=>s.includes('python tests/'+file));
    assert.ok(step,file+' stays required in current UI qualification');
    assert.ok(!step.includes('inputs.historical_css'),file+' was incorrectly made historical');
  }
  assert.match(ui, /python tests\/pages_css_architecture_v27_smoke.py/);
  assert.match(ui, /retention-days: 3/);
});

test('Windows realtime CTest is explicit for PR milestones; packaging requires deliberate FAT opt-in',()=>{
  assert.match(native,/branches: \[main\]/);
  assert.match(native,/^  workflow_dispatch:\n    inputs:\n      package_fat:/m);
  assert.match(native,/default: false/);
  assert.match(native,/^  quick:\n    needs: field_quick_proof[\s\S]*?name: Fast native contracts/m);
  assert.match(native,/^  windows-build:[\s\S]*?needs: \[quick, field_quick_proof\]\n/m);
  assert.match(native,/github\.event_name == 'workflow_dispatch' && inputs\.feature_scope == ''/);
  const fatOnly = [...native.matchAll(/^        if: .*inputs\.package_fat == true.*$/gm)].length;
  assert.equal(fatOnly,8,'All packaging, installer, sealing and cache steps must require deliberate FAT opt-in');
  assert.match(native,/Prove two authentic historical Inno releases upgrade and roll back/);
  assert.match(native,/scripts\/test_two_genuine_inno_releases_windows\.ps1/);
  assert.match(native,/FAT_EXACT_PR_HEAD_CHECKOUT/);
  assert.match(native,/ctest --test-dir build -C Release --output-on-failure/);
  assert.ok(native.indexOf('scripts/verify_native_windows_artifact.ps1 -OutputDir dist') <
            native.search(/uses: actions\/upload-artifact@[a-f0-9]{40}/));
});

test('Pages is single guarded downstream publisher, never triggered by PR completion', () => {
  assert.match(pages, /workflows: \["UI smoke \(Chromium\)"\]/);
  assert.match(pages, /github\.event\.workflow_run\.event == 'push'/);
  assert.match(pages, /git ls-remote origin refs\/heads\/main/);
  assert.match(pages, /fetch-depth: 2/);
  assert.match(pages,/git merge-base --is-ancestor "\$SOURCE_SHA" "\$CURRENT_MAIN"/);
  assert.match(pages,/git diff --quiet "\$SOURCE_SHA" "\$CURRENT_MAIN" -- \. ':\(exclude\)docs\/\*\*' ':\(exclude\)README\.md'/);
  assert.match(pages,/Reusing qualified Pages SHA/);
  // The old first-parent only diff gate was unsafe: a docs/CI commit after
  // the GUI commit could suppress the final qualified /preview/ deployment.
  assert.doesNotMatch(pages, /git diff --quiet HEAD\^ HEAD --/);
  assert.match(pages, /always publish the assembled \/preview\//);
  assert.match(pages, /python tests\/single_preview_publication_contract_test.py dist-pages/);
  assert.match(ui, /python tests\/single_preview_publication_contract_test.py dist-pages/);
  assert.match(pages, /needs\.build\.outputs\.fresh == 'true'/);
  assert.doesNotMatch(ui, /actions\/deploy-pages@/);
  assert.doesNotMatch(native, /actions\/deploy-pages@/);
  assert.match(factory, /schedule:/);
  assert.doesNotMatch(factory, /^\s{2}push:/m);
});

test('All PR commits run inexpensive filtered contracts; expensive CI is dispatched',()=>{
  assert.match(ui,/^  pull_request:\n    types: \[opened, reopened, synchronize, ready_for_review, converted_to_draft\]\n    paths:/m);
  assert.match(native,/^  pull_request:\n    types: \[opened, reopened, synchronize, ready_for_review, converted_to_draft\]\n    paths:/m);
  assert.match(ui,/^  quick:\n    name: Fast UI contracts/m);
  assert.match(native,/^  quick:\n    needs: field_quick_proof[\s\S]*?name: Fast native contracts/m);
  assert.match(ui,/^  frontend:[\s\S]*?needs: quick[\s\S]*?github\.event_name != 'pull_request'/m);
  assert.match(native,/^  windows-build:[\s\S]*?needs: \[quick, field_quick_proof\][\s\S]*?github\.event_name == 'workflow_dispatch'/m);
  assert.doesNotMatch(ui,/^  coordination:|^  qualification:|name: PR coordination admission|name: Product Qualification/m);
  assert.doesNotMatch(native,/^  workflow_call:|check_workstream_coordination\.mjs --pr/m);
  assert.doesNotMatch(ui,/uses: \.\/\.github\/workflows\/p1-windows\.yml/);
  assert.equal(uiPRSelected('src/LiveAudioEngine.h'),false);
  assert.equal(nativePrSelected('site/preview-v2/index.html'),false);
  assert.ok(uiPRSelected('web/approved-native-bridge.js'));
  assert.ok(nativePrSelected('web/approved-native-bridge.js'));
  assert.ok(nativePrSelected('integration/ApprovedNativeV8Projection.h'));
  assert.ok(nativePrSelected('tests/channel_routing_contract_test.cpp'));
  assert.equal(nativePrSelected('README.md'),false);
  assert.equal(uiPRSelected('README.md'),false);
});

test('Manual FAT and visual qualification preserve immutable FAT; native may be superseded',()=>{
  assert.match(ui,/github\.event_name == 'workflow_dispatch' && github\.run_id/);
  assert.match(ui,/cancel-in-progress: \$\{\{ github\.event_name != 'workflow_dispatch' \}\}/);
  assert.match(native,/github\.event_name == 'workflow_dispatch' && inputs\.package_fat && github\.run_id/);
  assert.match(native,/cancel-in-progress: .*?!inputs\.package_fat/);
  assert.match(native,/github\.event_name == 'workflow_dispatch' && inputs\.package_fat == true/);
});

test('WaveShell preflight fails closed but accepts historical pre-patch source',()=>{
  const begin=native.indexOf('- name: WaveShell JUCE 8 class-index regression (source-aware)');
  const end=native.indexOf('- name: Compressor exact-source native CPU A/B',begin);
  assert.ok(begin>0 && end>begin,'source-aware WaveShell quick gate missing');
  const section=native.slice(begin,end);
  assert.ok(section.includes('if [[ -f scripts/patch_juce_vst3_waveshell.py ]]'));
  assert.ok(section.includes('if [[ ! -f tests/test_waveshell_juce_patch.py ]]'));
  assert.ok(section.includes('WAVESHELL_SOURCE_TEST_MISSING'));
  assert.ok(section.includes('WAVESHELL_SOURCE_PATCH_MISSING'));
  assert.ok(section.includes('WAVESHELL_CHECK_NOT_IN_EXACT_SOURCE'));
  assert.ok(section.includes('python -m unittest discover -s tests -p test_waveshell_juce_patch.py -v'));
});


test('Main runs source checks only; Windows compile, FAT and FIELD are explicit milestones',()=>{
  const start=native.indexOf('  windows-build:');
  const end=native.indexOf('    runs-on: windows-2022',start);
  const gate=native.slice(start,end);
  assert.match(gate,/github\.event_name == 'workflow_dispatch' && inputs\.feature_scope == ''/);
  assert.match(gate,/needs\.quick\.result == 'success'/);
  assert.doesNotMatch(gate,/github\.event_name == 'push'|github\.event_name != 'pull_request'/);
  assert.doesNotMatch(native,/native_required|reuse_windows_main_proof/);
  assert.match(native,/ctest --test-dir build -C Release --output-on-failure/);
  assert.match(pages,/github\.event\.workflow_run\.conclusion == 'success'/);
});

test('CI-only main commits never schedule unqualified full Chromium or Pages workflow_run',()=>{
  const noVisualChange=[
    '.github/workflows/ui-smoke.yml',
    '.github/workflows/pages-publish.yml',
    '.github/workflows/chat-ci-milestone.yml',
    'scripts/chat_ci_dispatch.mjs',
    'tests/chat_ci_dispatch_contract.test.mjs',
    'tests/ci_workflow_efficiency_test.mjs'
  ];
  for(const path of noVisualChange){
    assert.equal(selected(uiPush,path),false,
      'CI-only file would launch expensive main Chromium and falsely signal Pages: '+path);
    assert.equal(uiPRSelected(path),true,
      'CI-only file must still qualify through cheap PR UI contracts: '+path);
  }
  for(const path of [
    'web/app.js',
    'web/approved-native-bridge.js',
    'site/preview-v2/assets/mixer-native-compressor.js',
    'site/preview-v2/assets/mixer-contextual-buttons.css',
    'tests/pages_wire_first_canonical_main_smoke.py',
    'scripts/build_pages.py'
  ]){
    assert.ok(selected(uiPush,path),'Real GUI/runtime source must retain full main visual gate: '+path);
  }
  assert.match(pages,/github\.event\.workflow_run\.conclusion == 'success'/);
  assert.match(pages,/github\.event\.workflow_run\.event == 'push'/);
});

test('portable Windows preview metadata is written before release ZIP verification, with no unverified extra files',()=>{
  const fieldMark=native.indexOf('- name: Mark unqualified field preview BEFORE independent distribution verification');
  const verify=native.indexOf('- name: Independently verify release ZIP and embedded GUI/engine before upload');
  const upload=native.indexOf('- name: Upload portable Windows field preview');
  assert.ok(fieldMark>=0&&fieldMark<verify&&verify<upload,
    'Exact field-preview provenance must precede final ZIP audit and artifact');
  assert.match(native,/FIELD_PREVIEW_FULL_CTEST_NOT_RUN/);
  assert.match(native,/FIELD_PREVIEW_SOURCE_SHA_MISMATCH/);
  assert.doesNotMatch(native,/FIELD-PREVIEW\.txt/,
    'Unverified sentinel must not be injected into a strict allowlisted distribution');
  assert.match(native,/if: \${{ env.FIELD_PREVIEW == 'true' }}/);
});


test('Vocal Harmony DSP workflow is STRICTLY plugin-owned, including qualification, never unrelated CI', () => {
  const harmony = read('.github/workflows/harmony-fast-dsp.yml');
  const start = harmony.indexOf('    paths:\n');
  const end = harmony.indexOf('\npermissions:', start);
  assert.ok(start >= 0 && end > start, 'Vocal Harmony must have a PR paths filter');
  const paths = [...harmony.slice(start, end).matchAll(/^      - '([^']+)'$/gm)]
    .map(match => match[1]);
  assert.deepEqual(paths, [
    'engine/builtin_fx/Harmony*.h',
    'engine/builtin_fx/ChannelHarmonyProcessor.h',
    'tests/harmony*.cpp',
    'tools/harmony_offline_ab.cpp',
    'scripts/harmony_vocalset_qualification.py',
    'scripts/vocal_harmony_ci_scope.mjs',
    '.github/workflows/harmony-fast-dsp.yml',
    'site/preview-v2/assets/mixer-native-harmony.js',
    'tests/native_harmony_assembly_test.py',
    'tests/approved_native_harmony_smoke.py'
  ], 'Only owned plugin files may start the dedicated Vocal Harmony workflow');

  const selected = file => paths.some(path => globMatches(path, file));
  for (const unrelated of [
    'CMakeLists.txt',
    'engine/player/NativePlayerDeck.h',
    'engine/player/PlayerPitchTempoProcessor.h',
    'src/LiveAudioEngine.h',
    'src/Main.cpp',
    'tests/player_native_decode_test.cpp',
    'tests/player_pitch_tempo_test.cpp',
    'tests/ci_workflow_efficiency_test.mjs',
    'site/preview-v2/assets/arson-player.js',
    'site/preview-v2/assets/mixer-fx-rack.css',
    'site/preview-v2/assets/mixer-contextual-buttons.js',
    'engine/builtin_fx/ChannelCompressorProcessor.h',
    'engine/builtin_fx/ChannelEqProcessor.h',
    'engine/builtin_fx/VocalThrowProcessor.h',
    'scripts/chat_ci_dispatch.mjs',
    'scripts/windows_feature_scope.mjs',
    '.github/workflows/chat-ci-milestone.yml',
    '.github/workflows/p1-windows.yml',
    '.github/workflows/ui-smoke.yml',
    'docs/ARSON_HARMONY_ENGINE_AUDIT_20261108.md'
  ]) {
    assert.equal(selected(unrelated), false, unrelated + ' must NEVER trigger Harmony CI');
    assert.deepEqual(classifyVocalHarmonyChanges([unrelated]),
      {dsp: false, ui: false}, unrelated + ' should consume zero Harmony work');
  }

  for (const file of [
    'engine/builtin_fx/HarmonyDsp.h',
    'engine/builtin_fx/ChannelHarmonyProcessor.h',
    'tests/harmony_dsp_test.cpp',
    'tools/harmony_offline_ab.cpp',
    'scripts/harmony_vocalset_qualification.py',
    'scripts/vocal_harmony_ci_scope.mjs',
    '.github/workflows/harmony-fast-dsp.yml'
  ]) {
    assert.ok(selected(file), file + ' must trigger the Vocal Harmony lane');
    assert.deepEqual(classifyVocalHarmonyChanges([file]),
      {dsp: true, ui: true}, file + ' requires DSP + plugin contract');
  }
  for (const file of [
    'site/preview-v2/assets/mixer-native-harmony.js',
    'tests/native_harmony_assembly_test.py',
    'tests/approved_native_harmony_smoke.py'
  ]) {
    assert.ok(selected(file), file + ' must trigger Vocal Harmony editor checks');
    assert.deepEqual(classifyVocalHarmonyChanges([file]),
      {dsp: false, ui: true}, file + ' must NOT waste DSP CPU');
  }
  assert.deepEqual(classifyVocalHarmonyChanges([
    'engine/player/NativePlayerDeck.h', 'site/preview-v2/assets/arson-player.js'
  ]), {dsp: false, ui: false});
  assert.match(harmony, /needs: scope\n    if: \$\{\{ needs\.scope\.outputs\.dsp == 'true' \}\}/);
  assert.match(harmony, /needs: scope\n    if: \$\{\{ needs\.scope\.outputs\.ui == 'true' \}\}/);
  assert.match(harmony, /git diff --name-only --no-renames/);
  assert.match(harmony, /PR_BEFORE: \$\{\{ github\.event\.before \}\}/);
  assert.match(harmony, /node scripts\/vocal_harmony_ci_scope\.mjs/);
  assert.match(harmony, /python tests\/native_harmony_assembly_test\.py/);
  // The universal GUI PR quick lane must not run Vocal Harmony plugin
  // contract tests and punish unrelated player work.
  const quickUi = ui.slice(0, ui.indexOf('  floating-window-preview:'));
  assert.doesNotMatch(quickUi, /python tests\/native_harmony_assembly_test\.py/);
  assert.doesNotMatch(quickUi, /node --check site\/preview-v2\/assets\/mixer-native-harmony\.js/);
});

test('ImmerSIB P9/P102 automatic CI retains PCM tests but not repeated Windows builds', () => {
  const specs = [
    ['.github/workflows/imersip-p92-single-engine.yml', 'windows'],
    ['.github/workflows/immersib-musical-eq.yml', 'windows-audition']
  ];
  for (const [path, job] of specs) {
    const source = read(path);
    assert.match(source, /pull_request:\n    types: \[/, path);
    assert.match(source, /workflow_dispatch:\n    inputs:\n      expected_sha:/, path);
    assert.match(source, /Verify pinned manual source HEAD/, path);
    assert.match(source, /INVALID_EXACT_SHA/, path);
    assert.match(source, /WRONG_EXACT_SHA/, path);
    const win = source.split('\n  ' + job + ':\n')[1];
    assert.ok(win, 'Missing Windows diagnostic job in ' + path);
    assert.match(win, /if: \$\{\{ github\.event_name == 'workflow_dispatch' \}\}/,
      'Windows CI must not start automatically for every iterative PR');
    assert.doesNotMatch(win, /if: \$\{\{ github\.event_name == 'pull_request' \}\}/);
    assert.match(source, /ref: \$\{\{ inputs\.expected_sha \|\| github\.event\.pull_request\.head\.sha \|\| github\.sha \}\}/);
    assert.match(win, /EXPECTED_SHA: \$\{\{ inputs\.expected_sha \|\| github\.event\.pull_request\.head\.sha \|\| github\.sha \}\}/);
  }
});


test('static GUI promotion independently proves exact full Chromium and preserves native gate',()=>{
  assert.match(pages,/scripts\/promote_approved_gui\.py --out dist-pages/);
  assert.match(read('scripts/build_cloudflare_pages.py'),/run_stage\(env, "scripts\/promote_approved_gui\.py"/);
  execFileSync(process.platform==='win32'?'python':'python3', ['-m','unittest','discover','-s','scripts/tests','-p','test_approved_gui_promotion.py'],{stdio:'inherit'});
});


test('promotion-only main push passes exact static publisher path guard',()=>{
  const guard=pages.split('\n').find(line=>line.trim().startsWith('README.md|'));
  assert.ok(guard,'publisher first-parent path allowlist missing');
  const allowed=guard.trim().replace(/\)$/, '').split('|');
  for(const path of ['.github/workflows/pages-publish.yml','config/approved_gui_promotion.json','scripts/promote_approved_gui.py','scripts/build_cloudflare_pages.py','scripts/tests/test_approved_gui_promotion.py','tests/ci_workflow_efficiency_test.mjs','docs/CLOUDFLARE_PAGES_BUILD.md']) assert.ok(allowed.includes(path),path+' silently skips static publisher');
  for(const path of ['src/Main.cpp','engine/device/AudioContinuityPolicy.h','web/bridge.js','site/preview-v2/index.html']) assert.ok(!allowed.includes(path),path+' must not use deployment-only path');
});

test('portable Reverb regression shares compiled core but runs all six executables',()=>{
  const section=native.split('Reverb-Sis portable wet return / mono fold regression (no JUCE)')[1].split('Reverb-Sis same-runner core CPU A/B')[0];
  assert.equal([...section.matchAll(/third_party\/arsonverb\/src\/Reverb\.cpp/g)].length,1);
  assert.equal([...section.matchAll(/third_party\/arsonverb\/src\/Presets\.cpp/g)].length,1);
  assert.match(section,/flags=\(-std=c\+\+17 -O2 -fno-fast-math/);
  assert.match(section,/g\+\+ "\$\{flags\[@\]\}" -c third_party\/arsonverb\/src\/Reverb\.cpp/);
  assert.match(section,/g\+\+ "\$\{flags\[@\]\}" -c third_party\/arsonverb\/src\/Presets\.cpp/);
  assert.match(section,/test_mix_air\.cpp -o "\$RUNNER_TEMP\/armix-reverb-mix-air"\s+"\$RUNNER_TEMP\/armix-reverb-mix-air"/);
  assert.match(section,/for test in test_sonic_structure test_audio_regression test_stress test_rt60_tail test_angelic_mastering; do/);
  assert.match(section,/g\+\+ "\$\{flags\[@\]\}" "\$\{objects\[@\]\}"[\s\S]*?"\$RUNNER_TEMP\/armix-\$\{test\}"\s+"\$RUNNER_TEMP\/armix-\$\{test\}"/);
});
test('historical Reverb A/B runs if any benchmark input changed or base proof fails',()=>{
  const section=native.split('Reverb-Sis same-runner core CPU A/B (non-gating timing)')[1].split('WaveShell JUCE 8 class-index regression')[0];
  assert.match(section,/BASE_SHA: \$\{\{ github\.event\.pull_request\.base\.sha \}\}/);
  assert.match(section,/git fetch --no-tags --depth=1 origin "\$BASE_SHA"[^\n]*&&\s*git diff --quiet "\$BASE_SHA" HEAD -- third_party\/arsonverb scripts\/benchmark_reverb_sis_ab\.py; then/);
  assert.match(section,/REVERB_AB_NOT_APPLICABLE: exact benchmark inputs unchanged/);
  assert.match(section,/elif \[\[ -f scripts\/benchmark_reverb_sis_ab\.py \]\]; then\s*python scripts\/benchmark_reverb_sis_ab\.py --reference [a-f0-9]{40} --verify-pcm --signature --preserve-signature --anchor --studio --singer --angelic/);
});
test('real VST3 scoped CI caches compiler objects, never skips actual repeated regression',()=>{
  const runtime=read('.github/workflows/runtime-fx-mailbox.yml');
  const real=runtime.split('  real-vst3-worker:')[1];
  assert.match(real,/actions\/cache\/restore@[a-f0-9]{40}/);
  assert.match(real,/Get-FileHash[\s\S]*?SCCACHE_ARCHIVE_DIGEST_MISMATCH/);
  assert.match(real,/-G Ninja[\s\S]*?@launcher/);
  assert.match(real,/CMAKE_CXX_COMPILER_LAUNCHER=\$cache/);
  assert.match(real,/\$env:CMAKE_BUILD_PARALLEL_LEVEL = "\$jobs"/);
  assert.match(real,/--target runtime_vst3_process_test ARMixPluginCatalogTests --parallel \$jobs/);
  assert.match(real,/ctest --test-dir build\/runtime-vst3 -C Release -E NativePluginCatalogScanFolderPersistence --output-on-failure --repeat until-fail:3/);
  assert.match(real,/ctest --test-dir build\/runtime-vst3 -C Release -R NativePluginCatalogScanFolderPersistence --output-on-failure --verbose/);
  assert.ok(real.indexOf('--repeat until-fail:3')<real.indexOf('actions/cache/save@'));
  assert.doesNotMatch(real,/path:.*build\/runtime-vst3/);
});

test('every FIELD native UI source contract has unfiltered fast native coverage',()=>{
  const quick=native.slice(native.indexOf('  quick:\n'),native.indexOf('    name: Windows MSVC / realtime CTest'));
  const field=native.split('$contracts = @(')[1].split('node --test $contracts')[0];
  const files=[...field.matchAll(/'(tests\/[^']+)'/g)].map(m=>m[1]);
  assert.ok(files.length>0);
  const full=new Set(quick.split('\n').filter(l=>/^\s*node --test tests\//.test(l))
    .flatMap(l=>l.trim().split(/\s+/).slice(2)));
  assert.deepEqual(files.filter(f=>!full.has(f)),[],
    'FIELD source contracts must fail on fast native CI before Windows allocation');
});
