// Owner-only release controller. A PR/branch push can NEVER start paid release builders.
// One validated issue comment -> one exact-SHA workflow_dispatch; duplicates fail closed.
import { readFileSync } from 'node:fs';

const REPO='masarray/arsonmix';
const CONTROL_ISSUE=450;
const M9_BETA='v0.5.0-beta.1';
const WEBVIEW_BETA='v0.5.0-beta.2';
const BROWSER_BETAS=new Set(['v0.5.0-beta.3','v0.5.0-beta.4','v0.5.0-beta.5','v0.5.0-beta.6']);
const M9_RC_SHA='1da5c586e05a8efad5913b85e76fbaecf50b8dba';
const M9_RC_RUN=47472682079;
const M9_RC_JOB=145524749521;
const M9_RC_ARTIFACT=15913824733;
const M9_RC_ARTIFACT_DIGEST='sha256:ffdcec56f98dde73b6db6dced1c725fb415a42ce659cf5b57b3658e7231b6cc4';
export function parseReleaseCommand(body) {
  const m=/^\/arsonmix-release (v\d+\.\d+\.\d+-alpha\.\d+|v0\.5\.0-beta\.[123456]) ([0-9a-f]{40})(?: ([1-9][0-9]{5,19}))?$/.exec(
    typeof body==='string'?body.trim():'');
  if (!m || (m[3] && !BROWSER_BETAS.has(m[1]))) return null;
  return {tag:m[1],sha:m[2],branch:'releases/alpha/'+m[1],...(m[3]?{promoteRun:m[3]}:{})};
}
// One OS per explicitly requested milestone; no automatic platform matrix.
export function parsePortCommand(body) {
  const m=/^\/arsonmix-port (linux|macos) ([a-zA-Z0-9][a-zA-Z0-9._/-]{0,94}) ([0-9a-f]{40})$/.exec(
    typeof body==='string'?body.trim():'');
  if (!m || m[2].includes('..') || m[2].includes('//') || m[2].endsWith('/')) return null;
  return {platform:m[1],branch:m[2],sha:m[3]};
}
// One explicit OS upload after an identical-source Windows prerelease exists.
// No matrix, no third-party code signing, no tag creation from this command.
const NATIVE_BETA14_SHA = '143f15feff70b3a5f2502fc5002f3ea939635e61';
const NATIVE_BETA16_SHA = '9f619e1419e548d98a4c67534086774663fbe596';
const NATIVE_BETA16_WINDOWS_DIGEST = 'sha256:1cb305762221574ac5d38d6b351a3e8d64de97988695251b34423393d364dec5';
const NATIVE_BETA17_PORT_SHA = '4105366b03eb4f3070d473c81cc837e4d79c35d4';
const NATIVE_BETA18_SHA = 'e69d917573330e4532c0375e8d79beec0e539538';
const NATIVE_BETA19_SHA = 'f84d8953051905c51b3686507a317512fe02f84f';
const NATIVE_BETA20_SHA = 'e097954190fc27fc5e437200efc12c635c8e9d0a';
const NATIVE_BETA18_WINDOWS_DIGEST = 'sha256:f616d9eba73d0399a98cad716a883a21af2569e32c6787fe96afa8e28675e62f';
const NATIVE_BETA19_WINDOWS_DIGEST = 'sha256:db43f944e24be6a0285aded4bcb2ea5fe15806eb853f484aaf314c96931770bc';
const NATIVE_BETA20_WINDOWS_DIGEST = 'sha256:9170df7bf2026ad09a697aaa7b73db5cd0eb7d5b1aea46001e76f97de1f937d0';
export function parsePublicPortCommand(body) {
  const beta17=/^\/arsonmix-publish (linux|macos) v0\.5\.0-beta\.17 ([0-9a-f]{40})(?: retry ([0-9a-f]{40}))?$/.exec(typeof body==='string'?body.trim():'');
  if(beta17) return beta17[2]===NATIVE_BETA17_PORT_SHA ? {platform:beta17[1],tag:'v0.5.0-beta.17',sha:beta17[2],branch:'main',nativeBeta17:true,...(beta17[3]?{retryOrchestrationSha:beta17[3]}:{})}:null;
  const beta18=/^\/arsonmix-publish (linux|macos) v0\.5\.0-beta\.18 ([0-9a-f]{40})(?: retry ([0-9a-f]{40}))?$/.exec(typeof body==='string'?body.trim():'');
  const beta19=/^\/arsonmix-publish (linux|macos) v0\.5\.0-beta\.19 ([0-9a-f]{40})(?: retry ([0-9a-f]{40}))?$/.exec(typeof body==='string'?body.trim():'');
  const beta20=/^\/arsonmix-publish (linux|macos) v0\.5\.0-beta\.20 ([0-9a-f]{40})(?: retry ([0-9a-f]{40}))?$/.exec(typeof body==='string'?body.trim():'');
  if(beta18) return beta18[2]===NATIVE_BETA18_SHA ? {platform:beta18[1],tag:'v0.5.0-beta.18',sha:beta18[2],branch:'main',nativeBeta18:true,...(beta18[3]?{retryOrchestrationSha:beta18[3]}:{})}:null;
  if(beta19) return beta19[2]===NATIVE_BETA19_SHA ? {platform:beta19[1],tag:'v0.5.0-beta.19',sha:beta19[2],branch:'main',nativeBeta19:true,...(beta19[3]?{retryOrchestrationSha:beta19[3]}:{})}:null;
  if(beta20) return beta20[2]===NATIVE_BETA20_SHA ? {platform:beta20[1],tag:'v0.5.0-beta.20',sha:beta20[2],branch:'main',nativeBeta20:true,...(beta20[3]?{retryOrchestrationSha:beta20[3]}:{})}:null;
  const beta16=/^\/arsonmix-publish (linux|macos) v0\.5\.0-beta\.16 ([0-9a-f]{40})(?: retry ([0-9a-f]{40}))?$/.exec(typeof body==='string'?body.trim():'');
  if(beta16) return beta16[2]===NATIVE_BETA16_SHA ? {platform:beta16[1],tag:'v0.5.0-beta.16',sha:beta16[2],branch:'main',nativeBeta16:true,...(beta16[3]?{retryOrchestrationSha:beta16[3]}:{})}:null;
  const beta=/^\/arsonmix-publish (linux|macos) v0\.5\.0-beta\.14 ([0-9a-f]{40})(?: retry ([0-9a-f]{40}))?$/.exec(typeof body==='string'?body.trim():'');
  if(beta) return beta[2]===NATIVE_BETA14_SHA ? {platform:beta[1],tag:'v0.5.0-beta.14',sha:beta[2],branch:'main',nativeBeta14:true,...(beta[3]?{retryOrchestrationSha:beta[3]}:{})}:null;
  const m=/^\/arsonmix-publish (linux|macos) (v\d+\.\d+\.\d+-alpha\.\d+) ([0-9a-f]{40})$/.exec(
    typeof body==='string'?body.trim():'');
  return m?{platform:m[1],tag:m[2],sha:m[3],branch:'releases/alpha/'+m[2]}:null;
}
export function trustedReleaseComment(event) {
  return event?.repository?.full_name===REPO && event?.issue?.number===CONTROL_ISSUE
    && !event.issue.pull_request
    && event?.comment?.author_association==='OWNER'
    && event?.comment?.user?.login==='masarray'
    && Number.isSafeInteger(event.comment.id);
}
async function verifyM9Admission(api, sha) {
  const ancestor = await api('/compare/'+M9_RC_SHA+'...'+sha);
  if (ancestor?.status!=='ahead'||ancestor?.behind_by!==0)
    throw Error('M9_BETA_CANDIDATE_MISSING_OWNER_RC');
  const run=await api('/actions/runs/'+M9_RC_RUN);
  if(run?.id!==M9_RC_RUN || run.head_sha!==M9_RC_SHA ||
     run.head_branch!=='qualification/m9-beta-windows-rc' ||
     run.path!=='.github/workflows/m9-integrated-release-readiness.yml' ||
     run.repository?.full_name!==REPO || run.head_repository?.full_name!==REPO ||
     run.conclusion!=='success')
    throw Error('M9_RC_AUTHORITATIVE_RUN_MISMATCH');
  const job=await api('/actions/jobs/'+M9_RC_JOB);
  const required=['Audit exact GUI bytes inside the staged Windows EXE',
    'Build and exercise actual Inno Setup installer and rollback',
    'Native full CTest on the exact RC (reuse configured application tree)',
    'Seal actual installer and Portable to the existing owner recipient'];
  if (job?.id!==M9_RC_JOB || job.run_id!==M9_RC_RUN || job.conclusion!=='success' ||
      !Array.isArray(job.steps) ||
      required.some(name=>job.steps.filter(s=>s.name===name&&s.conclusion==='success').length!==1))
    throw Error('M9_RC_QUALIFICATION_EVIDENCE_MISSING');
  const artifact=await api('/actions/artifacts/'+M9_RC_ARTIFACT);
  if (artifact?.id!==M9_RC_ARTIFACT || artifact.expired!==false ||
      artifact.digest!==M9_RC_ARTIFACT_DIGEST ||
      artifact.name!=='M9-Beta-Windows-Qualification-'+M9_RC_SHA ||
      artifact.workflow_run?.id!==M9_RC_RUN || artifact.workflow_run?.head_sha!==M9_RC_SHA)
    throw Error('M9_RC_ATTESTED_ARTIFACT_EVIDENCE_MISSING');
}

