// SPDX-License-Identifier: AGPL-3.0-only
import test from "node:test";
import assert from "node:assert/strict";
import {context,requiredLanes,expectedWindowsTitle,workflowPath,findRuns,evaluate,
  extractPrNumbers,refreshOne,fallbackSourceForWorkflowRun,
  associatedCurrentPrNumbers,resolveEventPrNumbers,reconcileOpenPullRequests,manualPrNumber} from "../scripts/required_pr_merge_gate.mjs";

const sha="478cf65d18f05d3bdb62285ab32e56e427304930";
const repo="masarray/arsonmix",number=753;
const file=(filename)=>({filename});
const automatic=(id,workflow)=>({
  id,event:"pull_request",head_sha:sha,status:"completed",conclusion:"success",
  path:".github/workflows/"+workflow,
  pull_requests:[{number}]
});
const dispatched=(id,workflow)=>({
  id,event:"workflow_dispatch",head_sha:workflow==="p1-windows.yml"?
    "aec9158a6ab7c625a6c330b178f2f234a9020d2a":sha,
  status:"completed",conclusion:"success",
  path:".github/workflows/"+workflow,
  display_title:workflow==="p1-windows.yml"?expectedWindowsTitle(number,sha):"UI qualification"
});
const job=(name,conclusion="success")=>({name,status:"completed",conclusion});
const names={
  native:"Fast native contracts (no Windows / JUCE checkout)",
  windows:"Windows MSVC / realtime CTest",
  ui:"Fast UI contracts (every relevant PR commit)",
  browser:"Full Chromium /preview/ visual and interaction qualification",
  release:"No native compiler; owner authorization, catalog integrity and YAML shape"
};
test("GitHub REST workflow.path may omit @ref; both path shapes are trusted",()=>{
  assert.equal(workflowPath({path:".github/workflows/p1-windows.yml"},"p1-windows.yml"),true);
  assert.equal(workflowPath({path:repo+"/.github/workflows/p1-windows.yml@refs/heads/main"},
    "p1-windows.yml"),true);
  assert.equal(workflowPath({path:".github/workflows/fake.yml"},"p1-windows.yml"),false);
});
test("docs-only PR succeeds without Windows/Chromium or release services",()=>{
  const lanes=requiredLanes(["docs/readme.md","README.md"]);
  assert.deepEqual(lanes,{nativeFast:false,nativeFull:false,uiFast:false,
    uiFull:false,releaseFast:false,securityRegression:false});
  assert.equal(evaluate(lanes,{},{}).state,"success");
});
test("native JS bridge and installed GUI assembler require the native fast gate",()=>{
  for(const path of ["web/bridge.js","web/monitor.js",
    "integration/console-v6/fixtures.json","scripts/check_console_puzzle.mjs",
    "scripts/build_approved_native_gui.py","tests/live_graph_contract_test.mjs",
    "tests/approved_native_gui_bundle_test.py",
    "tests/fixtures/installer_graceful_close.cs",
    "config/factoryfx-notices/NOTICE.txt",
    "scripts/collect_hardware_fat_windows.ps1"]) {
    const lanes=requiredLanes([path]);
    assert.equal(lanes.nativeFast,true,path);
    assert.equal(lanes.nativeFull,false,path+" should not request unrelated MSVC");
    assert.equal(evaluate(lanes,{},{}).state,"pending",
      path+" must not merge before the native quick regression");
  }
});
test("UI-contract and CSS compiler changes never bypass relevant UI quick",()=>{
  for(const path of ["tests/live_routing_ui_contract_test.mjs",
    "tests/gui_workflow_contract_test.mjs","tests/native_ui_contract_test.mjs",
    "tests/wire_graph_canonical_model.test.cjs",
    "tests/wire_main_native_handoff_contract.test.cjs",
    "scripts/build_ui_css.py","scripts/chat_ci_dispatch.mjs",
    ".github/workflows/chat-ci-milestone.yml"]) {
    assert.equal(requiredLanes([path]).uiFast,true,path);
  }
});
test("release gate only requires paths that actually trigger release-contracts",()=>{
  for(const path of ["installer/ArSonMix.iss",
    "scripts/verify_native_windows_artifact.ps1",
    "scripts/package_native_linux.sh",
    "src/Main.cpp","site/downloads.js","tests/test_release_catalog.py"])
    assert.equal(requiredLanes([path]).releaseFast,true,path);
  for(const path of ["installer/VB-CABLE-NOTICE.txt",
    "installer/Some-Other-File.txt",
    "config/factoryfx-notices/NOTICE.txt",
    "config/factoryfx-approved-releases.json",
    "scripts/collect_hardware_fat_windows.ps1"])
    assert.equal(requiredLanes([path]).releaseFast,false,
      path+" cannot require a release workflow which never triggers");
});
test("release spatial verifier changes require both real native and release checks",()=>{
  for(const path of ["scripts/verify_windows_spatial_fx_packaging.py",
                     "scripts/tests/test_windows_spatial_fx_packaging.py",
                     "scripts/verify_immersib_approved_pcm_sources.py",
                     "scripts/tests/test_immersib_approved_pcm_sources.py",
                     "config/immersib_approved_pcm_sources.json"]){
    const lanes=requiredLanes([path]);
    assert.equal(lanes.nativeFast,true,path);
    assert.equal(lanes.releaseFast,true,path);
    assert.equal(lanes.nativeFull,false,path);
    assert.equal(evaluate(lanes,{},{}).state,"pending",
       path+" must not bypass product-integrity checks");
  }
});
test("native changes fail closed until quick and exact-head Windows qualification",()=>{
  const lanes=requiredLanes(["src/NativeLogicalMixerWorkspace.h","tests/native_mixer_session_store_test.cpp"]);
  assert.equal(lanes.nativeFast,true);
  assert.equal(lanes.nativeFull,true);
  assert.equal(lanes.uiFast,false);
  const fast=automatic(10,"p1-windows.yml");
  const older=dispatched(11,"p1-windows.yml");
  older.display_title=expectedWindowsTitle(number,sha.replace(/^4/,"5"));
  let found=findRuns([fast,older],number,sha);
  let result=evaluate(lanes,found,{10:[job(names.native)]});
  assert.equal(result.state,"pending");
  assert.ok(result.waiting.some(s=>s.startsWith("nativeFull")));
  const current=dispatched(12,"p1-windows.yml");
  found=findRuns([fast,current,older],number,sha);
  result=evaluate(lanes,found,{10:[job(names.native)],12:[job(names.windows)]});
  assert.equal(result.state,"success");
  assert.equal(context,"ArSonMix / Required CI Merge Gate");
  result=evaluate(lanes,found,{10:[job(names.native)],12:[job(names.windows,"failure")]});
  assert.equal(result.state,"failure");
});
test("approved FAT Windows run fulfills the native CTest lane without duplicate NATIVE",()=>{
  const lanes=requiredLanes(["src/LiveAudioEngine.h"]);
  const fast=automatic(10,"p1-windows.yml");
  const fat=dispatched(13,"p1-windows.yml");
  fat.display_title="ArSonMix FAT PR"+number+" "+sha;
  const security=automatic(14,"security-regression.yml");
  const selected=findRuns([fast,fat,security],number,sha);
  assert.equal(selected.fullWin.id,13);
  assert.equal(evaluate(lanes,selected,
    {10:[job(names.native)],13:[job(names.windows)],
     14:[job("Security regression / native ASan UBSan fuzz and release contracts")]}).state,"success");
});
test("GUI bridge requires both fast native and full Chromium, not Windows CTest",()=>{
  const lanes=requiredLanes(["web/approved-native-bridge.js"]);
  assert.equal(lanes.nativeFast,true);
  assert.equal(lanes.nativeFull,false);
  assert.equal(lanes.uiFast,true);
  assert.equal(lanes.uiFull,true);
  const runs=[automatic(10,"p1-windows.yml"),automatic(20,"ui-smoke.yml"),
    dispatched(30,"ui-smoke.yml")];
  const found=findRuns(runs,number,sha);
  const jobs={10:[job(names.native)],20:[job(names.ui)],30:[job(names.browser)]};
  assert.equal(evaluate(lanes,found,jobs).state,"success");
  jobs[30]=[job(names.browser,"skipped")];
  assert.equal(evaluate(lanes,found,jobs).state,"failure");
});
test("release-only files use release checks, never expensive Windows",()=>{
  const lanes=requiredLanes(["scripts/build_release_catalog.py"]);
  assert.deepEqual(lanes,{nativeFast:false,nativeFull:false,
    uiFast:false,uiFull:false,releaseFast:true,securityRegression:false});
  assert.equal(evaluate(lanes,{release:automatic(40,"release-contracts.yml")},
    {40:[job(names.release)]}).state,"success");
});
test("missing expected job or duplicate job never counts success",()=>{
  const lanes=requiredLanes(["src/Main.cpp"]);
  const matched={native:automatic(10,"p1-windows.yml"),fullWin:dispatched(12,"p1-windows.yml"),
    release:automatic(40,"release-contracts.yml")};
  const jobs={10:[job("Unrelated test")],12:[job(names.windows)],40:[job(names.release)]};
  assert.equal(evaluate(lanes,matched,jobs).state,"failure");
  jobs[10]=[job(names.native),job(names.native)];
  assert.equal(evaluate(lanes,matched,jobs).state,"failure");
});
test("old head SHA, wrong PR and untrusted workflow source cannot qualify",()=>{
  const bad=automatic(10,"p1-windows.yml");
  bad.head_sha="9".repeat(40);
  const wrong=automatic(11,"ui-smoke.yml");
  wrong.pull_requests=[{number:752}];
  const fake=dispatched(12,"p1-windows.yml");
  fake.display_title="ArSonMix NATIVE PR752 "+sha;
  const found=findRuns([bad,wrong,fake],number,sha);
  assert.equal(found.native,undefined);
  assert.equal(found.ui,undefined);
  assert.equal(found.fullWin,undefined);
});
test("fresh run is pending; cancelled or skipped jobs fail closed",()=>{
  const lanes=requiredLanes(["web/styles.css"]);
  const fast=automatic(20,"ui-smoke.yml");
  const full=dispatched(30,"ui-smoke.yml");
  full.status="in_progress";full.conclusion=null;
  const found=findRuns([fast,full],number,sha);
  const jobs={20:[job(names.ui)],30:[{name:names.browser,status:"in_progress"}]};
  assert.equal(evaluate(lanes,found,jobs).state,"pending");
  full.status="completed";full.conclusion="cancelled";
  jobs[30]=[job(names.browser,"skipped")];
  assert.equal(evaluate(lanes,found,jobs).state,"failure");
});
test("reject empty, incomplete or invalid PR file inventories",()=>{
  assert.throws(()=>requiredLanes([]),/INVALID_PR_FILES/);
  assert.throws(()=>requiredLanes(["../evil"]),/INVALID_PR_FILES/);
  assert.throws(()=>requiredLanes(["docs/x",null]),/INVALID_PR_FILES/);
});
test("only server event identifiers drive PR reconciliation",()=>{
  assert.deepEqual(extractPrNumbers({pull_request:{number:753}}),[753]);
  assert.deepEqual(extractPrNumbers({workflow_run:{display_title:
    expectedWindowsTitle(number,sha),pull_requests:[]}}),[753]);
  assert.deepEqual(extractPrNumbers({workflow_run:{
    display_title:"not a valid marker",pull_requests:[{number:752},{number:752}]}}),[752]);
});
test("status publication is exact-head and uses deterministic scoped checks",async()=>{
  const writes=[];
  const pr={state:"open",created_at:"2026-01-01T00:00:00Z",changed_files:1,base:{ref:"main",repo:{full_name:repo}},
    head:{sha,repo:{full_name:"contributor/fork"}}};
  const runs=[automatic(10,"p1-windows.yml"),dispatched(12,"p1-windows.yml")];
  const api=async(path,method,payload)=>{
    if(path==="/pulls/753")return pr;
    if(path.startsWith("/pulls/753/files?"))return [file("src/NativeLogicalMixerWorkspace.h")];
    if(path.startsWith("/actions/runs?"))return {workflow_runs:[runs[0]]};
    if(path.startsWith("/actions/workflows/p1-windows.yml/runs?")){
      const params=new URL("https://api.example"+path).searchParams;
      assert.equal(params.get("event"),"workflow_dispatch");
      assert.ok(params.get("created").startsWith(pr.created_at+".."));
      return {total_count:1,workflow_runs:[runs[1]]};
    }
    if(path.startsWith("/actions/runs/10/jobs?"))return {jobs:[job(names.native)]};
    if(path.startsWith("/actions/runs/12/jobs?"))return {jobs:[job(names.windows)]};
    if(path==="/statuses/"+sha && method==="POST") {
      writes.push(payload);return {};
    }
    throw Error("Unexpected API "+method+" "+path);
  };
  const result=await refreshOne(repo,number,api);
  assert.equal(result.state,"success");
  assert.equal(writes.length,1);
  assert.equal(writes[0].state,"success");
  assert.equal(writes[0].context,context);
});

