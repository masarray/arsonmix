import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { parseReleaseCommand, parsePortCommand, parsePublicPortCommand, trustedReleaseComment, releaseDispatch, portDispatch } from '../scripts/release_ci_dispatch.mjs';

const SHA='a'.repeat(40),TAG='v0.5.0-alpha.2',BRANCH='releases/alpha/'+TAG;
const ev=(body='/arsonmix-release '+TAG+' '+SHA)=>({
  repository:{full_name:'masarray/arsonmix'},issue:{number:450},
  comment:{id:100,body,author_association:'OWNER',user:{login:'masarray'}}
});
function fakeApi({refSha=SHA,comments=[],runs=[],released=false,notesReady=true,notesSize=200,nativeVersion='0.5.0',compareStatus='ahead',compareBehind=0,compareAhead=1,releaseTag=TAG,m9=false,m9Error=""}={}) {
  const calls=[];
  const branch='releases/alpha/'+releaseTag;
  const api=async(path,method='GET',data)=>{
    calls.push({path,method,data});
    if(path==='/git/ref/heads/'+branch)
      return {ref:'refs/heads/'+branch,object:{sha:refSha}};
    if(path==='/compare/main...'+SHA) return {status:compareStatus,behind_by:compareBehind,ahead_by:compareAhead};
    if(path.startsWith('/issues/450/comments'))return comments;
    if(path==='/releases/tags/'+releaseTag){
      if(released)return {tag_name:releaseTag};
      throw Error('GITHUB_API_404');
    }
    if(path==='/contents/docs/releases/'+releaseTag+'.md?ref='+SHA) {
      if(!notesReady)throw Error('GITHUB_API_404');
      return {type:'file',size:notesSize};
    }
    if(path==='/contents/CMakeLists.txt?ref='+SHA)
      return {type:'file',encoding:'base64',content:Buffer.from(
        'project(ARMixConsole VERSION '+nativeVersion+' LANGUAGES C CXX)'
      ).toString('base64')};
    if(path.includes('/runs?event=workflow_dispatch'))return {workflow_runs:runs};
    if(m9){
      const rc='1da5c586e05a8efad5913b85e76fbaecf50b8dba';
      if(path==='/compare/'+rc+'...'+SHA)return {status:'ahead',behind_by:m9Error==='ancestry'?1:0};
      if(path==='/actions/runs/47472682079')return {id:47472682079,
        head_sha:m9Error==='source'?'b'.repeat(40):rc, head_branch:'qualification/m9-beta-windows-rc',
        path:'.github/workflows/m9-integrated-release-readiness.yml',
        repository:{full_name:'masarray/arsonmix'},head_repository:{full_name:'masarray/arsonmix'},
        conclusion:'success'};
      if(path==='/actions/jobs/145524749521')return {id:145524749521,run_id:47472682079,conclusion:'success',
        steps:['Audit exact GUI bytes inside the staged Windows EXE',
          'Build and exercise actual Inno Setup installer and rollback',
          'Native full CTest on the exact RC (reuse configured application tree)',
          'Seal actual installer and Portable to the existing owner recipient'].map(name=>({name,
            conclusion:m9Error==='tests'&&name.includes('CTest')?'skipped':'success'}))};
      if(path==='/actions/artifacts/15913824733')return {id:15913824733,
        expired:m9Error==='artifact',name:'M9-Beta-Windows-Qualification-'+rc,
        digest:'sha256:ffdcec56f98dde73b6db6dced1c725fb415a42ce659cf5b57b3658e7231b6cc4',
        workflow_run:{id:47472682079,head_sha:rc}};
    }
    if(path.endsWith('/dispatches'))return null;
    throw Error('unexpected API path '+path);
  };
  return {calls,api};
}
test('Windows publisher distinguishes absent tag HTTP 404 from auth/error and does not leak gh exit 1',()=>{
  const workflow=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  const first=workflow.split('      - name: Verify release identity and immutable source')[1]
    ?.split(/      - uses: actions\/setup-python@[a-f0-9]{40}/)[0]||'';
  assert.match(first,/Invoke-WebRequest -Method Get -Uri \$releaseUri -SkipHttpErrorCheck/);
  assert.match(first,/\$releaseProbe\.StatusCode -eq 200/);
  assert.match(first,/\$releaseProbe\.StatusCode -ne 404/);
  assert.doesNotMatch(first,/& gh release view/);
  const notes=readFileSync(new URL('../docs/releases/v0.5.0-alpha.4.md',import.meta.url),'utf8');
  assert.match(notes,/^# ArSonMix v0\.5\.0-alpha\.4/m);
  assert.match(notes,/Delete Track/);
  assert.match(notes,/Orbit/);
});

test('Verified release tag is stamped into the native window, not a fake version',()=>{
  const workflow=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  const cmake=readFileSync(new URL('../CMakeLists.txt',import.meta.url),'utf8');
  const chrome=readFileSync(new URL('../src/ArSonWindowChrome.h',import.meta.url),'utf8');
  const configure=workflow.split('      - name: Configure release application')[1]
    ?.split('      - name: Build release application only')[0]||'';
  assert.match(configure, /-DARMIX_RELEASE_TAG="\$env:ARMIX_RELEASE_TAG"/);
  assert.match(configure, /-DARMIX_IMMERSIB_RELEASE_CANDIDATE=ON/);
  assert.match(configure, /-DARMIX_SONKU_APPROVED_P99_MAIN=ON/);
  assert.match(configure, /PUBLIC_SPATIAL_FX_RELEASE_FLAG_MISSING/);
  assert.match(cmake, /set\(ARMIX_RELEASE_TAG "" CACHE STRING/);
  assert.match(cmake, /if\(NOT ARMIX_RELEASE_TAG MATCHES/);
  assert.match(cmake, /ARMIX_RELEASE_TAG_PATTERN/);
  assert.match(cmake, /ARMIX_APP_VERSION "\$\{PROJECT_VERSION\}-dev"/);
  assert.match(cmake, /JUCE_APPLICATION_VERSION_STRING="\$\{ARMIX_APP_VERSION\}"/);
  assert.match(chrome, /juce::String \("v"\) \+ JUCE_APPLICATION_VERSION_STRING/);
  assert.doesNotMatch(chrome, /Version 01\.00/);
  assert.doesNotMatch(cmake, /0\.5\.0-p2/);
});

test('Published Windows alpha may dispatch exactly one authorized Pages refresh',()=>{
  const release=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  const pages=readFileSync(new URL('../.github/workflows/pages-publish.yml',import.meta.url),'utf8');
  assert.match(release,/permissions:\n  contents: read\n/);
  assert.match(release,/publish:[\s\S]*?permissions:\n      contents: write\n      actions: write\n      id-token: write\n      attestations: write/);
  const first=pages.split('  push:')[1]?.split('  workflow_dispatch:')[0]||'';
  assert.ok(first.includes("'.github/workflows/alpha-preview-publish.yml'"));
  assert.ok(first.includes("'tests/release_ci_dispatch_contract.test.mjs'"));
  const gate=pages.split('while IFS= read -r path; do')[1]?.split('esac')[0]||'';
  assert.ok(gate.includes('.github/workflows/alpha-preview-publish.yml'));
  assert.ok(gate.includes('tests/release_ci_dispatch_contract.test.mjs'));
});

test('Only exact owner issue comment is recognized',()=>{
  assert.deepEqual(parseReleaseCommand('/arsonmix-release '+TAG+' '+SHA),{
    tag:TAG,sha:SHA,branch:BRANCH});
  for(const malformed of ['/arsonmix-release '+TAG+' '+SHA+'\nextra',
                           '/arsonmix-release beta '+TAG+' '+SHA,
                           '/arsonmix-release '+TAG+' '+'x'.repeat(40),
                           '/arsonmix-release v0.5.0-alpha.3 '+SHA+' junk'])
    assert.equal(parseReleaseCommand(malformed),null);
  assert.equal(trustedReleaseComment(ev()),true);
  for(const patch of [
    {comment:{id:10,body:'x',author_association:'MEMBER',user:{login:'masarray'}}},
    {issue:{number:449}},
    {issue:{number:450,pull_request:{}}},
    {repository:{full_name:'attacker/fork'}}
  ])assert.equal(trustedReleaseComment({...ev(),...patch}),false);
});
test('One approved comment schedules one exact SHA build',async()=>{
  const x=fakeApi(),out=await releaseDispatch({event:ev(),api:x.api});
  assert.equal(out.kind,'dispatched');
  const dispatch=x.calls.filter(c=>c.method==='POST');
  assert.equal(dispatch.length,1);
  assert.equal(dispatch[0].path,'/actions/workflows/alpha-preview-publish.yml/dispatches');
  assert.deepEqual(dispatch[0].data,{ref:BRANCH,inputs:{release_tag:TAG,expected_sha:SHA}});
});
test('Stale SHA rejects without costly workflow dispatch',async()=>{
  const x=fakeApi({refSha:'b'.repeat(40)});
  await assert.rejects(releaseDispatch({event:ev(),api:x.api}),/RELEASE_STALE_SHA/);
  assert.equal(x.calls.filter(c=>c.method==='POST').length,0);
});
test('Release must include all of current main, not just match a valid release-branch SHA',async()=>{
  // The old public alpha had a valid tag/SHA but omitted newly merged GUI/audio.
  for(const stale of [
    {compareStatus:'behind',compareBehind:63,compareAhead:0},
    {compareStatus:'diverged',compareBehind:2,compareAhead:1},
    {compareStatus:'ahead',compareBehind:1,compareAhead:1},
    {compareStatus:'unknown',compareBehind:0,compareAhead:0}
  ]) {
    const x=fakeApi(stale);
    await assert.rejects(releaseDispatch({event:ev(),api:x.api}),
      /RELEASE_CANDIDATE_MISSING_MAIN_PROGRESS/);
    assert.equal(x.calls.some(t=>t.method==='POST'),false,
      'stale candidate must not allocate the Windows builder');
  }
  const current=fakeApi({compareStatus:'identical',compareBehind:0,compareAhead:0});
  assert.equal((await releaseDispatch({event:ev(),api:current.api})).kind,'dispatched');
  assert.equal(current.calls.filter(t=>t.method==='POST').length,1);
});

test('Duplicate owner comment and already-published tag are no-op',async()=>{
  const comments=[{id:88,body:ev().comment.body,user:{login:'masarray'},author_association:'OWNER'}];
  for(const input of [{comments},{released:true}]){
    const x=fakeApi(input);
    const out=await releaseDispatch({event:ev(),api:x.api});
    assert.equal(out.kind,'skipped');
    assert.equal(x.calls.some(c=>c.method==='POST'),false);
  }
});
test('Already running/successful does not run twice; failed same SHA requires source fix',async()=>{
  for(const entry of [
    {status:'in_progress',conclusion:null},
    {status:'completed',conclusion:'success'}
  ]){
    const x=fakeApi({runs:[{...entry,head_sha:SHA}]});
    assert.equal((await releaseDispatch({event:ev(),api:x.api})).kind,'skipped');
    assert.equal(x.calls.some(c=>c.method==='POST'),false);
  }
  const x=fakeApi({runs:[{status:'completed',conclusion:'failure',head_sha:SHA}]});
  await assert.rejects(releaseDispatch({event:ev(),api:x.api}),/RELEASE_FAILED_SAME_SHA/);
  assert.equal(x.calls.some(c=>c.method==='POST'),false);
});

test('Missing release notes or wrong native version fails before paid Windows dispatch',async()=>{
  for(const [candidate,expected] of [
    [{notesReady:false},/RELEASE_NOTES_MISSING_PRECHECK/],
    [{notesSize:0},/RELEASE_NOTES_EMPTY_PRECHECK/],
    [{nativeVersion:'0.4.9'},/RELEASE_CMAKE_VERSION_PRECHECK/],
  ]) {
    const gate=fakeApi(candidate);
    await assert.rejects(releaseDispatch({event:ev(),api:gate.api}),expected);
    assert.equal(gate.calls.filter(c=>c.method==='POST').length,0);
  }
});

test('Cross-platform command validates OS, source branch and immutable SHA',async()=>{
  const cmd='/arsonmix-port linux feat/juce-linux-host '+SHA;
  assert.deepEqual(parsePortCommand(cmd),
    {platform:'linux',branch:'feat/juce-linux-host',sha:SHA});
  assert.equal(parsePortCommand('/arsonmix-port macos ../private '+SHA),null);
  assert.equal(parsePortCommand('/arsonmix-port windows main '+SHA),null);
  const event=ev(cmd);
  const calls=[];
  const api=async(path,method='GET',data)=>{
    calls.push({path,method,data});
    if(path==='/git/ref/heads/feat/juce-linux-host')
      return {ref:'refs/heads/feat/juce-linux-host',object:{sha:SHA}};
    if(path.startsWith('/issues/450/comments'))return [];
    if(path.includes('/runs?event=workflow_dispatch'))return {workflow_runs:[]};
    if(path.endsWith('/dispatches'))return null;
    throw Error('Unexpected path '+path);
  };
  const r=await portDispatch({event,api});
  assert.equal(r.kind,'dispatched');
  assert.deepEqual(calls.filter(c=>c.method==='POST').map(c=>c.data),[{
    ref:'feat/juce-linux-host',
    inputs:{platform:'linux',source_branch:'feat/juce-linux-host',expected_sha:SHA,release_tag:''}
  }]);
  const dup={...event,comment:{...event.comment,id:102}};
  const prev={...event.comment,id:100};
  const noSecond=await portDispatch({event:dup,api:async(path,method)=>{
    if(path.startsWith('/git/ref/'))return {ref:'refs/heads/feat/juce-linux-host',object:{sha:SHA}};
    if(path.includes('/comments?'))return [prev];
    if(method==='POST')throw Error('Unexpected duplicate expensive build');
  }});
  assert.equal(noSecond.kind,'skipped');
});

test('macOS/Linux public comment is exact-source, owner-only and one OS, never a matrix',async()=>{
  const cmd='/arsonmix-publish macos '+TAG+' '+SHA;
  assert.deepEqual(parsePublicPortCommand(cmd),{
    platform:'macos',tag:TAG,sha:SHA,branch:BRANCH
  });
  assert.equal(parsePublicPortCommand('/arsonmix-publish windows '+TAG+' '+SHA),null);
  assert.equal(parsePublicPortCommand('/arsonmix-publish macos '+TAG+' '+'bad'),null);
  const calls=[];
  const api=async(path,method='GET',data)=>{
    calls.push({path,method,data});
    if(path==='/git/ref/heads/'+BRANCH)return {ref:'refs/heads/'+BRANCH,object:{sha:SHA}};
    if(path.startsWith('/issues/450/comments?'))return [];
    if(path==='/releases/tags/'+TAG)return {tag_name:TAG,target_commitish:SHA,draft:false,
      assets:[{name:'ArSonMix-'+TAG+'-Windows-x64-Setup.exe',state:'uploaded'}]};
    if(path.includes('/runs?event=workflow_dispatch'))return {workflow_runs:[]};
    if(path.endsWith('/dispatches'))return null;
    throw Error('Unexpected API '+path);
  };
  const result=await portDispatch({event:ev(cmd),api});
  assert.equal(result.kind,'dispatched');
  assert.deepEqual(calls.filter(c=>c.method==='POST').map(c=>c.data),[{
    ref:BRANCH,
    inputs:{platform:'macos',source_branch:BRANCH,expected_sha:SHA,release_tag:TAG}
  }]);
});

test('Public OS publishing rejects SHA mismatch, missing Windows, duplicate and active run',async()=>{
  const cmd='/arsonmix-publish linux '+TAG+' '+SHA;
  for(const fixture of [
    {release:{tag_name:TAG,target_commitish:'b'.repeat(40),assets:[]},message:/PORT_RELEASE_SOURCE_SHA_MISMATCH/},
    {release:{tag_name:TAG,target_commitish:SHA,assets:[]},message:/PORT_WINDOWS_ASSET_MISSING/},
    {release:{tag_name:TAG,target_commitish:SHA,immutable:true,assets:[]},message:/PORT_IMMUTABLE_RELEASE_CANNOT_APPEND/},
  ]){
    const calls=[];
    const api=async(path,method='GET',data)=>{
      calls.push({path,method,data});
      if(path.startsWith('/git/ref/'))return {ref:'refs/heads/'+BRANCH,object:{sha:SHA}};
      if(path.startsWith('/issues/450/comments?'))return [];
      if(path==='/releases/tags/'+TAG)return fixture.release;
      throw Error('unexpected '+path);
    };
    await assert.rejects(portDispatch({event:ev(cmd),api}),fixture.message);
    assert.equal(calls.filter(c=>c.method==='POST').length,0);
  }
  const release={tag_name:TAG,target_commitish:SHA,draft:false,assets:[
    {name:'ArSonMix-'+TAG+'-Windows-x64-Setup.exe',state:'uploaded'}]};
  for(const run of [{head_sha:SHA,status:'in_progress',display_title:'Port linux '+TAG+' '+SHA},
                    {head_sha:SHA,status:'completed',conclusion:'success',display_title:'Port linux '+TAG+' '+SHA}]){
    const calls=[];
    const api=async(path,method='GET',data)=>{
      calls.push({path,method,data});
      if(path.startsWith('/git/ref/'))return {ref:'refs/heads/'+BRANCH,object:{sha:SHA}};
      if(path.startsWith('/issues/450/comments?'))return [];
      if(path==='/releases/tags/'+TAG)return release;
      if(path.includes('/runs?event=workflow_dispatch'))return {workflow_runs:[run]};
      throw Error('Unexpected '+path);
    };
    assert.equal((await portDispatch({event:ev(cmd),api})).kind,'skipped');
    assert.equal(calls.filter(c=>c.method==='POST').length,0);
  }
});

test('qualification and public publication are distinct milestones at the same exact OS/SHA', async()=>{
  const publish='/arsonmix-publish macos '+TAG+' '+SHA;
  const qualification='/arsonmix-port macos '+BRANCH+' '+SHA;
  const baseRun={head_sha:SHA,status:'completed',conclusion:'success'};
  for(const [command,history,mode] of [
    [publish, [{...baseRun,display_title:'Port macos QUALIFY '+SHA}],TAG],
    [qualification,[{...baseRun,display_title:'Port macos '+TAG+' '+SHA}],'']
  ]){
    const calls=[];
    const api=async(path,method='GET',data)=>{
      calls.push({path,method,data});
      if(path==='/git/ref/heads/'+BRANCH)
        return {ref:'refs/heads/'+BRANCH,object:{sha:SHA}};
      if(path.startsWith('/issues/450/comments?'))return [];
      if(path==='/releases/tags/'+TAG)
        return {tag_name:TAG,target_commitish:SHA,draft:false,assets:[
          {name:'ArSonMix-'+TAG+'-Windows-x64-Setup.exe',state:'uploaded'}]};
      if(path.includes('/runs?event=workflow_dispatch'))
        return {workflow_runs:history};
      if(path.endsWith('/dispatches'))return null;
      throw Error('Unexpected route '+path);
    };
    const result=await portDispatch({event:ev(command),api});
    assert.equal(result.kind,'dispatched');
    const dispatches=calls.filter(x=>x.method==='POST');
    assert.equal(dispatches.length,1);
    assert.equal(dispatches[0].data.inputs.release_tag,mode);
  }
});

test('Public port workflow includes no commercial signing or push-triggered build',()=>{
  const workflow=readFileSync(new URL('../.github/workflows/crossplatform-native-qualification.yml',import.meta.url),'utf8');
  assert.match(workflow,/workflow_dispatch:/);
  assert.doesNotMatch(workflow,/\n  push:/);
  assert.doesNotMatch(workflow,/\n  schedule:/);
  assert.doesNotMatch(workflow,/\n\s+matrix:/);
  assert.match(workflow,/bash "scripts\/package_native_\$PLATFORM.sh"/);
  assert.match(workflow,/gh release upload "\$TAG"/);
  assert.match(workflow,/SHA256SUMS-macOS.txt/);
  assert.match(workflow,/SHA256SUMS-Linux.txt/);
});

test('Windows alpha builds only the pinned application and validates release assets',()=>{
  const workflow=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  assert.match(workflow,/-DBUILD_TESTING=OFF/);
  assert.match(workflow,/cmake --build build --config Release --parallel 2 --target ARMixConsole/);
  const alphaConfigure=workflow.split('      - name: Configure release application')[1]
    ?.split('      - name: Build release application only')[0]||'';
  assert.match(alphaConfigure,/if: env.ARMIX_M9_PUBLIC_BETA != '1'/);
  assert.doesNotMatch(alphaConfigure,/ctest --test-dir|Fast GUI, FactoryFX and Windows packaging contracts/);
  const betaSuite=workflow.split('      - name: Verify public Windows Beta native test suite')[1]
    ?.split('      - name: Package exact-SHA portable native mixer')[0]||'';
  assert.match(betaSuite,/env\.ARMIX_BROWSER_BETA != '1' && \(env\.ARMIX_M9_PUBLIC_BETA == '1'/);
  assert.match(betaSuite,/ctest --test-dir build -C Release --output-on-failure --no-tests=error/);
  assert.match(workflow,/verify_native_windows_artifact\.ps1/);
  assert.match(workflow,/build_verify_windows_installer\.ps1/);
  const publish=workflow.split('      - name: Publish verified GitHub prerelease and its Windows binaries')[1]
    ?.split('      - name: Refresh official landing catalog')[0]||'';
  assert.match(publish,/Release branch advanced during qualification/);
  assert.doesNotMatch(publish,/refs\/heads\/main|RELEASE_MISSING_LATEST_MAIN_PROGRESS/);
  assert.ok(publish.indexOf('git ls-remote') < publish.indexOf('gh release create'));
});

test('Windows public release ZIP is a verifiable wrapper of the same exact Inno EXE',()=>{
  const publish=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  assert.match(publish,/Windows-x64-Setup\.zip/);
  assert.match(publish,/Compress-Archive -LiteralPath \$releasedExe -DestinationPath \$releasedZip/);
  assert.match(publish,/python scripts\/verify_release_setup_zip\.py --exe \$releasedExe --zip \$releasedZip/);
  assert.match(publish,/Installer ZIP failed byte-for-byte verification/);
  assert.match(publish,/\$count=if\(\$env:ARMIX_BROWSER_BETA -ceq '1'\)\{4\}else\{3\}/);
  assert.match(publish,/if \(\$assets.Count -ne \$count\)/);
  assert.match(publish,/\$expectedCount = if \(\$tag -cin @\('v0\.5\.0-beta\.4','v0\.5\.0-beta\.5','v0\.5\.0-beta\.6'\)\) \{ 7 \} elseif \(\$tag -ceq 'v0\.5\.0-beta\.3'\) \{ 10 \} elseif \(\$isM9Beta -or \$tag -ceq 'v0\.5\.0-beta\.2'\) \{ 9 \} else \{ 8 \}/);
  assert.match(publish,/if \(\$assets.Count -ne \$expectedCount\)/);
  assert.match(publish,/SHA256SUMS\.txt/);
});

test('verified Windows release refreshes GitHub and optional Cloudflare static catalogs after publication',()=>{
  const workflow=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  const published=workflow.indexOf('Publish verified GitHub prerelease and its Windows binaries');
  const githubRefresh=workflow.indexOf('Refresh official landing catalog after publishing real verified binaries');
  const cloudflareRefresh=workflow.indexOf('Refresh Cloudflare Pages after verified public release');
  assert.ok(published>=0 && githubRefresh>published && cloudflareRefresh>githubRefresh);
  assert.match(workflow,/gh workflow run pages-publish\.yml/);
  assert.match(workflow,/secrets\.ARSONMIX_CLOUDFLARE_PAGES_DEPLOY_HOOK/);
  assert.match(workflow,/Host -ne "api\.cloudflare\.com"/);
  assert.match(workflow,/\/client\/v4\/pages\/webhooks\/deploy_hooks\//);
  assert.match(workflow,/CLOUDFLARE_PAGES_REDEPLOY_ACCEPTED/);
  assert.match(workflow,/CLOUDFLARE_PAGES_DEPLOY_HOOK_NOT_CONFIGURED/);
  assert.match(workflow,/CLOUDFLARE_PAGES_DEPLOY_HOOK_FAILED/);
  assert.match(workflow,/if \(\[string\]::IsNullOrWhiteSpace\(\$env:CF_PAGES_DEPLOY_HOOK\)\)/);
  assert.match(workflow,/Invoke-WebRequest -Method Post -Uri \$uri/);
  assert.doesNotMatch(workflow,/Write-(?:Host|Warning)\s+\$env:CF_PAGES_DEPLOY_HOOK/);
});


test("Alpha.33 Windows public release requires the exact three FactoryFX",()=>{
  const workflow=readFileSync(new URL("../.github/workflows/alpha-preview-publish.yml",import.meta.url),"utf8");
  const preflight=workflow.indexOf("factoryfx_release_bundle.py preflight --lock config/factoryfx-approved-releases.json --require three");
  assert.ok(preflight>=0 && preflight<workflow.indexOf("Configure release application"));
  assert.match(workflow,/factoryfx_release_bundle\.py stage --lock config\/factoryfx-approved-releases\.json --output dist --require three/);
  assert.match(workflow,/factoryfx_release_bundle\.py verify --lock config\/factoryfx-approved-releases\.json --output dist --require three/);
  assert.doesNotMatch(workflow,/factoryfx_release_bundle\.py stage[^\n]*--best-effort/);
});

test('first Windows Beta requires current main, pinned RC evidence and real owner command',async()=>{
  const beta='v0.5.0-beta.1', event=ev('/arsonmix-release '+beta+' '+SHA);
  for(const tag of ['v0.5.0-beta.0','v0.5.0-beta.7','v0.5.0-rc.1'])
    assert.equal(parseReleaseCommand('/arsonmix-release '+tag+' '+SHA),null);
  const valid=fakeApi({releaseTag:beta,m9:true});
  assert.equal((await releaseDispatch({event,api:valid.api})).kind,'dispatched');
  const posts=valid.calls.filter(c=>c.method==='POST');
  assert.equal(posts.length,1);
  assert.deepEqual(posts[0].data,{ref:'releases/alpha/'+beta,inputs:{release_tag:beta,expected_sha:SHA}});
  for(const m9Error of ['ancestry','source','tests','artifact']){
    const check=fakeApi({releaseTag:beta,m9:true,m9Error});
    await assert.rejects(releaseDispatch({event,api:check.api}),/M9_/);
    assert.equal(check.calls.some(c=>c.method==='POST'),false);
  }
});

test('current GUI and immutable first Windows Beta GUI are qualified on separate scopes',()=>{
  const quick=readFileSync('.github/workflows/release-contracts.yml','utf8');
  const publisher=readFileSync('.github/workflows/alpha-preview-publish.yml','utf8');
  assert.match(quick,/build_approved_native_gui\.py --out "\$RUNNER_TEMP\/current-approved-gui"/);
  assert.match(quick,/CURRENT_APPROVED_GUI_INVENTORY_OK.*gui_resource_checks/);
  assert.doesNotMatch(quick,/verify_m9_mixer_gui\.py "\$RUNNER_TEMP\/current-approved-gui"/);
  assert.match(quick,/git diff --quiet "\$CHANGE_BASE" HEAD -- scripts\/verify_m9_mixer_gui\.py/);
  assert.match(quick,/needed=true/);
  assert.match(quick,/ref: 403ec857ebc080299a4d43a591425f0b36fa28bd/);
  assert.match(quick,/verify_m9_mixer_gui\.py "\$RUNNER_TEMP\/m9-historical-gui"/);
  assert.match(publisher,/ref: d25ac4856387c819454c7d83ec05dd455aae9821/);
  assert.match(publisher,/ARMIX_M9_GUI_REFERENCE_SOURCE=\$PWD\/m9-field-gui-reference/);
});

test('Windows WebView Beta.2 requires exact accepted artifact before owner dispatch',async()=>{
  const tag='v0.5.0-beta.2', event=ev('/arsonmix-release '+tag+' '+SHA);
  const mock=fakeApi({releaseTag:tag});
  const accepted='30d588fc03f8e4fe86281c7fe5b8b7df8bb3bda6';
  const artifact={
    id:15962078976, expired:false, name:'ArSonMix-WebView-FullFX-Portable-'+accepted,
    digest:'sha256:117b54bdcb01fdfdc2d6a4148ca83bebe46a98d80154596e086421c10bbe10a8',
    workflow_run:{id:47590238965, head_sha:accepted},
  };
  const api=(proof)=>(path,...args)=>path==='/actions/artifacts/15962078976'
    ?Promise.resolve(proof):mock.api(path,...args);
  await assert.rejects(releaseDispatch({event,api:api({...artifact,expired:true})}),/WEBVIEW_OWNER_FIELD/);
  await assert.rejects(releaseDispatch({event,api:api({...artifact,digest:'sha256:'+'0'.repeat(64)})}),/WEBVIEW_OWNER_FIELD/);
  assert.equal(mock.calls.some(c=>c.method==='POST'),false);
  assert.equal((await releaseDispatch({event,api:api(artifact)})).kind,'dispatched');
  assert.deepEqual(mock.calls.find(c=>c.method==='POST').data,
    {ref:'releases/alpha/'+tag,inputs:{release_tag:tag,expected_sha:SHA}});
});


test('Browser Beta qualifies once and promotion reuses only the exact successful run',async()=>{
  const tag='v0.5.0-beta.3', base='/arsonmix-release '+tag+' '+SHA;
  const initial=fakeApi({releaseTag:tag});
  assert.equal((await releaseDispatch({event:ev(base),api:initial.api})).kind,'dispatched');
  assert.equal(initial.calls.find(x=>x.method==='POST').data.inputs.promote_run,undefined);
  const run={id:123456,head_sha:SHA,display_title:'ArSonMix '+tag+' QUALIFY '+SHA,conclusion:'success'};
  const promotion=fakeApi({releaseTag:tag,runs:[run],compareStatus:'diverged',compareBehind:1,
    comments:[{...ev(base).comment,id:90}]});
  assert.equal((await releaseDispatch({event:ev(base+' 123456'),api:promotion.api})).kind,'dispatched');
  assert.equal(promotion.calls.find(x=>x.method==='POST').data.inputs.promote_run,'123456');
  assert.ok(!promotion.calls.some(x=>x.path.startsWith('/compare/')));
  const wrong=fakeApi({releaseTag:tag,runs:[{...run,head_sha:'b'.repeat(40)}]});
  await assert.rejects(releaseDispatch({event:ev(base+' 123456'),api:wrong.api}),/EXACT_SUCCESSFUL_QUALIFICATION/);
  assert.equal(wrong.calls.some(x=>x.method==='POST'),false);
  assert.equal(parseReleaseCommand('/arsonmix-release v0.5.0-beta.2 '+SHA+' 123456'),null);
  const wf=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  assert.match(wf,/inputs\.promote_run == '' \|\| inputs\.setup_only\)\s+runs-on: windows-2022/);
  assert.match(wf,/gh api .*\/actions\/runs\/\$CANDIDATE_RUN/);
  assert.match(wf,/WEBVIEW_GENUINE_\$\{baseline\}_UPGRADE_PASS/);
});

test('Windows release runs mixer and Browser in parallel, then verifies only same-run transfers',()=>{
  const file=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  const job=(name,next)=>file.split(`\n  ${name}:\n`)[1]?.split(`\n  ${next}:\n`)[0]||'';
  const mixer=job('alpha','browser'), browser=job('browser','package'), pack=job('package','publish'), publish=file.split('\n  publish:\n')[1];
  assert.ok(mixer&&browser&&pack&&publish);
  assert.doesNotMatch(mixer,/^    needs:/m);
  assert.doesNotMatch(browser,/^    needs:/m);
  assert.match(browser,/release_tag == 'v0\.5\.0-beta\.3' \|\| inputs\.release_tag == 'v0\.5\.0-beta\.4' \|\| inputs\.release_tag == 'v0\.5\.0-beta\.5' \|\| inputs\.release_tag == 'v0\.5\.0-beta\.6'\) && inputs\.promote_run == ''/);
  assert.match(mixer,/Copy-Item -LiteralPath build\/CMakeCache\.txt -Destination mixer-stage\/build\/CMakeCache\.txt/);
  assert.doesNotMatch(mixer,/browse[r_-]+workspace_smoke\.exe/i);
  assert.match(browser,/cef-windows-x64-sdk-\$\{\{ env\.CEF_SDK_SHA256 \}\}/);
  assert.match(browser,/Pinned CEF download mismatch/);
  assert.match(browser,/browser_workspace_smoke\.exe/);
  assert.match(pack,/needs: \[alpha, browser\]/);
  assert.match(pack,/needs\.browser\.result == 'success'/);
  assert.match(pack,/needs\.browser\.result == 'skipped'/);
  assert.match(pack,/name: \$\{\{ needs\.alpha\.outputs\.artifact_name \}\}/);
  assert.match(pack,/name: \$\{\{ needs\.browser\.outputs\.artifact_name \}\}/);
  assert.doesNotMatch(pack,/run-id:|workflow:|cmake --build/);
  assert.match(pack,/Get-FileHash -LiteralPath \$archive -Algorithm SHA256/);
  assert.match(pack,/Qualified mixer EXE identity mismatch/);
  assert.match(pack,/repository: masarray\/antivals\s+ref: 91fc3db70b5ba1d628a1979965f3864937f241d0\s+path: av-source\s+sparse-checkout: \/LICENSE/);
  assert.match(browser,/name: Extract the verified CEF SDK\s+timeout-minutes: 8/);
  assert.match(browser,/name: Configure and compile the pinned Browser worker\s+timeout-minutes: 24/);
  assert.match(pack,/verify_browser_runtime_tree\.py --root browser-stage --sha \$env:EXPECTED_SHA/);
  assert.match(pack,/WEBVIEW_GENUINE_\$\{baseline\}_ROLLBACK_PASS/);
  assert.match(pack,/name: windows-release-\$\{\{ inputs\.expected_sha \}\}/);
  assert.match(publish,/needs\.package\.result == 'success'/);
  assert.match(publish,/inputs\.promote_run != '' && needs\.alpha\.result == 'skipped' && needs\.package\.result == 'skipped'/);
  assert.match(publish,/run-id: \$\{\{ inputs\.promote_run \}\}/);
});

test('Browser Beta.3 delivers verified CEF in Setup while keeping Portable split', () => {
  const source=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  const installer=readFileSync(new URL('../scripts/build_verify_windows_installer.ps1',import.meta.url),'utf8');
  assert.doesNotMatch(source+installer,/DetachedBrowserRuntime/);
  assert.match(source,/build_verify_windows_installer\.ps1 -OutputDir dist -InstallerOutput installer-output @portableUpdater/);
  assert.match(source,/prepare_split_browser_delivery\.py/);
  assert.match(installer,/Browser-enabled WebView beta requires the verified offline runtime in Setup/);
  assert.match(installer,/DBundledBrowserRuntime=1/);
  assert.match(installer,/Assert-InstalledBrowserRuntime "fresh-install"/);
  assert.match(installer,/Assert-InstalledBrowserRuntime "in-place-upgrade"/);
  assert.match(installer,/200MB-4KB/);
  const setup=readFileSync(new URL('../installer/ArSonMix.iss',import.meta.url),'utf8');
  assert.match(setup,/#ifdef BundledBrowserRuntime[^#]*Compression=lzma2\/ultra64/);
});

test('Setup-only builds one offline installer and does not qualify or publish it',()=>{
  const wf=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  const setup=wf.split('      - name: Build one offline Windows Setup')[1]
    .split('      - name: Qualify real M9 public installer migration and rollback')[0];
  assert.match(wf,/\$buildTests = if \(\$env:ARMIX_BROWSER_BETA -ceq '1'\) \{ 'OFF' \}/);
  assert.match(wf,/!cancelled\(\) && !inputs\.setup_only && github\.repository/);
  assert.match(setup,/-BuildOnly/);
  assert.match(setup,/path: installer-output\/ArSonMix-.*-Windows-x64-Setup\.exe/);
  assert.doesNotMatch(setup,/\.zip|stage_browser_split|--include-portable-updater|INSTALLER_PROVENANCE/);
  const installer=readFileSync(new URL('../scripts/build_verify_windows_installer.ps1',import.meta.url),'utf8');
  const setupResult=installer.indexOf('if($BuildOnly){');
  assert.ok(setupResult > installer.indexOf('prepare_vbcable_package.ps1'));
  assert.ok(setupResult > installer.indexOf('/DBundledBrowserRuntime=1'));
  assert.ok(setupResult < installer.indexOf('$start=Start-Process -FilePath $setup'));
  assert.match(installer.slice(setupResult,setupResult+220),/\breturn\b/);
});

test('Browser RC exposes a single Setup built without CTest, promotion reuses the same bytes',()=>{
  const wf=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  const rc=wf.split('      - name: Upload the one exact Setup.exe for RC testing')[1]
    .split('      - name: Transfer verified candidate to isolated publisher')[0];
  assert.match(rc,/path: release\/ArSonMix-.*-Windows-x64-Setup\.exe/);
  assert.doesNotMatch(rc,/\.zip|Compress-Archive|cmake|ctest/);
  const publish=wf.split('\n  publish:\n')[1];
  assert.doesNotMatch(publish,/cmake --build|ctest --test-dir|ISCC/);
  const portable=readFileSync(new URL('../.github/workflows/p1-windows.yml',import.meta.url),'utf8');
  assert.match(portable,/^name: Fast Build Portable/m);
  assert.match(portable,/field_preview:\n[^\n]+\n\s+type: boolean\n\s+required: false\n\s+default: true/);
});

test('CMake WebView release profiles match the CI testing mode without relaxing source identity',()=>{
  const cmake=readFileSync(new URL('../CMakeLists.txt',import.meta.url),'utf8');
  const start=cmake.indexOf('set(browser_public_ref ');
  assert.ok(start > 0);
  const guard=cmake.slice(start, cmake.indexOf('foreach(feature',start));
  assert.match(guard,/\(ARMIX_RELEASE_TAG STREQUAL "v0\.5\.0-beta\.2" AND NOT BUILD_TESTING\) OR/);
  assert.equal(guard.match(/NOT BUILD_TESTING/g)?.length,1);
  for(const env of ['GITHUB_WORKFLOW_REF','GITHUB_SHA','GITHUB_REF','GITHUB_REPOSITORY','FIELD_PREVIEW'])
    assert.ok(guard.includes(env),env);
});

test('Beta.4 qualifies and promotes one Setup without duplicate distribution archives',()=>{
  const wf=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  assert.equal(parseReleaseCommand('/arsonmix-release v0.5.0-beta.4 '+SHA+' 123456')?.promoteRun,'123456');
  const assets=wf.split('      - name: Create release assets with checksums')[1];
  assert.match(assets,/beta\.4','v0\.5\.0-beta\.5','v0\.5\.0-beta\.6'\)\) \{[\s\S]*SHA256SUMS\.txt[\s\S]*exit 0\s+\}/);
  assert.match(assets,/env\.ARMIX_BROWSER_BETA == '1' && inputs\.release_tag != 'v0\.5\.0-beta\.4' && inputs\.release_tag != 'v0\.5\.0-beta\.5'/);
  assert.match(wf,/name: Verify the exact successful Windows qualification run/);
});

test('Beta.5 and Beta.6 reuse Setup-only publication and require actual CEF text proof',()=>{
  const wf=readFileSync(new URL('../.github/workflows/alpha-preview-publish.yml',import.meta.url),'utf8');
  for(const tag of ['v0.5.0-beta.5','v0.5.0-beta.6']) {
    const request=parseReleaseCommand('/arsonmix-release '+tag+' '+SHA+' 123456');
    assert.equal(request?.promoteRun,'123456');
    assert.equal(request?.branch,'releases/alpha/'+tag);
  }
  assert.match(wf,/keyboardTextExactlyOnce -ne \$true/);
  assert.match(wf,/BROWSER_KEYBOARD_TEXT_EXACTLY_ONCE_PASS/);
});


test('Beta14 native preview targets the exact published tag, not a moving product head',async()=>{
  const sha='143f15feff70b3a5f2502fc5002f3ea939635e61',tag='v0.5.0-beta.14';
  assert.equal(parsePublicPortCommand('/arsonmix-publish linux '+tag+' '+SHA),null);
  const calls=[];
  const event=ev('/arsonmix-publish linux '+tag+' '+sha);
  const api=async(path,method='GET',data)=>{
    calls.push({path,method,data});
    if(path==='/git/ref/tags/'+tag)return {object:{type:'commit',sha}};
    if(path.startsWith('/issues/450/comments'))return [];
    if(path==='/releases/tags/'+tag)return {tag_name:tag,target_commitish:sha,draft:false,immutable:false,assets:[{name:'ArSonMix-'+tag+'-Windows-x64-Setup.exe',state:'uploaded'}]};
    if(path.includes('/native-beta14-port-publish.yml/runs?'))return {workflow_runs:[]};
    if(path==='/actions/workflows/native-beta14-port-publish.yml/dispatches')return null;
    throw Error(path);
  };
  assert.equal((await portDispatch({event,api})).kind,'dispatched');
  assert.deepEqual(calls.at(-1).data,{ref:'main',inputs:{platform:'linux'}});
  const wf=readFileSync(new URL('../.github/workflows/native-beta14-port-publish.yml',import.meta.url),'utf8');
  assert.match(wf,/needs: \[native, linux-runtime\]/);
  assert.match(wf,/needs\.linux-runtime\.result == 'success'/);
  assert.match(wf,/native-beta14-port/);
  assert.doesNotMatch(wf,/--clobber|ARMIX_RELEASE_TAG=/);
});


test('Beta14 native macOS retry requires new reviewed orchestration and previous actual failure',async()=>{
  const sha='143f15feff70b3a5f2502fc5002f3ea939635e61',tag='v0.5.0-beta.14',retry='b'.repeat(40),old='a'.repeat(40);
  const body='/arsonmix-publish macos '+tag+' '+sha;
  const event=ev(body+' retry '+retry);
  const run={head_sha:old,display_title:'Beta14 native port macos 143f15fe',status:'completed',conclusion:'failure'};
  const calls=[];
  const makeApi=(runs,main=retry,assets=[])=>async(path,method='GET',data)=>{
    calls.push({path,method,data});
    if(path==='/git/ref/tags/'+tag)return {object:{type:'commit',sha}};
    if(path==='/git/ref/heads/main')return {object:{sha:main}};
    if(path.startsWith('/issues/450/comments'))return [{id:event.comment.id-1,user:{login:'masarray'},author_association:'OWNER',body}];
    if(path==='/releases/tags/'+tag)return {tag_name:tag,target_commitish:sha,draft:false,immutable:false,assets:[{name:'ArSonMix-'+tag+'-Windows-x64-Setup.exe',state:'uploaded'},...assets]};
    if(path.includes('/native-beta14-port-publish.yml/runs?'))return {workflow_runs:runs};
    if(path==='/actions/workflows/native-beta14-port-publish.yml/dispatches')return null;
    throw Error(path);
  };
  assert.equal((await portDispatch({event,api:makeApi([run])})).kind,'dispatched');
  assert.deepEqual(calls.at(-1).data,{ref:'main',inputs:{platform:'macos',retry_orchestration_sha:retry}});
  await assert.rejects(portDispatch({event,api:makeApi([run],old)}),/STALE_ORCHESTRATION/);
  await assert.rejects(portDispatch({event,api:makeApi([])}),/REQUIRES_FAILED_ATTEMPT/);
  await assert.rejects(portDispatch({event,api:makeApi([{...run,head_sha:retry}])}),/REQUIRES_CHANGED_ORCHESTRATION/);
  assert.equal((await portDispatch({event,api:makeApi([{...run,status:'in_progress'}])})).kind,'skipped');
  assert.equal((await portDispatch({event,api:makeApi([{...run,conclusion:'success'}])})).kind,'skipped');
  assert.equal((await portDispatch({event,api:makeApi([run],retry,[{name:'ArSonMix-'+tag+'-macOS-universal.dmg',state:'uploaded'}])})).kind,'skipped');
});


test('Beta16 native preview targets the exact published tag, not a moving product head',async()=>{
  const sha='9f619e1419e548d98a4c67534086774663fbe596',tag='v0.5.0-beta.16';
  assert.equal(parsePublicPortCommand('/arsonmix-publish linux '+tag+' '+SHA),null);
  const calls=[];
  const event=ev('/arsonmix-publish linux '+tag+' '+sha);
  const api=async(path,method='GET',data)=>{
    calls.push({path,method,data});
    if(path==='/git/ref/tags/'+tag)return {object:{type:'commit',sha}};
    if(path.startsWith('/issues/450/comments'))return [];
    if(path==='/releases/tags/'+tag)return {tag_name:tag,target_commitish:sha,draft:false,immutable:false,assets:[{name:'ArSonMix-'+tag+'-Windows-x64-Setup.exe',state:'uploaded',digest:'sha256:1cb305762221574ac5d38d6b351a3e8d64de97988695251b34423393d364dec5'}]};
    if(path.includes('/native-beta16-port-publish.yml/runs?'))return {workflow_runs:[]};
    if(path==='/actions/workflows/native-beta16-port-publish.yml/dispatches')return null;
    throw Error(path);
  };
  await assert.rejects(portDispatch({event,api:async(path,...args)=>{const r=await api(path,...args); if(path.startsWith('/releases/tags/'))r.assets[0].digest='sha256:'+'0'.repeat(64); return r;}}),/PORT_WINDOWS_ASSET_MISSING/);
  assert.equal((await portDispatch({event,api})).kind,'dispatched');
  assert.deepEqual(calls.at(-1).data,{ref:'main',inputs:{platform:'linux'}});
  const wf=readFileSync(new URL('../.github/workflows/native-beta16-port-publish.yml',import.meta.url),'utf8');
  assert.match(wf,/needs: \[native, linux-runtime\]/);
  assert.match(wf,/needs\.linux-runtime\.result == 'success'/);
  assert.match(wf,/native-beta16-port/);
  assert.doesNotMatch(wf,/--clobber|ARMIX_RELEASE_TAG=/);
});


test('Beta16 native macOS retry requires new reviewed orchestration and previous actual failure',async()=>{
  const sha='9f619e1419e548d98a4c67534086774663fbe596',tag='v0.5.0-beta.16',retry='b'.repeat(40),old='a'.repeat(40);
  const body='/arsonmix-publish macos '+tag+' '+sha;
  const event=ev(body+' retry '+retry);
  const run={head_sha:old,display_title:'Beta16 native port macos 9f619e14',status:'completed',conclusion:'failure'};
  const calls=[];
  const makeApi=(runs,main=retry,assets=[])=>async(path,method='GET',data)=>{
    calls.push({path,method,data});
    if(path==='/git/ref/tags/'+tag)return {object:{type:'commit',sha}};
    if(path==='/git/ref/heads/main')return {object:{sha:main}};
    if(path.startsWith('/issues/450/comments'))return [{id:event.comment.id-1,user:{login:'masarray'},author_association:'OWNER',body}];
    if(path==='/releases/tags/'+tag)return {tag_name:tag,target_commitish:sha,draft:false,immutable:false,assets:[{name:'ArSonMix-'+tag+'-Windows-x64-Setup.exe',state:'uploaded',digest:'sha256:1cb305762221574ac5d38d6b351a3e8d64de97988695251b34423393d364dec5'},...assets]};
    if(path.includes('/native-beta16-port-publish.yml/runs?'))return {workflow_runs:runs};
    if(path==='/actions/workflows/native-beta16-port-publish.yml/dispatches')return null;
    throw Error(path);
  };
  assert.equal((await portDispatch({event,api:makeApi([run])})).kind,'dispatched');
  assert.deepEqual(calls.at(-1).data,{ref:'main',inputs:{platform:'macos',retry_orchestration_sha:retry}});
  await assert.rejects(portDispatch({event,api:makeApi([run],old)}),/STALE_ORCHESTRATION/);
  await assert.rejects(portDispatch({event,api:makeApi([])}),/REQUIRES_FAILED_ATTEMPT/);
  await assert.rejects(portDispatch({event,api:makeApi([{...run,head_sha:retry}])}),/REQUIRES_CHANGED_ORCHESTRATION/);
  assert.equal((await portDispatch({event,api:makeApi([{...run,status:'in_progress'}])})).kind,'skipped');
  assert.equal((await portDispatch({event,api:makeApi([{...run,conclusion:'success'}])})).kind,'skipped');
  assert.equal((await portDispatch({event,api:makeApi([run],retry,[{name:'ArSonMix-'+tag+'-macOS-universal.dmg',state:'uploaded',digest:'sha256:1cb305762221574ac5d38d6b351a3e8d64de97988695251b34423393d364dec5'}])})).kind,'skipped');
});


test('Beta17 port-only publication requires canonical corrected source and intact Beta16 Windows', async()=>{
  const sha='4105366b03eb4f3070d473c81cc837e4d79c35d4',tag='v0.5.0-beta.17',main='a'.repeat(40);
  assert.equal(parsePublicPortCommand('/arsonmix-publish linux '+tag+' '+SHA),null);
  const calls=[];
  const event=ev('/arsonmix-publish linux '+tag+' '+sha);
  const makeApi=(valid=true,windows=true)=>async(path,method='GET',data)=>{
    calls.push({path,method,data});
    if(path==='/git/ref/heads/main')return {object:{sha:main}};
    if(path==='/compare/'+sha+'...'+main)return {status:valid?'ahead':'diverged',behind_by:valid?0:1};
    if(path.startsWith('/issues/450/comments'))return [];
    if(path==='/releases/tags/v0.5.0-beta.16')return {target_commitish:'9f619e1419e548d98a4c67534086774663fbe596',draft:false,assets:[{name:'ArSonMix-v0.5.0-beta.16-Windows-x64-Setup.exe',state:'uploaded',digest:windows?'sha256:1cb305762221574ac5d38d6b351a3e8d64de97988695251b34423393d364dec5':'sha256:'+'0'.repeat(64)}]};
    if(path==='/releases/tags/'+tag)throw Error('GITHUB_API_404');
    if(path.includes('/native-beta17-port-publish.yml/runs?'))return {workflow_runs:[]};
    if(path==='/actions/workflows/native-beta17-port-publish.yml/dispatches')return null;
    throw Error(path);
  };
  await assert.rejects(portDispatch({event,api:makeApi(false)}),/PORT_SOURCE_NOT_CANONICAL/);
  await assert.rejects(portDispatch({event,api:makeApi(true,false)}),/PORT_WINDOWS_BASELINE_MISMATCH/);
  assert.equal((await portDispatch({event,api:makeApi()})).kind,'dispatched');
  assert.deepEqual(calls.at(-1).data,{ref:'main',inputs:{platform:'linux'}});
  const wf=readFileSync(new URL('../.github/workflows/native-beta17-port-publish.yml',import.meta.url),'utf8');
  assert.match(wf,/needs: \[native, linux-runtime\]/);
  assert.match(wf,/inputs\.platform == 'macos' && 'macos-15-intel'/);
  assert.match(wf,/CMAKE_OSX_ARCHITECTURES=arm64;x86_64/);
  assert.match(wf,/--prerelease --latest=false/);
  assert.doesNotMatch(wf,/--clobber|ARMIX_RELEASE_TAG=/);
});

test('Beta18 native publication is append-only after exact canonical Windows with custody', async()=>{
  const sha='e69d917573330e4532c0375e8d79beec0e539538',tag='v0.5.0-beta.18',main='a'.repeat(40),digest='sha256:f616d9eba73d0399a98cad716a883a21af2569e32c6787fe96afa8e28675e62f';
  assert.equal(parsePublicPortCommand('/arsonmix-publish linux '+tag+' '+SHA),null);
  const event=ev('/arsonmix-publish linux '+tag+' '+sha),calls=[];
  const assets=[{name:'ArSonMix-'+tag+'-Windows-x64-Setup.exe',state:'uploaded',digest,size:200000000},...['CORRESPONDING_SOURCE.json','INSTALLER_PROVENANCE.json','NATIVE_INSTALLER_MIGRATION.json','RELEASE_CUSTODY.json','SHA256SUMS.txt'].map(name=>({name,state:'uploaded',digest:'sha256:'+'1'.repeat(64),size:250}))];
  const makeApi=(opts={})=>async(path,method='GET',data)=>{
    calls.push({path,method,data});
    if(path==='/git/ref/tags/'+tag)return {object:{type:'commit',sha:opts.wrongTag?SHA:sha}};
    if(path==='/git/ref/heads/main')return {object:{sha:main}};
    if(path==='/compare/'+sha+'...'+main)return {status:opts.diverged?'diverged':'ahead',behind_by:opts.diverged?1:0};
    if(path.startsWith('/issues/450/comments'))return [];
    if(path==='/releases/tags/'+tag){if(opts.missing)throw Error('GITHUB_API_404');return {tag_name:tag,target_commitish:sha,draft:false,prerelease:true,immutable:false,assets:opts.assets||assets};}
    if(path.includes('/native-beta18-port-publish.yml/runs?'))return {workflow_runs:opts.runs||[]};
    if(path==='/actions/workflows/native-beta18-port-publish.yml/dispatches')return null;
    throw Error(path);
  };
  await assert.rejects(portDispatch({event,api:makeApi({wrongTag:true})}),/PORT_STALE_TAG/);
  await assert.rejects(portDispatch({event,api:makeApi({diverged:true})}),/PORT_SOURCE_NOT_CANONICAL/);
  await assert.rejects(portDispatch({event,api:makeApi({missing:true})}),/PORT_WINDOWS_RELEASE_REQUIRED/);
  await assert.rejects(portDispatch({event,api:makeApi({assets:assets.slice(0,-1)})}),/PORT_WINDOWS_BETA18_CUSTODY_MISSING/);
  await assert.rejects(portDispatch({event,api:makeApi({assets:[{...assets[0],digest:'sha256:'+'0'.repeat(64)},...assets.slice(1)]})}),/PORT_WINDOWS_BETA18_CUSTODY_MISSING/);
  assert.equal((await portDispatch({event,api:makeApi({assets:[...assets,{name:'ArSonMix-'+tag+'-Linux-x86_64.tar.gz'}]})})).kind,'skipped');
  assert.equal((await portDispatch({event,api:makeApi({runs:[{head_sha:main,display_title:'Beta18 native port linux e69d9175',status:'in_progress'}]})})).kind,'skipped');
  assert.equal((await portDispatch({event,api:makeApi()})).kind,'dispatched');
  assert.deepEqual(calls.at(-1).data,{ref:'main',inputs:{platform:'linux'}});
  const wf=readFileSync(new URL('../.github/workflows/native-beta18-port-publish.yml',import.meta.url),'utf8');
  assert.match(wf,/needs: \[native, linux-runtime\]/);
  assert.match(wf,/inputs\.platform == 'macos' && 'macos-15-intel'/);
  assert.match(wf,/CMAKE_OSX_ARCHITECTURES=arm64;x86_64/);
  assert.match(wf,/for prior in before\['assets'\]:/);
  assert.match(wf,/gh release upload "\$TAG" dist\/\*/);
  assert.doesNotMatch(wf,/--clobber|ARMIX_RELEASE_TAG=|gh release create /);
});

test('Beta19 native publication is append-only after exact canonical Windows with custody', async()=>{
  const sha='f84d8953051905c51b3686507a317512fe02f84f',tag='v0.5.0-beta.19',main='a'.repeat(40),digest='sha256:db43f944e24be6a0285aded4bcb2ea5fe15806eb853f484aaf314c96931770bc';
  assert.equal(parsePublicPortCommand('/arsonmix-publish linux '+tag+' '+SHA),null);
  const event=ev('/arsonmix-publish linux '+tag+' '+sha),calls=[];
  const assets=[{name:'ArSonMix-'+tag+'-Windows-x64-Setup.exe',state:'uploaded',digest,size:200000000},...['CORRESPONDING_SOURCE.json','INSTALLER_PROVENANCE.json','NATIVE_INSTALLER_MIGRATION.json','RELEASE_CUSTODY.json','SHA256SUMS.txt'].map(name=>({name,state:'uploaded',digest:'sha256:'+'1'.repeat(64),size:250}))];
  const makeApi=(opts={})=>async(path,method='GET',data)=>{
    calls.push({path,method,data});
    if(path==='/git/ref/tags/'+tag)return {object:{type:'commit',sha:opts.wrongTag?SHA:sha}};
    if(path==='/git/ref/heads/main')return {object:{sha:main}};
    if(path==='/compare/'+sha+'...'+main)return {status:opts.diverged?'diverged':'ahead',behind_by:opts.diverged?1:0};
    if(path.startsWith('/issues/450/comments'))return [];
    if(path==='/releases/tags/'+tag){if(opts.missing)throw Error('GITHUB_API_404');return {tag_name:tag,target_commitish:sha,draft:false,prerelease:true,immutable:false,assets:opts.assets||assets};}
    if(path.includes('/native-beta19-port-publish.yml/runs?'))return {workflow_runs:opts.runs||[]};
    if(path==='/actions/workflows/native-beta19-port-publish.yml/dispatches')return null;
    throw Error(path);
  };
  await assert.rejects(portDispatch({event,api:makeApi({wrongTag:true})}),/PORT_STALE_TAG/);
  await assert.rejects(portDispatch({event,api:makeApi({diverged:true})}),/PORT_SOURCE_NOT_CANONICAL/);
  await assert.rejects(portDispatch({event,api:makeApi({missing:true})}),/PORT_WINDOWS_RELEASE_REQUIRED/);
  await assert.rejects(portDispatch({event,api:makeApi({assets:assets.slice(0,-1)})}),/PORT_WINDOWS_BETA19_CUSTODY_MISSING/);
  await assert.rejects(portDispatch({event,api:makeApi({assets:[{...assets[0],digest:'sha256:'+'0'.repeat(64)},...assets.slice(1)]})}),/PORT_WINDOWS_BETA19_CUSTODY_MISSING/);
  assert.equal((await portDispatch({event,api:makeApi({assets:[...assets,{name:'ArSonMix-'+tag+'-Linux-x86_64.tar.gz'}]})})).kind,'skipped');
  assert.equal((await portDispatch({event,api:makeApi({runs:[{head_sha:main,display_title:'Beta19 native port linux f84d8953',status:'in_progress'}]})})).kind,'skipped');
  assert.equal((await portDispatch({event,api:makeApi()})).kind,'dispatched');
  assert.deepEqual(calls.at(-1).data,{ref:'main',inputs:{platform:'linux'}});
  const wf=readFileSync(new URL('../.github/workflows/native-beta19-port-publish.yml',import.meta.url),'utf8');
  assert.match(wf,/needs: \[native, linux-runtime\]/);
  assert.match(wf,/inputs\.platform == 'macos' && 'macos-15-intel'/);
  assert.match(wf,/CMAKE_OSX_ARCHITECTURES=arm64;x86_64/);
  assert.match(wf,/for prior in before\['assets'\]:/);
  assert.match(wf,/gh release upload "\$TAG" dist\/\*/);
  assert.doesNotMatch(wf,/--clobber|ARMIX_RELEASE_TAG=|gh release create /);
});


test('Beta20 native publication is append-only after exact canonical Windows with custody', async()=>{
  const sha='e097954190fc27fc5e437200efc12c635c8e9d0a',tag='v0.5.0-beta.20',main='a'.repeat(40),digest='sha256:9170df7bf2026ad09a697aaa7b73db5cd0eb7d5b1aea46001e76f97de1f937d0';
  assert.equal(parsePublicPortCommand('/arsonmix-publish linux '+tag+' '+SHA),null);
  const event=ev('/arsonmix-publish linux '+tag+' '+sha),calls=[];
  const assets=[{name:'ArSonMix-'+tag+'-Windows-x64-Setup.exe',state:'uploaded',digest,size:200000000},...['CORRESPONDING_SOURCE.json','INSTALLER_PROVENANCE.json','NATIVE_INSTALLER_MIGRATION.json','RELEASE_CUSTODY.json','SHA256SUMS.txt'].map(name=>({name,state:'uploaded',digest:'sha256:'+'1'.repeat(64),size:250}))];
  const makeApi=(opts={})=>async(path,method='GET',data)=>{
    calls.push({path,method,data});
    if(path==='/git/ref/tags/'+tag)return {object:{type:'commit',sha:opts.wrongTag?SHA:sha}};
    if(path==='/git/ref/heads/main')return {object:{sha:main}};
    if(path==='/compare/'+sha+'...'+main)return {status:opts.diverged?'diverged':'ahead',behind_by:opts.diverged?1:0};
    if(path.startsWith('/issues/450/comments'))return [];
    if(path==='/releases/tags/'+tag){if(opts.missing)throw Error('GITHUB_API_404');return {tag_name:tag,target_commitish:sha,draft:false,prerelease:true,immutable:false,assets:opts.assets||assets};}
    if(path.includes('/native-beta20-port-publish.yml/runs?'))return {workflow_runs:opts.runs||[]};
    if(path==='/actions/workflows/native-beta20-port-publish.yml/dispatches')return null;
    throw Error(path);
  };
  await assert.rejects(portDispatch({event,api:makeApi({wrongTag:true})}),/PORT_STALE_TAG/);
  await assert.rejects(portDispatch({event,api:makeApi({diverged:true})}),/PORT_SOURCE_NOT_CANONICAL/);
  await assert.rejects(portDispatch({event,api:makeApi({missing:true})}),/PORT_WINDOWS_RELEASE_REQUIRED/);
  await assert.rejects(portDispatch({event,api:makeApi({assets:assets.slice(0,-1)})}),/PORT_WINDOWS_BETA20_CUSTODY_MISSING/);
  await assert.rejects(portDispatch({event,api:makeApi({assets:[{...assets[0],digest:'sha256:'+'0'.repeat(64)},...assets.slice(1)]})}),/PORT_WINDOWS_BETA20_CUSTODY_MISSING/);
  assert.equal((await portDispatch({event,api:makeApi({assets:[...assets,{name:'ArSonMix-'+tag+'-Linux-x86_64.tar.gz'}]})})).kind,'skipped');
  assert.equal((await portDispatch({event,api:makeApi({runs:[{head_sha:main,display_title:'Beta20 native port linux e0979541',status:'in_progress'}]})})).kind,'skipped');
  assert.equal((await portDispatch({event,api:makeApi()})).kind,'dispatched');
  assert.deepEqual(calls.at(-1).data,{ref:'main',inputs:{platform:'linux'}});
  const macEvent=ev('/arsonmix-publish macos '+tag+' '+sha);
  const macRetry=ev('/arsonmix-publish macos '+tag+' '+sha+' retry '+main);
  const timeoutRun={head_sha:'b'.repeat(40),display_title:'Beta20 native port macos e0979541',status:'completed',conclusion:'cancelled'};
  await assert.rejects(portDispatch({event:macEvent,api:makeApi({runs:[timeoutRun]})}),/PORT_FAILED_SAME_SHA_REQUIRES_FIX_NOT_RETRY/);
  assert.equal((await portDispatch({event:macRetry,api:makeApi({runs:[timeoutRun]})})).kind,'dispatched');
  assert.deepEqual(calls.at(-1).data,{ref:'main',inputs:{platform:'macos',retry_orchestration_sha:main}});
  await assert.rejects(portDispatch({event:macRetry,api:makeApi({runs:[{...timeoutRun,head_sha:main}]})}),/PORT_RETRY_REQUIRES_CHANGED_ORCHESTRATION/);
  assert.equal((await portDispatch({event:macRetry,api:makeApi({runs:[{...timeoutRun,status:'in_progress'}]})})).kind,'skipped');
  assert.equal((await portDispatch({event:macRetry,api:makeApi({assets:[...assets,{name:'ArSonMix-'+tag+'-macOS-universal.dmg'}],runs:[timeoutRun]})})).kind,'skipped');
  await assert.rejects(portDispatch({event:ev('/arsonmix-publish linux '+tag+' '+sha+' retry '+main),api:makeApi({runs:[{...timeoutRun,display_title:'Beta20 native port linux e0979541'}]})}),/PORT_RETRY_REQUIRES_FAILED_ATTEMPT/);
  const wf=readFileSync(new URL('../.github/workflows/native-beta20-port-publish.yml',import.meta.url),'utf8');
  assert.match(wf,/needs: \[native, linux-runtime\]/);
  assert.match(wf,/inputs\.platform == 'macos' && 'macos-15-intel'/);
  assert.match(wf,/CMAKE_OSX_ARCHITECTURES=arm64;x86_64/);
  assert.match(wf,/for prior in before\['assets'\]:/);
  assert.match(wf,/gh release upload "\$TAG" dist\/\*/);
  assert.doesNotMatch(wf,/--clobber|ARMIX_RELEASE_TAG=|gh release create /);
});