export async function releaseDispatch({event,api}) {
  if (!trustedReleaseComment(event)) return {kind:'ignored'};
  const cmd=parseReleaseCommand(event.comment.body);
  if (!cmd) return {kind:'ignored'};
  const ref=await api('/git/ref/heads/'+cmd.branch);
  if (ref?.ref!=='refs/heads/'+cmd.branch || ref?.object?.sha!==cmd.sha)
    throw Error('RELEASE_STALE_SHA_OR_BRANCH');
  // Freeze the latest integration before allocating the Windows runner.
  // Promotion instead verifies the exact already-qualified branch/run; do
  // not require a rebase or that release-only commits have landed in main.
  if(!cmd.promoteRun){
    const ancestry=await api('/compare/main...'+cmd.sha);
    if (!ancestry || !['identical','ahead'].includes(ancestry.status) ||
        ancestry.behind_by!==0 || !Number.isSafeInteger(ancestry.ahead_by))
      throw Error('RELEASE_CANDIDATE_MISSING_MAIN_PROGRESS');
  }
  const older=[];
  for(let page=1;page<=10;page++) {
    const chunk=await api('/issues/'+CONTROL_ISSUE+'/comments?per_page=100&page='+page);
    older.push(...chunk);
    if(chunk.length<100)break;
    if(page===10)throw Error('RELEASE_COMMENT_LIMIT');
  }
  if(older.some(c=>c.id<event.comment.id && c.user?.login==='masarray'
      && c.author_association==='OWNER'
      && parseReleaseCommand(c.body)?.tag===cmd.tag
      && (!BROWSER_BETAS.has(cmd.tag) || (parseReleaseCommand(c.body)?.sha===cmd.sha &&
          !!parseReleaseCommand(c.body)?.promoteRun===!!cmd.promoteRun))))
    return {kind:'skipped',reason:'earlier owner request for tag',...cmd};
  try {
    await api('/releases/tags/'+cmd.tag);
    return {kind:'skipped',reason:'release already exists',...cmd};
  } catch(err) {
    if(!String(err).includes('GITHUB_API_404'))throw err;
  }
  const query='/actions/workflows/alpha-preview-publish.yml/runs?event=workflow_dispatch&branch='+
    encodeURIComponent(cmd.branch)+'&per_page=100';
  const runs=(await api(query)).workflow_runs||[];
  const label='ArSonMix '+cmd.tag+' '+(cmd.promoteRun?'PROMOTE':'QUALIFY')+' '+cmd.sha;
  const old=BROWSER_BETAS.has(cmd.tag)?runs.filter(r=>r.display_title===label):runs;
  if(cmd.promoteRun && !runs.some(r=>String(r.id)===cmd.promoteRun && r.head_sha===cmd.sha &&
      r.display_title==='ArSonMix '+cmd.tag+' QUALIFY '+cmd.sha && r.conclusion==='success'))
    throw Error('BROWSER_PROMOTION_REQUIRES_EXACT_SUCCESSFUL_QUALIFICATION');
  if(old.some(r=>r.head_sha===cmd.sha && r.conclusion==='success'))
    return {kind:'skipped',reason:'previously qualified',...cmd};
  if(old.some(r=>r.head_sha===cmd.sha && r.status!=='completed'))
    return {kind:'skipped',reason:'qualification already active',...cmd};
  if(old.some(r=>r.head_sha===cmd.sha && r.status==='completed'))
    throw Error('RELEASE_FAILED_SAME_SHA_REQUIRES_FIX_NOT_RETRY');
  // Reject incomplete release candidates before allocating a Windows runner.
  // Both checks read from the exact immutable SHA, never moving main.
  let notes;
  try {
    notes=await api('/contents/docs/releases/'+cmd.tag+'.md?ref='+cmd.sha);
  } catch(err) {
    if(String(err).includes('GITHUB_API_404'))
      throw Error('RELEASE_NOTES_MISSING_PRECHECK');
    throw err;
  }
  if(notes?.type!=='file'||!Number.isSafeInteger(notes.size)||notes.size<100)
    throw Error('RELEASE_NOTES_EMPTY_PRECHECK');
  const cmake=await api('/contents/CMakeLists.txt?ref='+cmd.sha);
  const version=cmd.tag.match(/^v(\d+\.\d+\.\d+)-(?:alpha|beta)\./)?.[1];
  if(cmake?.type!=='file'||cmake.encoding!=='base64'||!version||
      !Buffer.from(cmake.content||'','base64').toString('utf8')
        .includes('project(ARMixConsole VERSION '+version+' LANGUAGES'))
    throw Error('RELEASE_CMAKE_VERSION_PRECHECK');
  if(cmd.tag===M9_BETA)await verifyM9Admission(api,cmd.sha);
  if(cmd.tag===WEBVIEW_BETA){
    // The owner approved this exact Windows FIELD build, not another GUI.
    const acceptedSha='30d588fc03f8e4fe86281c7fe5b8b7df8bb3bda6';
    const proof=await api('/actions/artifacts/15962078976');
    if(proof?.id!==15962078976 || proof.expired!==false ||
       proof.digest!=='sha256:117b54bdcb01fdfdc2d6a4148ca83bebe46a98d80154596e086421c10bbe10a8' ||
       proof.name!=='ArSonMix-WebView-FullFX-Portable-'+acceptedSha ||
       proof.workflow_run?.id!==47590238965 || proof.workflow_run?.head_sha!==acceptedSha)
      throw Error('WEBVIEW_OWNER_FIELD_EVIDENCE_MISMATCH');
  }
  await api('/actions/workflows/alpha-preview-publish.yml/dispatches','POST',
    {ref:cmd.branch, inputs:{release_tag:cmd.tag, expected_sha:cmd.sha,
      ...(cmd.promoteRun?{promote_run:cmd.promoteRun}:{})}});
  return {kind:'dispatched',...cmd};
}

