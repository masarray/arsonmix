// SPDX-License-Identifier: AGPL-3.0-only
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { test } from 'node:test';

const root = fileURLToPath(new URL('..', import.meta.url));
const profile = path.join(root, 'cmake/NativeWindowsPublicProfile.cmake').replaceAll('\\', '/');
const cache = path.join(root, 'cmake/NativeWindowsPublicCache.cmake').replaceAll('\\', '/');
const sha = '0123456789abcdef0123456789abcdef01234567';
const tag = 'v0.5.0-beta.7';
const ref = 'refs/heads/releases/alpha/' + tag;
const env = { ...process.env, GITHUB_ACTIONS: 'true', GITHUB_EVENT_NAME: 'workflow_dispatch',
  GITHUB_REPOSITORY: 'masarray/arsonmix', GITHUB_REF: ref, GITHUB_SHA: sha,
  GITHUB_WORKFLOW_REF: 'masarray/arsonmix/.github/workflows/alpha-preview-publish.yml@' + ref,
  FIELD_PREVIEW: '' };

function run(script = '', changes = {}, tagOverride = tag) {
  const dir = mkdtempSync(path.join(tmpdir(), 'armix-native-profile-'));
  try {
    const file = path.join(dir, 'profile.cmake');
    writeFileSync(file, [
      'cmake_minimum_required(VERSION 3.22)',
      'set(WIN32 ON)', 'set(MSVC ON)', 'set(CMAKE_SIZEOF_VOID_P 8)',
      'set(CMAKE_GENERATOR_PLATFORM x64)', 'set(ARMIX_RELEASE_TAG ' + tagOverride + ')',
      'include("' + cache + '")', script,
      'armix_check_native_windows_public_context("' + sha + '")'
    ].join('\n'));
    const result = spawnSync('cmake', ['-P', file], { env: { ...env, ...changes }, encoding: 'utf8' });
    assert.ifError(result.error);
    return result;
  } finally { rmSync(dir, { recursive: true, force: true }); }
}

test('Native beta.7 has a separate version fence; while Beta.6 retains its existing fence', () => {
  const source = readFileSync(path.join(root, 'CMakeLists.txt'), 'utf8');
  const publisher = readFileSync(path.join(root, '.github/workflows/alpha-preview-publish.yml'), 'utf8');
  const contract = readFileSync(profile, 'utf8');
  assert.match(source, /elseif\(ARMIX_RELEASE_TAG STREQUAL ARMIX_NATIVE_WINDOWS_PUBLIC_TAG\)\s*armix_check_native_windows_public_context/);
  assert.match(source, /elseif\(ARMIX_RELEASE_TAG MATCHES "\^v0\[\.\]5\[\.\]0-beta\[\.\]\[23456\]\$"\)/);
  assert.match(publisher, /v0\.5\.0-beta\.6/);
  assert.match(contract, /ARMIX_NATIVE_HARMONY_V2_CANDIDATE/);
  assert.match(contract, /ARMIX_NATIVE_WEBVIEW_FREE/);
});

test('CMake accepts only the exact native release context and required product inventory', () => {
  const accepted = run();
  assert.equal(accepted.status, 0, accepted.stderr);
  for (const [desc, script, changes, override, expected] of [
    ['private FIELD', '', { FIELD_PREVIEW: 'true' }],
    ['different SHA', '', { GITHUB_SHA: 'f'.repeat(40) }],
    ['different workflow', '', { GITHUB_WORKFLOW_REF: 'unexpected@' + ref }],
    ['PR dispatch', '', { GITHUB_EVENT_NAME: 'pull_request' }],
    ['old Beta.6 tag', '', {}, 'v0.5.0-beta.6'],
    ['wrong architecture', 'set(CMAKE_GENERATOR_PLATFORM Win32)', {}],
    ['missing Harmony', 'set(ARMIX_NATIVE_HARMONY_V2_CANDIDATE OFF)', {}, tag, /requires ARMIX_NATIVE_HARMONY_V2_CANDIDATE/],
    ['missing Multiband', 'set(ARMIX_NATIVE_MULTIBAND_CANDIDATE OFF)', {}, tag, /requires ARMIX_NATIVE_MULTIBAND_CANDIDATE/],
    ['private OPTIC', 'set(ARMIX_NATIVE_OPTIC_CANDIDATE ON)', {}, tag, /excludes ARMIX_NATIVE_OPTIC_CANDIDATE/],
    ['research flag', 'set(ARMIX_SONKU_EXPERIMENTAL_TEST ON CACHE BOOL "")', {}, tag, /excludes research option/],
  ]) {
    const result = run(script, changes, override);
    assert.notEqual(result.status, 0, desc);
    assert.match(result.stderr, expected ?? /exact protected Windows publisher context/, desc);
  }
});

