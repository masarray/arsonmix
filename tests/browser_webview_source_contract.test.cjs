// SPDX-License-Identifier: AGPL-3.0-only
const {test}=require("node:test");
const assert=require("node:assert/strict");
const vm=require("../web/approved-channel-strip-view-model.js");
const browser={label:"Browser",mode:"BROWSER",left:-1,right:-1};
const graph={revision:"5",rosterRevision:"4",channels:[{id:"7",role:"INPUT",source:{sourceFormat:"BROWSER",sourceId:"3"}}]};
const hardware={device:{epoch:"2"},raw:{mixerSession:{authority:"CHANNEL_ID"}}};
const native={admitted:true,device:{epoch:"2"},graph};
test("Browser source uses canonical ChannelId identity, never M4 or physical pin",()=>{
 const selection=vm.sourceQueueSelection({choice:browser,choices:[browser],epoch:"2",acceptedLabel:"None"});
 assert.equal(selection.kind,"QUEUE");
 const plan=vm.sourceDispatchPlan({authority:"CHANNEL_ID",entry:selection.entry,hardware,native,channelId:"7",choices:[browser],deviceReady:true});
 assert.equal(plan.kind,"READY");
 assert.deepEqual(plan.payload,{channelId:"7",deviceEpoch:"2",graphRevision:"5",rosterRevision:"4",mode:"BROWSER",left:-1,right:-1});
 assert.equal(vm.sourceDispatchPlan({authority:"M4",entry:selection.entry,hardware,native,channel:0,choices:[browser],deviceReady:true}).kind,"UNAVAILABLE");
 assert.equal(vm.sourceQueueSelection({choice:{...browser,left:1},choices:[browser],epoch:"2"}).kind,"UNAVAILABLE");
 assert.equal(vm.sourceQueueSelection({choice:{...browser,deckId:"1"},choices:[browser],epoch:"2"}).kind,"UNAVAILABLE");
 assert.equal(vm.readbackBindings({native,channel:graph.channels[0],channels:graph.channels,targets:[],inputLabel:()=>"wrong"}).input,"Browser");
 assert.equal(vm.readbackBindings({native,channel:{...graph.channels[0],source:{sourceFormat:"BROWSER",sourceId:"2"}},channels:graph.channels,targets:[],inputLabel:()=>"wrong"}).input,"None");
});

test("Browser control remains reachable when the dock narrows the WebView",()=>{
 const fs=require("node:fs");
 const path=require("node:path");
 const read=p=>fs.readFileSync(path.join(__dirname,"..",p),"utf8");
 const css=read("scripts/clean_ribbon_v6.css");
 assert.ok(css.includes("#ribbonQuickBrowser[hidden]{display:none!important}"));
 assert.ok(css.includes(".armix-ribbon-nav-tools:has(#ribbonQuickBrowser:not([hidden])){display:flex"));
 const panel=read("src/browser/NativeBrowserWorkspace.h");
 assert.ok(panel.includes('m.addItem(8,"Hide Browser (keep audio)")'));
 assert.ok(panel.includes('m.addItem(3,"Close Browser (stop audio)")'));
 const ribbon=read("site/preview-v2/assets/clean-ribbon-v6.js");
 assert.ok(ribbon.includes("ribbonBrowserMenuClose"));
 assert.ok(ribbon.includes("state.canClose!==true"));
 assert.ok(panel.includes("panel_.onHide=[this]{hide();}"));
});