test("bounded Windows dispatch history preserves latest exact failure across split intervals",async()=>{
  const pr={state:"open",created_at:"2026-01-01T00:00:00Z",changed_files:1,
    base:{ref:"main",repo:{full_name:repo}},head:{sha}};
  const fast=automatic(10,"p1-windows.yml");
  const earlier=dispatched(12,"p1-windows.yml"),latest=dispatched(14,"p1-windows.yml");
  let windowsReads=0;const writes=[];
  const api=async(path,method,payload)=>{
    if(path==="/pulls/753")return pr;
    if(path.startsWith("/pulls/753/files?"))return [file("src/NativeLogicalMixerWorkspace.h")];
    if(path.startsWith("/actions/runs?"))return {workflow_runs:[fast]};
    if(path.startsWith("/actions/workflows/p1-windows.yml/runs?")){
      assert.ok(new URL("https://api.example"+path).searchParams.get("created"));
      windowsReads++;
      if(windowsReads===1)return {total_count:1001,workflow_runs:[]};
      return {total_count:1,workflow_runs:[windowsReads===2?earlier:latest]};
    }
    if(path.startsWith("/actions/runs/10/jobs?"))return {jobs:[job(names.native)]};
    if(path.startsWith("/actions/runs/14/jobs?"))return {jobs:[job(names.windows,"failure")]};
    if(path==="/statuses/"+sha&&method==="POST"){writes.push(payload);return {};}
    throw Error("Unexpected API "+path);
  };
  const result=await refreshOne(repo,number,api);
  assert.equal(windowsReads,3);assert.equal(result.state,"failure");
  assert.equal(writes.length,1);assert.equal(writes[0].state,"failure");
});
test("completed manual UI exact-head can refresh when workflow_run omits pull_requests",()=>{
  const event={workflow_run:{event:"workflow_dispatch",status:"completed",
    path:".github/workflows/ui-smoke.yml",head_sha:sha,pull_requests:[]}};
  assert.deepEqual(extractPrNumbers(event),[]);
  assert.equal(fallbackSourceForWorkflowRun(event),sha);
  const pr={number,state:"open",head:{sha},base:{ref:"main",repo:{full_name:repo}}};
  assert.deepEqual(associatedCurrentPrNumbers(event,[pr,pr],repo),[number]);
});
test("manual UI fallback is fail-closed on stale SHA, unrelated workflow and PR identity",()=>{
  const ui={workflow_run:{event:"workflow_dispatch",
    path:".github/workflows/ui-smoke.yml",head_sha:sha,pull_requests:[]}};
  const good={number,state:"open",head:{sha},base:{ref:"main",repo:{full_name:repo}}};
  const wrongSha={...good,number:754,head:{sha:"a".repeat(40)}};
  const closed={...good,number:755,state:"closed"};
  const wrongBase={...good,number:756,base:{ref:"dev",repo:{full_name:repo}}};
  const forkTarget={...good,number:757,base:{ref:"main",repo:{full_name:"other/repo"}}};
  assert.deepEqual(associatedCurrentPrNumbers(ui,
    [wrongSha,closed,wrongBase,forkTarget,good],repo),[number]);
  assert.deepEqual(associatedCurrentPrNumbers(ui,[good],"other/repo"),[]);
  assert.equal(fallbackSourceForWorkflowRun({workflow_run:{
    ...ui.workflow_run,head_sha:"not-a-sha"}}),null);
  for(const path of [".github/workflows/p1-windows.yml",
                      ".github/workflows/release-contracts.yml",
                      ".github/workflows/untrusted.yml"]){
    assert.equal(fallbackSourceForWorkflowRun({workflow_run:{
      ...ui.workflow_run,path}}),null);
  }
  assert.equal(fallbackSourceForWorkflowRun({workflow_run:{
    ...ui.workflow_run,event:"schedule"}}),null);
  assert.equal(fallbackSourceForWorkflowRun({workflow_run:{
    event:"pull_request",path:".github/workflows/untrusted.yml",head_sha:sha}}),null);
  assert.equal(fallbackSourceForWorkflowRun({workflow_run:{
    event:"pull_request",path:".github/workflows/p1-windows.yml",head_sha:sha}}),sha);
  assert.deepEqual(associatedCurrentPrNumbers(ui,null,repo),[]);
});