test('read-only Native Beta.7 RC shares product flags and cannot use a public tag', () => {
  const dir = mkdtempSync(path.join(tmpdir(), 'armix-native-rc-'));
  try {
    const file = path.join(dir, 'rc.cmake');
    const candidate = { ...env, GITHUB_EVENT_NAME: 'pull_request',
      GITHUB_HEAD_REF: 'qualification/native-windows-beta7', GITHUB_BASE_REF: 'main',
      GITHUB_WORKFLOW_REF: 'masarray/arsonmix/.github/workflows/native-mixer-hardware.yml@refs/pull/1100/merge',
      ARMIX_NATIVE_BETA7_RC: 'true', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.7', EXPECTED_SOURCE_SHA: sha };
    function configure(changes = {}, override = '') {
      writeFileSync(file, ['cmake_minimum_required(VERSION 3.22)',
        'set(WIN32 ON)', 'set(MSVC ON)', 'set(CMAKE_SIZEOF_VOID_P 8)',
        'set(CMAKE_GENERATOR_PLATFORM x64)', 'include("' + cache + '")',
        override, 'armix_check_native_windows_rc_context("' + sha + '")'].join('\n'));
      const result = spawnSync('cmake', ['-P', file], {env: {...candidate, ...changes}, encoding: 'utf8'});
      assert.ifError(result.error);
      return result;
    }
    let result = configure();
    assert.equal(result.status, 0, result.stderr);
    assert.equal(configure({GITHUB_HEAD_REF:'qualification/native-windows-beta8', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.8'}).status, 0);
    assert.equal(configure({GITHUB_HEAD_REF:'qualification/native-windows-beta9', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.9'}).status, 0);
    assert.equal(configure({GITHUB_HEAD_REF:'qualification/native-windows-beta10', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.10'}).status, 0);
    assert.equal(configure({GITHUB_HEAD_REF:'qualification/native-windows-beta11', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.11'}).status, 0);
    assert.equal(configure({GITHUB_HEAD_REF:'qualification/native-windows-beta12', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.12'}).status, 0);
    assert.equal(configure({GITHUB_HEAD_REF:'qualification/native-windows-beta13', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.13'}).status, 0);
    assert.equal(configure({GITHUB_HEAD_REF:'qualification/native-windows-beta14', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.14'}).status, 0);
    assert.equal(configure({GITHUB_HEAD_REF:'qualification/native-windows-beta15', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.15'}).status, 0);
    assert.equal(configure({GITHUB_HEAD_REF:'qualification/native-windows-beta16', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.16'}).status, 0);
    assert.equal(configure({GITHUB_HEAD_REF:'qualification/native-windows-beta18', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.18'}).status, 0);
    assert.equal(configure({GITHUB_HEAD_REF:'qualification/native-windows-beta19', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.19'}).status, 0);
    assert.equal(configure({GITHUB_HEAD_REF:'qualification/native-windows-beta20', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.20'}).status, 0);
    for (const [changes, override] of [
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta19', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.18'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta21', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.21'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta20', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.19'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta20', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.20'}, 'set(ARMIX_ARSONLINK_LAN_DEV ON)'],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta19', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.19'}, 'set(ARMIX_ARSONLINK_LAN_DEV ON)'],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta9', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.8'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta10', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.9'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta11', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.10'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta12', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.11'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta14', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.13'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta14', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.14'}, 'set(ARMIX_ARSONLINK_LAN_DEV ON)'],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta15', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.14'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta15', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.15'}, 'set(ARMIX_ARSONLINK_LAN_DEV ON)'],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta16', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.15'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta16', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.16'}, 'set(ARMIX_ARSONLINK_LAN_DEV ON)'],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta18', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.16'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta17', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.17'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta18', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.18'}, 'set(ARMIX_ARSONLINK_LAN_DEV ON)'],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta13', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.12'}, ''],
      [{GITHUB_HEAD_REF:'qualification/native-windows-beta13', ARMIX_NATIVE_RC_VERSION:'0.5.0-beta.13'}, 'set(ARMIX_ARSONLINK_LAN_DEV ON)'],
      [{GITHUB_WORKFLOW_REF: env.GITHUB_WORKFLOW_REF}, ''],
      [{GITHUB_HEAD_REF: 'feature/untrusted'}, ''],
      [{GITHUB_HEAD_REF: 'qualification/native-windows-beta8'}, ''],
      [{ARMIX_NATIVE_RC_VERSION: '0.5.0-beta.8'}, ''],
      [{EXPECTED_SOURCE_SHA: 'f'.repeat(40)}, ''],
      [{FIELD_PREVIEW: 'true'}, ''],
      [{}, 'set(ARMIX_RELEASE_TAG v0.5.0-beta.7)'],
      [{}, 'set(ARMIX_NATIVE_HARMONY_V2_CANDIDATE OFF)'],
      [{}, 'set(ARMIX_NATIVE_MULTIBAND_CANDIDATE OFF)'],
      [{}, 'set(ARMIX_NATIVE_OPTIC_CANDIDATE ON)']
    ]) assert.notEqual(configure(changes, override).status, 0);
    const w = readFileSync(path.join(root, '.github/workflows/native-mixer-hardware.yml'), 'utf8');
    assert.match(w,/github\.event\.pull_request\.head\.repo\.full_name == github\.repository && github\.base_ref == 'main' && \(github\.head_ref == 'qualification\/native-windows-beta7'/);
    assert.match(w,/\[native-windows-beta\$\{beta\}-rc\]/);
    assert.match(w,/permissions:\s+contents: read/);
    assert.doesNotMatch(w,/gh release|contents: write|deploy-pages/);
  } finally { rmSync(dir, {recursive:true, force:true}); }
});
