// SPDX-License-Identifier: AGPL-3.0-only
// Reuse Windows source-test proof after a protected merge, never release bytes.
import {readFileSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {findRuns, recentScopedMilestones} from './required_pr_merge_gate.mjs';

const repo='masarray/arsonmix';
const workflow='p1-windows.yml';
const workflowFile='/contents/.github/workflows/'+workflow+'?ref=';
const shaRe=/^[0-9a-f]{40}$/;
const ok=x=>x?.status==='completed'&&x.conclusion==='success';
const fullJob='Windows MSVC / realtime CTest';
const evidenceSteps=[
  'Verify exact source SHA before native CTest / optional FAT ZIP',
  'Configure Windows x64',
  'Verify exact ONE approved /preview/ GUI CMake bundle',
  'Build executable and native RT tests',
  'Run full realtime CTest (release or nativeFull)'
];

export async function reusableMainWindowsProof({event,api,now=Date.now()}) {
  const id=event?.repository?.id;
  const head=event?.after,before=event?.before;
  if(event?.repository?.full_name!==repo||!Number.isSafeInteger(id)||
     event.ref!=='refs/heads/main'||event.forced!==false||event.created!==false||
     event.deleted!==false||!shaRe.test(head??'')||!shaRe.test(before??'')||head===before)
    return null;
  const commit=await api('/git/commits/'+head);
  if(commit?.sha!==head||!shaRe.test(commit.tree?.sha??'')||
     !Array.isArray(commit.parents)||![1,2].includes(commit.parents.length)||
     commit.parents[0]?.sha!==before)return null;

  // Supports merge commits and single squash commits, not multi-commit pushes.
  const associations=await api('/commits/'+head+'/pulls?per_page=100');
  if(!Array.isArray(associations)||associations.length>=100)return null;
  const choices=associations.filter(p=>p?.merged_at&&p.merge_commit_sha===head&&
    p.base?.ref==='main'&&p.base.repo?.id===id&&p.head?.repo?.id===id);
  if(choices.length!==1||!Number.isSafeInteger(choices[0].number))return null;
  const pr=await api('/pulls/'+choices[0].number);
  const source=pr?.head?.sha;
  if(pr?.merged!==true||pr.number!==choices[0].number||pr.merge_commit_sha!==head||
     pr.base?.ref!=='main'||pr.base.repo?.id!==id||pr.head?.repo?.id!==id||
     !shaRe.test(source??'')||
     (commit.parents.length===2&&commit.parents[1]?.sha!==source)||
     !Number.isFinite(Date.parse(pr.merged_at)))return null;
  const sourceCommit=await api('/git/commits/'+source);
  if(sourceCommit?.sha!==source||sourceCommit.tree?.sha!==commit.tree.sha)return null;

  const runs=await recentScopedMilestones(api,workflow,pr.created_at,now);
  const run=findRuns(runs,pr.number,source).fullWin;
  if(!ok(run)||run.display_title!==`ArSonMix FAT PR${pr.number} ${source}`||
     !shaRe.test(run.head_sha??'')||run.repository?.id!==id||run.head_repository?.id!==id||
     run.head_branch!=='main'||!Number.isSafeInteger(run.run_attempt)||run.run_attempt<1||
     !Number.isFinite(Date.parse(run.updated_at))||
     Date.parse(run.updated_at)>Date.parse(pr.merged_at))return null;
  const [executedRecipe, currentRecipe]=await Promise.all([
    api(workflowFile+run.head_sha), api(workflowFile+head)
  ]);
  if(executedRecipe?.type!=='file'||currentRecipe?.type!=='file'||
     !shaRe.test(executedRecipe.sha??'')||executedRecipe.sha!==currentRecipe.sha)return null;
  const jobs=(await api('/actions/runs/'+run.id+'/attempts/'+run.run_attempt+'/jobs?per_page=100'))?.jobs;
  if(!Array.isArray(jobs)||jobs.length>=100)return null;
  const matching=jobs.filter(j=>j?.name===fullJob);
  if(matching.length!==1||!ok(matching[0])||!Array.isArray(matching[0].steps))return null;
  if(evidenceSteps.some(name=>matching[0].steps.filter(s=>s.name===name&&ok(s)).length!==1))return null;
  return {type:'tree-identical-native-proof',pr:pr.number,source,tree:commit.tree.sha,run:run.id};
}

async function main() {
  const token=process.env.GH_TOKEN;
  if(!token||process.env.GITHUB_EVENT_NAME!=='push')return null;
  const event=JSON.parse(readFileSync(process.env.GITHUB_EVENT_PATH,'utf8'));
  if(event.after!==process.env.GITHUB_SHA)return null;
  const signal=AbortSignal.timeout(25000);
  const api=async path=>{
    const r=await fetch('https://api.github.com/repos/'+repo+path,{
      signal,redirect:'error',
      headers:{Authorization:'Bearer '+token,Accept:'application/vnd.github+json',
               'X-GitHub-Api-Version':'2022-11-28'}
    });
    if(!r.ok)throw Error('GITHUB_HTTP_'+r.status);
    return r.json();
  };
  return reusableMainWindowsProof({event,api});
}

if(process.argv[1]&&fileURLToPath(import.meta.url)===process.argv[1]){
  try {
    const proof=await main();
    if(!proof)process.exitCode=1;
    else console.log('MAIN_WINDOWS_PROOF_REUSED '+JSON.stringify(proof));
  } catch {
    console.log('MAIN_WINDOWS_PROOF_UNAVAILABLE: normal Windows CI required');
    process.exitCode=1;
  }
}
