// SPDX-License-Identifier: AGPL-3.0-only
// Read-only proof for a private FIELD build. Cannot qualify release/nativeFull.
import {fileURLToPath} from 'node:url';
const repo='masarray/arsonmix';
const sha=/^[0-9a-f]{40}$/;
const filename='p1-windows.yml';
const path='.github/workflows/'+filename;
const good=x=>x?.status==='completed'&&x.conclusion==='success';
const quick='Fast native contracts (no Windows / JUCE checkout)';
const sanity='Catch broken native UI / CI contracts before a paid Windows runner';

export async function reuseFieldQuickProof({api,source,workflowSource,number,ref}) {
  if(ref!=='refs/heads/main'||!sha.test(source??'')||!sha.test(workflowSource??'')||
     !Number.isSafeInteger(number)||number<1)return null;
  const pr=await api('/pulls/'+number);
  const id=pr?.base?.repo?.id;
  if(pr?.number!==number||pr.state!=='open'||pr.base.ref!=='main'||
     pr.base.repo.full_name!==repo||pr.head?.repo?.full_name!==repo||
     !Number.isSafeInteger(id)||pr.head.repo.id!==id||pr.head.sha!==source||
     !Number.isFinite(Date.parse(pr.created_at))||!pr.head.ref)return null;
  const blob=commit=>api('/contents/'+path+'?ref='+commit);
  const [trusted,prRecipe]=await Promise.all([blob(workflowSource),blob(source)]);
  if(trusted?.type!=='file'||prRecipe?.type!=='file'||
     !sha.test(trusted.sha??'')||prRecipe.sha!==trusted.sha)return null;

  const found=await api('/actions/workflows/'+filename+'/runs?event=pull_request&head_sha='+source+'&per_page=30');
  if(!Array.isArray(found?.workflow_runs)||found.total_count!==found.workflow_runs.length||
     found.total_count>=30)return null;
  const runs=found.workflow_runs.filter(r=>r.event==='pull_request'&&r.head_sha===source&&
    r.head_branch===pr.head.ref&&r.repository?.id===id&&r.head_repository?.id===id&&
    typeof r.path==='string'&&(r.path===path||r.path.startsWith(path+'@'))&&
    Number.isFinite(Date.parse(r.created_at))&&Date.parse(r.created_at)>=Date.parse(pr.created_at))
    .sort((a,b)=>b.id-a.id);
  const latest=runs[0];
  if(!good(latest)||!Number.isSafeInteger(latest.id)||latest.id<1||
     !Number.isSafeInteger(latest.run_attempt)||latest.run_attempt<1)return null;
  const attempt=await api('/actions/runs/'+latest.id+'/attempts/'+latest.run_attempt+'/jobs?per_page=100');
  if(!Array.isArray(attempt?.jobs)||attempt.total_count!==attempt.jobs.length||
     attempt.jobs.length>=100)return null;
  const checks=attempt.jobs.filter(x=>x.name===quick);
  if(checks.length!==1||!good(checks[0])||!Array.isArray(checks[0].steps)||
     checks[0].steps.filter(x=>x.name===sanity&&good(x)).length!==1)return null;
  const current=await api('/pulls/'+number);
  if(current?.number!==number||current.state!=='open'||current.head?.sha!==source||
     current.head?.repo?.id!==id||current.base?.repo?.id!==id||current.base?.ref!=='main')return null;
  return {pr:number,source,run:latest.id,attempt:latest.run_attempt,recipe:trusted.sha};
}

async function main() {
  const env=process.env;
  if(env.GITHUB_REPOSITORY!==repo||env.GITHUB_EVENT_NAME!=='workflow_dispatch'||
     !env.GH_TOKEN||!/^\d+$/.test(env.FIELD_PR??''))return null;
  const signal=AbortSignal.timeout(22000);
  const api=async route=>{
    const r=await fetch('https://api.github.com/repos/'+repo+route,{
      headers:{Authorization:'Bearer '+env.GH_TOKEN,Accept:'application/vnd.github+json',
               'X-GitHub-Api-Version':'2022-11-28'},redirect:'error',signal
    });
    if(!r.ok)throw Error('GITHUB_HTTP_'+r.status);
    return r.json();
  };
  return reuseFieldQuickProof({api,source:env.FIELD_SHA,workflowSource:env.GITHUB_SHA,
    ref:env.GITHUB_REF,number:Number(env.FIELD_PR)});
}
if(process.argv[1]&&fileURLToPath(import.meta.url)===process.argv[1]){
  try{
    const proof=await main();
    if(proof)console.log('FIELD_PR_QUICK_REUSED '+JSON.stringify(proof));
    else process.exitCode=1;
  }catch{
    console.log('FIELD_PR_QUICK_UNAVAILABLE: ordinary fast contracts remain required');
    process.exitCode=1;
  }
}
