import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {reusableMainWindowsProof} from '../scripts/reuse_windows_main_proof.mjs';
const before='a'.repeat(40),head='b'.repeat(40),source='c'.repeat(40),tree='d'.repeat(40);
const execution='e'.repeat(40),recipe='f'.repeat(40),id=1432648251,n=1072;
const t=Date.parse('2026-12-05T05:55:00Z');
const steps=[
  'Verify exact source SHA before native CTest / optional FAT ZIP',
  'Configure Windows x64',
  'Verify exact ONE approved /preview/ GUI CMake bundle',
  'Build executable and native RT tests',
  'Run full realtime CTest (release or nativeFull)'
];
const pass={status:'completed',conclusion:'success'};
const repo={id,full_name:'masarray/arsonmix'};
const event={repository:repo,ref:'refs/heads/main',before,after:head,forced:false,created:false,deleted:false};
function fixture(opts={}){
  const pr={number:n,merged:true,merged_at:'2026-12-05T05:54:00Z',
    merge_commit_sha:head,created_at:'2026-12-05T04:55:00Z',base:{ref:'main',repo},head:{sha:source,repo}};
  const run={id:47482291885,run_attempt:2,path:'.github/workflows/p1-windows.yml',
    event:'workflow_dispatch',display_title:'ArSonMix FAT PR'+n+' '+source,head_sha:execution,
    head_branch:'main',updated_at:'2026-12-05T05:53:00Z',repository:repo,head_repository:repo,...pass,...opts.run};
  const job={name:'Windows MSVC / realtime CTest',...pass,
    steps:steps.map((name,i)=>({name,...pass,...(i===4?opts.ctest:{})})),...opts.job};
  const calls=[];
  async function api(path){
    calls.push(path);
    if(path==='/git/commits/'+head)return {sha:head,tree:{sha:tree},
      parents:(opts.parents??[before,source]).map(sha=>({sha}))};
    if(path==='/commits/'+head+'/pulls?per_page=100')return opts.associations??[pr];
    if(path==='/pulls/'+n)return {...pr,...opts.pr};
    if(path==='/git/commits/'+source)return {sha:source,tree:{sha:opts.tree??tree}};
    if(path.startsWith('/actions/workflows/p1-windows.yml/runs?'))
      return {total_count:2,workflow_runs:opts.runs?.(run)??[run]};
    if(path==='/contents/.github/workflows/p1-windows.yml?ref='+execution)
      return {type:'file',sha:opts.recipe??recipe};
    if(path==='/contents/.github/workflows/p1-windows.yml?ref='+head)return {type:'file',sha:recipe};
    if(path==='/actions/runs/'+run.id+'/attempts/'+run.run_attempt+'/jobs?per_page=100')
      return {jobs:opts.duplicateJob?[job,job]:[job]};
    throw Error('Unexpected route '+path);
  }
  return {calls,execute:e=>reusableMainWindowsProof({event:e??event,api,now:t})};
}
test('reuse one completed FAT test for an identical merged tree and trusted recipe',async()=>{
  const f=fixture();
  assert.deepEqual(await f.execute(),{type:'tree-identical-native-proof',pr:n,source,tree,run:47482291885});
  assert.ok(f.calls.some(p=>p.endsWith('/attempts/2/jobs?per_page=100')));
  assert.ok(await fixture({parents:[before]}).execute(),'single squash with identical tree');
});
test('new integration source, missing merge, batch push, fork or moved PR cannot reuse',async()=>{
  for(const opts of [{parents:['a'.repeat(39)+'b',source]},{parents:[before,'d'.repeat(40)]},
      {tree:'7'.repeat(40)},{associations:[]},{pr:{merged:false}},
      {pr:{head:{sha:source,repo:{id:1}}}},{pr:{merge_commit_sha:source}}])
    assert.equal(await fixture(opts).execute(),null,JSON.stringify(opts));
  for(const e of [{...event,forced:true},{...event,ref:'refs/heads/develop'},
      {...event,repository:{id,full_name:'elsewhere/arsonmix'}}]){
    const f=fixture();
    assert.equal(await f.execute(e),null);
    assert.equal(f.calls.length,0);
  }
});
test('wrong workflow recipe, partial CTest, stale/failed attempt or FIELD is never promoted',async()=>{
  for(const opts of [{recipe:'1'.repeat(40)},{ctest:{conclusion:'skipped'}},
      {job:{conclusion:'failure'}},{duplicateJob:true},
      {run:{head_branch:'old/main'}},{run:{head_repository:{id:5}}},
      {run:{updated_at:'2026-12-05T05:55:00Z'}},
      {run:{display_title:'ArSonMix FIELD PR'+n+' '+source}},
      {run:{display_title:'ArSonMix NATIVE PR'+n+' '+source}},
      {runs:r=>[r,{...r,id:r.id+1,conclusion:'failure'}]}])
    assert.equal(await fixture(opts).execute(),null,JSON.stringify(opts));
});
test('only main push may skip a repeat compile; manual FAT and fast contracts still run',()=>{
  const yaml=readFileSync(new URL('../.github/workflows/p1-windows.yml',import.meta.url),'utf8');
  assert.match(yaml,/GITHUB_EVENT_NAME.*'push' &&\n\s+"\$GITHUB_REF" == 'refs\/heads\/main'.*reuse_windows_main_proof/);
  assert.match(yaml,/FAT_SPATIAL_PRODUCTS:.*'push'.*'refs\/heads\/main'.*inputs\.package_fat == true/);
  assert.match(yaml,/Run full realtime CTest \(release or nativeFull\)/);
  assert.match(yaml,/node --test [^\n]+tests\/reuse_windows_main_proof\.test\.mjs/);
});