test("Security regression requires exact-head run and actual successful job",()=>{
  const lanes=requiredLanes(["scripts/run_security_regression.sh"]);
  assert.equal(lanes.securityRegression,true);
  assert.equal(lanes.nativeFull,false);
  const name="Security regression / native ASan UBSan fuzz and release contracts";
  const old=automatic(91,"security-regression.yml");
  old.head_sha="f".repeat(40);
  assert.equal(evaluate(lanes,findRuns([old],number,sha),{}).state,"pending");
  const current=automatic(92,"security-regression.yml");
  const matched=findRuns([old,current],number,sha);
  assert.equal(evaluate(lanes,matched,{92:[job(name,"failure")]}).state,"failure");
  assert.equal(evaluate(lanes,matched,{92:[job(name)]}).state,"success");
  assert.equal(evaluate(lanes,matched,{92:[job("fake check")]}).state,"failure");
});

 test("ZBSH-11 backup and recovery changes require security regression",()=>{
  for(const path of ["src/StudioBackup.h","tests/studio_backup_test.cpp",
    "scripts/disaster_recovery.py","scripts/tests/test_disaster_recovery.py"]){
    const lanes=requiredLanes([path]);
    assert.equal(lanes.securityRegression,true,path);
    assert.equal(evaluate(lanes,{},{}).state,"pending",path);
  }
});

