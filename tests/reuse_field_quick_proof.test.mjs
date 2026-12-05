// SPDX-License-Identifier: AGPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {reuseFieldQuickProof} from '../scripts/reuse_field_quick_proof.mjs';
import {requiredLanes} from '../scripts/required_pr_merge_gate.mjs';
const source='a'.repeat(40), workflowSource='b'.repeat(40), recipe='c'.repeat(40);
const repo={id:765,full_name:'masarray/arsonmix'};
const date='2026-12-05T00:00:00Z';
const workflow='.github/workflows/p1-windows.yml';
const passed={status:'completed',conclusion:'success'};
function fixture({pr={},run={},otherRuns=[],prRecipe=recipe,job={},steps,overrides={},current}={}) {
  const pull={number:15,state:'open',created_at:date,base:{ref:'main',repo},
              head:{sha:source,ref:'feature',repo},...pr};
  const fullRun={id:750,run_attempt:2,path:workflow+'@refs/pull/15/merge',
    head_branch:'feature',head_sha:source,repository:repo,head_repository:repo,
    event:'pull_request',created_at:date,...passed,...run};
  let reads=0;
  const api=async path=>{
    if(path==='/pulls/15')return (++reads===2&&current)||pull;
    if(path.endsWith('?ref='+source))return {type:'file',sha:prRecipe};
    if(path.endsWith('?ref='+workflowSource))return {type:'file',sha:recipe};
    if(path.startsWith('/actions/workflows/'))return {total_count:1+otherRuns.length,workflow_runs:[fullRun,...otherRuns],...overrides};
    if(path==='/actions/runs/'+fullRun.id+'/attempts/'+fullRun.run_attempt+'/jobs?per_page=100'){
      const j={name:'Fast native contracts (no Windows / JUCE checkout)',...passed,
        steps:steps??[{name:'Catch broken native UI / CI contracts before a paid Windows runner',...passed}],...job};
      return {total_count:1,jobs:[j]};
    }
    throw Error(path);
  };
  return {api,source,workflowSource,number:15,ref:'refs/heads/main'};
}
test('private FIELD can reuse exact same-repo PR fast recipe and latest successful attempt',async()=>{
  assert.deepEqual(await reuseFieldQuickProof(fixture()),{pr:15,source,run:750,attempt:2,recipe});
});
test('REF, SHA, owner, PR, and workflow mismatches fail closed',async()=>{
 for(const f of [
   {...fixture(),ref:'refs/heads/untrusted'},{...fixture(),source:'main'},fixture({pr:{state:'closed'}}),
   fixture({pr:{head:{ref:'feature',sha:source,repo:{id:42,full_name:'fork'}}}}),
   fixture({prRecipe:'f'.repeat(40)}),fixture({run:{path:'.github/workflows/other.yml'}}),
   fixture({run:{head_sha:'f'.repeat(40)}}),fixture({run:{event:'workflow_dispatch'}})
 ]) assert.equal(await reuseFieldQuickProof(f),null);
});
test('failed, pending, incomplete, rerun, and moved-source evidence cannot skip',async()=>{
 const newer={
   id:760,run_attempt:1,path:workflow,head_branch:'feature',head_sha:source,
   repository:repo,head_repository:repo,event:'pull_request',created_at:date,status:'in_progress'
 };
 for(const f of [
   fixture({otherRuns:[newer]}),fixture({run:{conclusion:'cancelled'}}),fixture({job:{conclusion:'skipped'}}),
   fixture({steps:[]}),fixture({overrides:{total_count:99}}),fixture({run:{run_attempt:0}}),
   fixture({current:{number:15,state:'open',head:{sha:'f'.repeat(40),repo},base:{ref:'main',repo}}})
 ]) assert.equal(await reuseFieldQuickProof(f),null);
});
test('workflow consumes proof only for private FIELD and publishes no release evidence',()=>{
 const s=readFileSync(new URL('../.github/workflows/p1-windows.yml',import.meta.url),'utf8');
 const section=s.slice(s.indexOf('  field_quick_proof:'),s.indexOf('  quick:'));
 assert.match(section,/workflow_dispatch.*refs\/heads\/main.*inputs\.field_preview && !inputs\.package_fat/);
 assert.match(section,/ref: \$\{\{ github\.sha/);
 assert.match(section,/actions: read/);
 assert.match(s,/needs\.quick\.result == 'skipped' && needs\.field_quick_proof\.result == 'success'/);
 assert.match(s,/inputs\.field_preview && !inputs\.package_fat/);
 assert.doesNotMatch(section,/attestations: write|statuses: write|contents: write/);
});
test('the verifier and required gate require mandatory quick checks, never full Windows',()=>{
 for(const file of ['scripts/reuse_field_quick_proof.mjs','tests/reuse_field_quick_proof.test.mjs',
     'scripts/required_pr_merge_gate.mjs','tests/required_pr_merge_gate.test.mjs']){
   const got=requiredLanes([file]);
   assert.equal(got.nativeFast,true,file);
   assert.equal(got.nativeFull,false,file);
 }
});

test('Reverb core remains mandatory when inputs changed, with exact-only unrelated skip',()=>{
 const s=readFileSync(new URL('../.github/workflows/p1-windows.yml',import.meta.url),'utf8');
 const section=s.slice(s.indexOf('- name: Reverb-Sis portable wet return'),s.indexOf('- name: Reverb-Sis same-runner'));
 assert.match(section,/git fetch --no-tags --depth=1 origin "\$CHANGE_BASE".*&&/);
 assert.match(section,/git diff --quiet "\$CHANGE_BASE" HEAD -- third_party\/arsonverb/);
 assert.match(section,/VocalReverbProcessor\.h engine\/builtin_fx\/ReverbSisFactoryPrograms\.h/);
 assert.match(section,/test_sonic_structure test_audio_regression test_stress test_rt60_tail/);
 assert.equal(requiredLanes(['third_party/arsonverb/src/Reverb.cpp']).nativeFast,true);
 assert.equal(requiredLanes(['third_party/arsonverb/src/Reverb.cpp']).nativeFull,false);
});