export async function portDispatch({event,api}) {
  if (!trustedReleaseComment(event)) return {kind:'ignored'};
  const publish=parsePublicPortCommand(event.comment.body);
  const cmd=publish || parsePortCommand(event.comment.body);
  if (!cmd) return {kind:'ignored'};
  if(cmd.nativeBeta17){
    const main=await api('/git/ref/heads/main');
    if(cmd.retryOrchestrationSha&&main?.object?.sha!==cmd.retryOrchestrationSha)throw Error('PORT_RETRY_STALE_ORCHESTRATION_SHA');
    const ancestor=await api('/compare/'+cmd.sha+'...'+main?.object?.sha);
    if(!['ahead','identical'].includes(ancestor?.status)||ancestor?.behind_by!==0)throw Error('PORT_SOURCE_NOT_CANONICAL');
  } else if(cmd.nativeBeta18||cmd.nativeBeta19||cmd.nativeBeta20){
    const ref=await api('/git/ref/tags/'+cmd.tag);
    if(ref?.object?.type!=='commit'||ref?.object?.sha!==cmd.sha)throw Error('PORT_STALE_TAG');
    const main=await api('/git/ref/heads/main');
    if(cmd.retryOrchestrationSha&&main?.object?.sha!==cmd.retryOrchestrationSha)throw Error('PORT_RETRY_STALE_ORCHESTRATION_SHA');
    const ancestor=await api('/compare/'+cmd.sha+'...'+main?.object?.sha);
    if(!['identical','ahead'].includes(ancestor?.status)||ancestor?.behind_by!==0)throw Error('PORT_SOURCE_NOT_CANONICAL');
  } else if(cmd.nativeBeta14 || cmd.nativeBeta16){
    const ref=await api('/git/ref/tags/'+cmd.tag);
    if(ref?.object?.type!=='commit'||ref?.object?.sha!==cmd.sha)throw Error('PORT_STALE_TAG');
    if(cmd.retryOrchestrationSha){
      const main=await api('/git/ref/heads/main');
      if(main?.object?.sha!==cmd.retryOrchestrationSha)throw Error('PORT_RETRY_STALE_ORCHESTRATION_SHA');
    }
  } else {
    const ref=await api('/git/ref/heads/'+cmd.branch);
    if (ref?.ref!=='refs/heads/'+cmd.branch || ref?.object?.sha!==cmd.sha)
      throw Error('PORT_STALE_SHA_OR_BRANCH');
  }
  const older=[];
  for(let page=1;page<=10;page++) {
    const chunk=await api('/issues/'+CONTROL_ISSUE+'/comments?per_page=100&page='+page);
    older.push(...chunk);
    if(chunk.length<100)break;
    if(page===10)throw Error('PORT_COMMENT_LIMIT');
  }
  if(older.some(c=>c.id<event.comment.id && c.user?.login==='masarray'
      && c.author_association==='OWNER'
      && (publish?parsePublicPortCommand(c.body)?.platform===cmd.platform
                  &&parsePublicPortCommand(c.body)?.tag===cmd.tag
                  &&parsePublicPortCommand(c.body)?.sha===cmd.sha
                  &&parsePublicPortCommand(c.body)?.retryOrchestrationSha===cmd.retryOrchestrationSha
              :parsePortCommand(c.body)?.platform===cmd.platform
                  &&parsePortCommand(c.body)?.sha===cmd.sha)))
    return {kind:'skipped',reason:'owner already requested this OS/source',...cmd};
  if(cmd.nativeBeta17) {
    // This corrective native-only release deliberately preserves Windows Beta16.
    const windows=await api('/releases/tags/v0.5.0-beta.16');
    if(windows?.draft||windows?.target_commitish!==NATIVE_BETA16_SHA||!windows?.assets?.some(a=>a.name==='ArSonMix-v0.5.0-beta.16-Windows-x64-Setup.exe'&&a.state==='uploaded'&&a.digest===NATIVE_BETA16_WINDOWS_DIGEST))throw Error('PORT_WINDOWS_BASELINE_MISMATCH');
    let release=null;
    try{release=await api('/releases/tags/'+cmd.tag);}catch(err){if(!String(err).includes('GITHUB_API_404'))throw err;}
    if(release){
      const ref=await api('/git/ref/tags/'+cmd.tag);
      if(ref?.object?.sha!==cmd.sha||release.target_commitish!==cmd.sha||release.draft||!release.prerelease||release.immutable)throw Error('PORT_RELEASE_SOURCE_SHA_MISMATCH');
      const osPrefix='ArSonMix-'+cmd.tag+(cmd.platform==='linux'?'-Linux-':'-macOS-');
      if(release.assets.some(a=>a.name?.startsWith(osPrefix)))return {kind:'skipped',reason:'this OS already published',...cmd};
    }
  } else if(publish) {
    // Inspect actual Windows release BEFORE any macOS/Linux billed runner.
    let release;
    try { release=await api('/releases/tags/'+cmd.tag); }
    catch(err) {
      if(String(err).includes('GITHUB_API_404'))throw Error('PORT_WINDOWS_RELEASE_REQUIRED');
      throw err;
    }
    if(release?.draft || release?.tag_name!==cmd.tag || release?.target_commitish!==cmd.sha)
      throw Error('PORT_RELEASE_SOURCE_SHA_MISMATCH');
    if(release.immutable===true)throw Error('PORT_IMMUTABLE_RELEASE_CANNOT_APPEND');
    if(!release?.assets?.some(a=>a.name?.endsWith('Windows-x64-Setup.exe')
                                    &&a.state==='uploaded' && (!cmd.nativeBeta16 || a.digest===NATIVE_BETA16_WINDOWS_DIGEST)))
      throw Error('PORT_WINDOWS_ASSET_MISSING');
    if(cmd.nativeBeta18||cmd.nativeBeta19||cmd.nativeBeta20){
      const required=['CORRESPONDING_SOURCE.json','INSTALLER_PROVENANCE.json','NATIVE_INSTALLER_MIGRATION.json','RELEASE_CUSTODY.json','SHA256SUMS.txt'];
      if(!release.prerelease||release.assets.filter(a=>a.name==='ArSonMix-'+cmd.tag+'-Windows-x64-Setup.exe'&&a.state==='uploaded'&&a.digest===(cmd.nativeBeta20?NATIVE_BETA20_WINDOWS_DIGEST:cmd.nativeBeta19?NATIVE_BETA19_WINDOWS_DIGEST:NATIVE_BETA18_WINDOWS_DIGEST)).length!==1||required.some(name=>release.assets.filter(a=>a.name===name&&a.state==='uploaded'&&a.size>0&&/^sha256:[0-9a-f]{64}$/.test(a.digest)).length!==1))throw Error(cmd.nativeBeta20?'PORT_WINDOWS_BETA20_CUSTODY_MISSING':cmd.nativeBeta19?'PORT_WINDOWS_BETA19_CUSTODY_MISSING':'PORT_WINDOWS_BETA18_CUSTODY_MISSING');
    }
    const osPrefix='ArSonMix-'+cmd.tag+(cmd.platform==='linux'?'-Linux-':'-macOS-');
    if(release.assets.some(a=>a.name?.startsWith(osPrefix)))
      return {kind:'skipped',reason:'this OS already published',...cmd};
  }
  // Workflow run-name includes platform+SHA. Avoid repeats even if an owner
  // posts a differently worded request or Actions already started.
  const workflow=cmd.nativeBeta20?'native-beta20-port-publish.yml':cmd.nativeBeta19?'native-beta19-port-publish.yml':cmd.nativeBeta18?'native-beta18-port-publish.yml':cmd.nativeBeta17?'native-beta17-port-publish.yml':cmd.nativeBeta16?'native-beta16-port-publish.yml':cmd.nativeBeta14?'native-beta14-port-publish.yml':'crossplatform-native-qualification.yml';
  const path='/actions/workflows/'+workflow+'/runs'
    +'?event=workflow_dispatch&branch='+encodeURIComponent(cmd.branch)+'&per_page=100';
  const runs=(await api(path)).workflow_runs||[];
  // A qualification run is NOT a publication. Preserve reuse/anti-duplicate
  // within each mode while allowing one later publish from the same SHA.
  const runLabel='Port '+cmd.platform+' '+(publish?cmd.tag:'QUALIFY')+' ';
  const previous=runs.filter(r=>cmd.nativeBeta20 ? r.display_title===`Beta20 native port ${cmd.platform} e0979541` : cmd.nativeBeta19 ? r.display_title===`Beta19 native port ${cmd.platform} f84d8953` : cmd.nativeBeta18 ? r.display_title===`Beta18 native port ${cmd.platform} e69d9175` : cmd.nativeBeta17 ? r.display_title===`Beta17 native port ${cmd.platform} 4105366b` : cmd.nativeBeta16 ? r.display_title===`Beta16 native port ${cmd.platform} 9f619e14` : cmd.nativeBeta14 ? r.display_title===`Beta14 native port ${cmd.platform} 143f15fe` : (r.head_sha===cmd.sha && String(r.display_title||'').startsWith(runLabel)));
  if(previous.some(r=>r.status!=='completed'))
    return {kind:'skipped',reason:'OS qualification already running',...cmd};
  if(previous.some(r=>r.conclusion==='success'))
    return {kind:'skipped',reason:'OS source already qualified',...cmd};
  if(cmd.retryOrchestrationSha){
    // Beta20 macOS exhausted its outer Actions time budget; GitHub reports cancellation.
    // Only an explicit owner retry on changed orchestration may resume that unfinished port.
    if(!previous.some(r=>r.conclusion==='failure'||(cmd.nativeBeta20&&cmd.platform==='macos'&&r.conclusion==='cancelled')))throw Error('PORT_RETRY_REQUIRES_FAILED_ATTEMPT');
    if(previous.some(r=>r.head_sha===cmd.retryOrchestrationSha))throw Error('PORT_RETRY_REQUIRES_CHANGED_ORCHESTRATION');
  }else if(previous.length)throw Error('PORT_FAILED_SAME_SHA_REQUIRES_FIX_NOT_RETRY');
  await api('/actions/workflows/'+workflow+'/dispatches','POST',
    {ref:cmd.branch,inputs:(cmd.nativeBeta14||cmd.nativeBeta16||cmd.nativeBeta17||cmd.nativeBeta18||cmd.nativeBeta19||cmd.nativeBeta20)?{platform:cmd.platform,...(cmd.retryOrchestrationSha?{retry_orchestration_sha:cmd.retryOrchestrationSha}:{})}:{platform:cmd.platform,source_branch:cmd.branch,
                             expected_sha:cmd.sha,release_tag:publish?cmd.tag:''}});
  return {kind:'dispatched',...cmd};
}