test("large PR inventory reads all 713 files; late security path gates merge",async()=>{
  const rows=Array.from({length:712},(_,i)=>file("docs/page-"+i+".md"));
  rows.push(file("src/StudioBackup.h"));
  const pr={state:"open",created_at:"2026-01-01T00:00:00Z",changed_files:rows.length,base:{ref:"main",sha:"b".repeat(40),repo:{full_name:repo}},head:{sha}};
  const writes=[],pages=[];
  const api=async(path,method,payload)=>{
    if(path==="/pulls/753")return pr;
    if(path.startsWith("/pulls/753/files?")){
      const n=Number(new URL("https://api.example"+path).searchParams.get("page"));
      pages.push(n);return rows.slice((n-1)*100,n*100);
    }
    if(path.startsWith("/actions/"))return {workflow_runs:[]};
    if(path==="/statuses/"+sha&&method==="POST"){writes.push(payload);return {};}
    throw Error("unexpected "+path);
  };
  const result=await refreshOne(repo,number,api);
  assert.deepEqual(pages,[1,2,3,4,5,6,7,8]);
  assert.equal(result.lanes.securityRegression,true);
  assert.equal(result.state,"pending");
  assert.equal(writes[0].state,"pending");
});
test("truncated, duplicate, over-cap or changed inventory never publishes green",async()=>{
  for(const variant of ["truncated","duplicate","over-cap","stale"]){
    let reads=0,writes=0;
    const api=async(path,method)=>{
      if(path==="/pulls/753"){
        reads++;
        return {state:"open",changed_files:variant==="over-cap"?3001:2,
          base:{ref:"main",sha:"b".repeat(40),repo:{full_name:repo}},
          head:{sha:variant==="stale"&&reads>1?"c".repeat(40):sha}};
      }
      if(path.startsWith("/pulls/753/files?"))return variant==="truncated"?
        [file("docs/one.md")]:[file("docs/one.md"),file(variant==="duplicate"?"docs/one.md":"docs/two.md")];
      if(path.startsWith("/actions/"))return {workflow_runs:[]};
      if(method==="POST"){writes++;return {};}
      throw Error("unexpected "+path);
    };
    await assert.rejects(refreshOne(repo,number,api),/INVALID_PR_FILE_COUNT|INCOMPLETE_PR_FILE_INVENTORY|PR_CI_STALE_INVENTORY/);
    assert.equal(writes,0);
  }
});

test("manual full UI completion resolves exact current PR even when commit association is empty",async()=>{
  const event={workflow_run:{event:"workflow_dispatch",status:"completed",
    path:".github/workflows/ui-smoke.yml",head_sha:sha,pull_requests:[]}};
  const good={number,state:"open",head:{sha},base:{ref:"main",repo:{full_name:repo}}};
  const wrong={...good,number:754,head:{sha:"a".repeat(40)}};
  const calls=[];
  const api=async(path)=>{
    calls.push(path);
    if(path.startsWith("/commits/"+sha+"/pulls?"))return [];
    if(path.startsWith("/pulls?state=open&base=main&"))return [wrong,good];
    throw Error("Unexpected API "+path);
  };
  assert.deepEqual(await resolveEventPrNumbers(event,repo,api),[number]);
  assert.equal(calls.length,2);
  assert.deepEqual(await resolveEventPrNumbers({workflow_run:{...event.workflow_run,
    path:".github/workflows/unknown.yml"}},repo,api),[]);
  assert.equal(calls.length,2);
});

test("reconciliation repairs missed completion without new CI, duplicate status or draft work",async()=>{
  const ready={number,state:"open",draft:false,changed_files:1,
    base:{ref:"main",sha:"b".repeat(40),repo:{full_name:repo}},head:{sha}};
  const draft={...ready,number:754,draft:true};
  const closed={...ready,number:755,state:"closed"};
  const foreign={...ready,number:756,base:{...ready.base,repo:{full_name:"other/repo"}}};
  const fast=automatic(20,"ui-smoke.yml"),full=dispatched(30,"ui-smoke.yml");
  const target_url="https://github.com/"+repo+"/pull/"+number+"/checks";
  let previous={context,state:"pending",description:"uiFull: not dispatched",target_url};
  const writes=[];
  const api=async(path,method,payload)=>{
    if(path.startsWith("/pulls?state=open&base=main&"))return [ready,draft,closed,foreign];
    if(path==="/pulls/"+number)return ready;
    if(path.startsWith("/pulls/"+number+"/files?"))return [file("web/styles.css")];
    if(path.startsWith("/actions/runs?"))return {workflow_runs:[fast,full]};
    if(path.startsWith("/actions/runs/20/jobs?"))return {jobs:[job(names.ui)]};
    if(path.startsWith("/actions/runs/30/jobs?"))return {jobs:[job(names.browser)]};
    if(path==="/commits/"+sha+"/status?per_page=100")return {statuses:[previous]};
    if(path==="/statuses/"+sha&&method==="POST"){writes.push(payload);previous=payload;return {};}
    throw Error("Unexpected API "+path);
  };
  const first=await reconcileOpenPullRequests(repo,api);
  assert.equal(first.length,1);
  assert.equal(first[0].kind,"published");
  assert.equal(first[0].state,"success");
  assert.equal(writes.length,1);
  const again=await reconcileOpenPullRequests(repo,api);
  assert.equal(again[0].kind,"unchanged");
  assert.equal(writes.length,1);
  // Do not preserve stale green when latest qualifying run is cancelled.
  full.conclusion="cancelled";
  const retry=await reconcileOpenPullRequests(repo,api);
  assert.equal(retry[0].state,"failure");
  assert.equal(writes.length,2);
});