async function main() {
  const event=JSON.parse(readFileSync(process.env.GITHUB_EVENT_PATH,'utf8'));
  if(!trustedReleaseComment(event))return;
  const token=process.env.GH_TOKEN;
  if(!token)throw Error('RELEASE_TOKEN_MISSING');
  const api=async(path,method='GET',body)=>{
    const res=await fetch('https://api.github.com/repos/'+REPO+path,{
      method,
      headers:{
        Authorization:'Bearer '+token,Accept:'application/vnd.github+json',
        'X-GitHub-Api-Version':'2022-11-28',
        ...(body?{'Content-Type':'application/json'}:{})
      },
      ...(body?{body:JSON.stringify(body)}:{})
    });
    if(!res.ok)throw Error('GITHUB_API_'+res.status+' '+path);
    return res.status===204?null:res.json();
  };
  const isPort=!!(parsePortCommand(event.comment.body)||parsePublicPortCommand(event.comment.body));
  const result=isPort?await portDispatch({event,api}):
    await releaseDispatch({event,api});
  console.log('SMART_'+(isPort?'PORT_':'RELEASE_')+result.kind.toUpperCase()+
    ' tag='+(result.tag||'')+' platform='+(result.platform||'')+
    ' sha='+(result.sha||'')+' '+(result.reason||''));
}
if(process.argv[1]?.endsWith('release_ci_dispatch.mjs'))
  main().catch(e=>{console.error(e.message);process.exitCode=1;});