test("reconciliation isolates one API error and ignores moved heads",async()=>{
  const ready={number,state:"open",draft:false,changed_files:1,
    base:{ref:"main",sha:"b".repeat(40),repo:{full_name:repo}},head:{sha}};
  const moved={...ready,number:754};
  const failed={...ready,number:755};
  const api=async(path)=>{
    if(path.startsWith("/pulls?state=open&base=main&"))return [failed,moved];
    if(path==="/pulls/755")throw Error("transient");
    if(path==="/pulls/754")return {...moved,head:{sha:"c".repeat(40)}};
    throw Error("Unexpected API "+path);
  };
  const result=await reconcileOpenPullRequests(repo,api);
  assert.deepEqual(result.map(r=>r.kind),["error","ignored"]);
  assert.equal(result[0].error,"transient");
});

test("manual reconciliation requires a safe positive integer PR number",()=>{
  assert.equal(manualPrNumber({inputs:{pr_number:"1016"}}),1016);
  for(const value of ["",0,-1,"1/2","1e3","01","9007199254740992",null])
    assert.throws(()=>manualPrNumber({inputs:{pr_number:value}}),/INVALID_MANUAL_PR_NUMBER/);
});

test("filtered head index missing required runs recovers only matching recent PR evidence",async()=>{
  const pr={state:"open",created_at:"2026-01-01T00:00:00Z",changed_files:1,
    base:{ref:"main",repo:{full_name:repo}},head:{sha}};
  const good=automatic(20,"ui-smoke.yml");
  const newer=automatic(22,"ui-smoke.yml");
  const foreign={...automatic(23,"ui-smoke.yml"),pull_requests:[{number:754}]};
  const wrong={...automatic(24,"ui-smoke.yml"),head_sha:"b".repeat(40)};
  const writes=[];let recentReads=0;
  const api=async(path,method,payload)=>{
    if(path==="/pulls/753")return pr;
    if(path.startsWith("/pulls/753/files?"))return [file("tests/chat_ci_dispatch_contract.test.mjs")];
    if(path.startsWith("/actions/runs?head_sha="))return {workflow_runs:[]};
    if(path==="/actions/runs?per_page=100"){recentReads++;return {workflow_runs:[good,newer,foreign,wrong]};}
    if(path.startsWith("/actions/runs/22/jobs?"))return {jobs:[job(names.ui,"failure")]};
    if(path==="/statuses/"+sha&&method==="POST"){writes.push(payload);return {};}
    throw Error("Unexpected "+path);
  };
  const result=await refreshOne(repo,number,api);
  assert.equal(recentReads,1);assert.equal(result.state,"failure");assert.equal(writes[0].state,"failure");
});
