// SPDX-License-Identifier: AGPL-3.0-only
const {test}=require("node:test");
const assert=require("node:assert/strict");
const read=p=>require("node:fs").readFileSync(require("node:path").join(__dirname,"..",p),"utf8");
const vm=require("../web/approved-channel-strip-view-model.js");
const browser={label:"Browser Audio",mode:"BROWSER",left:-1,right:-1};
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
 assert.equal(vm.readbackBindings({native,channel:graph.channels[0],channels:graph.channels,targets:[],inputLabel:()=>"wrong"}).input,"Browser Audio");
 assert.equal(vm.readbackBindings({native,channel:{...graph.channels[0],source:{sourceFormat:"BROWSER",sourceId:"2"}},channels:graph.channels,targets:[],inputLabel:()=>"wrong"}).input,"None");
});

test("Browser control remains reachable with the Browser dock open",()=>{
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

test("Browser V8.1 restores visible state once, passive startup prepares input without requesting playback, YouTube command is native",()=>{
 const fs=require("node:fs"),path=require("node:path");
 const read=p=>fs.readFileSync(path.join(__dirname,"..",p),"utf8");
 const panel=read("src/browser/NativeBrowserWorkspace.h");
 const app=read("src/Main.cpp");
 const ribbon=read("site/preview-v2/assets/clean-ribbon-v6.js");
 assert.match(panel,/defaultRatio/);
 assert.match(panel,/if\(startupApplied_\)return;/);
 assert.match(panel,/model\.visible=restoreVisible_/);
 assert.match(panel,/if\(model\.visible\)\{\s*panel_\.showSavedPage\(false\);[\s\S]*?if\(audioSessionActive\(\)&&onAudioPrepare\)onAudioPrepare\(\)/);
 assert.match(panel,/setProperty\("visible",model\.visible\)/);
 assert.match(panel,/setProperty\("url",panel_\.savedAddress\(\)\)/);
 assert.match(panel,/if\(startupApplied_\)save\(\);panel_\.session\.stop\(\)/);
 assert.match(panel,/FontOptions\("Segoe UI",16\.f,juce::Font::plain\)/);
 assert.match(panel,/completeAddress\(raw\.toStdString\(\)\)/);
 assert.match(panel,/address\.onFocusLost=\[this\]\{if\(!address\.hasKeyboardFocus\(false\)\)setAddress\(savedAddress\(\)\);\}/);
 assert.match(panel,/setHighlightedRegion\(\{raw\.length\(\),suggestion\.length\(\)\}\)/);
 assert.match(panel,/constexpr float radius=5\.f/);
 assert.match(app,/!updaterProbeMode_&&!sessionLifecycleShuttingDown_\)\s*browserHost_->restoreStartup\(\)/);
 assert.match(app,/op=="YOUTUBE"\)browserHost_->openYouTube\(\)/);
 assert.match(ribbon,/ribbonBrowserMenuYouTube/);
 assert.match(ribbon,/op==='YOUTUBE'\?'root':'view'/);
});

test("WebView docks Browser below the measured full-width WebView ribbon",()=>{
 const fs=require("node:fs"),path=require("node:path");
 const read=p=>fs.readFileSync(path.join(__dirname,"..",p),"utf8");
 const app=read("src/Main.cpp"),ribbon=read("site/preview-v2/assets/clean-ribbon-v6.js");
 const host=read("src/browser/WebViewBrowserHost.h");
 assert.match(ribbon,/bar\.getBoundingClientRect\(\)\.bottom/);
 assert.match(ribbon,/operation:'RIBBON_METRICS',navigationBottom,commandsBottom/);
 assert.match(app,/double\(args\.getProperty\("commandsBottom",0\)\),mixerZoom_\.factor\(\)/);
 assert.match(host,/const int ribbon=juce::jlimit\(0,area\.getHeight\(\),ribbonBottom_\);/);
 assert.match(host,/belowMixerRibbon\(base,ribbon\)/);
 assert.match(host,/workspace_\.place\(area,present,pane\)/);
});


test("The Browser is a body-only child; the original ribbon and caption stay interactive",()=>{
 const {readFileSync}=require("node:fs"),{join}=require("node:path");
 const read=p=>readFileSync(join(__dirname,"..",p),"utf8");
 const host=read("src/browser/WebViewBrowserHost.h");
 const app=read("src/Main.cpp");
 const ribbon=read("site/preview-v2/assets/clean-ribbon-v6.js");
 const css=read("scripts/clean_ribbon_v6.css");
 const toolbar=read("src/browser/NativeBrowserWorkspace.h");
 assert.match(host,/dockPane_\.addToDesktop\(0,parent\)/);
 assert.match(host,/position\(dockWindow,HWND_TOP,dockBounds,0\)/);
 assert.match(host,/mixerPlane_\.addAndMakeVisible\(mixer_\);/);
 assert.match(app,/setProperty\("dockBodyWidth",browserHost_->dockBodyWidth\(\)\)/);
 assert.match(ribbon,/app.style.setProperty\('--armix-dock-body-width',width\+'px'\)/);
 assert.match(ribbon,/header.append\(caption\)/);
 assert.match(css,/\.app\[data-armix-browser-docked\] > :is\(\.console-pane,\.status-bar\)\s*\{/);
 assert.doesNotMatch(host,/DockCaption|shellOwnsWindowButtons/);
 assert.doesNotMatch(toolbar,/hideButton|closeButton\.setComponentID/);
 assert.doesNotMatch(toolbar,/dockL\.onClick|dockR\.onClick|floatButton\.onClick|nav\.expanded/);
 assert.match(toolbar,/m\.addSectionHeader\("Browser placement"\);[\s\S]*?m\.addItem\(5,"Dock left"[\s\S]*?m\.addItem\(6,"Dock right"[\s\S]*?m\.addItem\(7,toolbarFloating_\?"Dock back":"Float"\);/);
});

test("Inline popups hide the whole Browser presentation without manipulating media",()=>{
 const {readFileSync}=require("node:fs"),{join}=require("node:path");
 const read=p=>readFileSync(join(__dirname,"..",p),"utf8");
 const host=read("src/browser/WebViewBrowserHost.h");
 const app=read("src/Main.cpp");
 const ribbon=read("site/preview-v2/assets/clean-ribbon-v6.js");
 const bridge=read("web/approved-native-bridge.js");
 assert.match(ribbon,/operation:'SHELL_FOREGROUND',modal:modal\|\|overflow,regions/);
 assert.match(ribbon,/role="dialog"/);
 assert.match(bridge,/root.setAttribute\("data-armix-mixer-foreground",""\)/);
 assert.match(app,/setMixerForeground\(bool\(modal\),regions.getArray\(\)\)/);
 assert.match(host,/position\(dockWindow,HWND_TOP,dockBounds,0\)/);
 const workspace=read("src/browser/NativeBrowserWorkspace.h");
 assert.match(ribbon,/selector='#pluginBrowser,/);
 assert.match(host,/mixerModalActive_\|\|!foregroundCss_\.empty\(\)/);
 assert.match(host,/setBrowserPeerOccluded\(dockHandle_,browserOccluded\)/);
 assert.match(host,/workspace_\.setForegroundOcclusion\(browserForegroundOccluded\(\)\)/);
 assert.doesNotMatch(host,/clipChild\(dockHandle_/);
 assert.match(workspace,/if\(!occluded\)return SetWindowRgn\(peer,nullptr,TRUE\)/);
 assert.match(workspace,/CreateRectRgn\(0,0,0,0\)/);
 assert.match(workspace,/setBrowserPeerOccluded\(hwnd,occluded\)/);
 const suppress=workspace.split("void setForegroundOcclusion")[1].split("void suspendDockPresentation")[0];
 assert.doesNotMatch(suppress,/setVisible|syncPresentation|save|model/);
 assert.match(host,/clipChild\(bodyHandle_,bodyPixels_\)/);
 assert.match(host,/CombineRgn\(region,region,part,RGN_DIFF\)/);
 assert.doesNotMatch(host,/SetWindowRgn\((mixerWindow|foreground|dockedMixerHandle_)|RGN_OR/);
 assert.doesNotMatch(host,/HWND_TOPMOST|setMixerModalActive|syncDockVisibility/);
 const transition=host.split("void setMixerForeground")[1].split("double dockBodyWidth")[0];
 assert.doesNotMatch(transition,/workspace_\.(toggle|hide|close|save|open)/);
});

test("Browser startup requests MAIN only on playback or a verified startup fallback",()=>{
 const fs=require("node:fs"),path=require("node:path");
 const read=p=>fs.readFileSync(path.join(__dirname,"..",p),"utf8");
 const app=read("src/Main.cpp"),engine=read("src/LiveAudioEngine.h");
 const service=app.split("void serviceBrowserMediaIntent()")[1].split("void requestAutomaticMain")[0];
 assert.match(app,/onAudioPrepare=\[this\]\{queueBrowserMedia\(false\);\}/);
 assert.match(app,/onAudioRequested=\[this\]\{queueBrowserMedia\(true\);\}/);
 assert.match(service,/if\(operatorOutputMuted_\)browserMediaPlaybackRequested_=false;/);
 assert.match(service,/if\(std::exchange\(browserMediaPlaybackRequested_,false\)\|\|startupBrowserFallbackCurrent\(\)\|\|vendorSafePlaybackCurrent\(\)\)\s*requestAutomaticMain\(false\);/);
 assert.match(service,/const bool safeBefore=vendorSafePlaybackCurrent\(\);/);
 assert.match(app,/vendorSafeAutoArmReceiptCurrent\(true,/);
 assert.match(app,/const bool startupMedia=startupBrowserFallbackCurrent\(\)&&engine_.browserInputChannel\(\).value;/);
 assert.match(app,/error=="NEEDS_REMAP: saved MAIN pair unavailable on the active playback pins"&&\s*engine_.verifiedColdAsioMediaStarter\(\)/);
 assert.match(service,/if\(!mixerSessionStartupInspected_/);
 assert.match(engine,/\(!browserSource&&!disarmed&&liveOutputArmFault\(false\)\.isNotEmpty\(\)\)/);
 assert.match(read("web/approved-native-bridge.js"),/label:"Browser Audio",mode:"BROWSER"/);
});

test("Focused browser consumes native key messages before JUCE can synthesize another event",()=>{
 const {readFileSync}=require("node:fs"),{join}=require("node:path");
 const read=p=>readFileSync(join(__dirname,"..",p),"utf8");
 const host=read("src/browser/NativeBrowserWorkspace.h");
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 assert.match(host,/hasKeyboardFocus\(false\)&&\s*GetFocus\(\)==hwnd\)/);
 assert.match(host,/self\.forwardNativeKey\(msg,w,l\);\s*return 0;/);
 assert.match(host,/focusLost\(FocusChangeType\)override\{\s*#if defined\(_WIN32\)\s*detachKeyPeer\(\)/);
 assert.match(host,/if\(keyPeer_&&GetFocus\(\)==keyPeer_\)return true/);
 const legacy=host.split('if(!session_.hasNativeKeyProtocol()){')[1]?.split('const auto phase=')[0];
 assert.match(legacy,/if\(text\)\{[\s\S]*session_\.send\(Action::key,scan==-1\?VK_PACKET:scan&255,int\(key\)/);
 assert.match(legacy,/else if\(down&&key!=VK_PROCESSKEY&&key!=VK_PACKET/);
 assert.match(host,/text\?KeyMail::KeyPhase::text:down\?KeyMail::KeyPhase::down:KeyMail::KeyPhase::up/);
 assert.match(broker,/baseReady=1\|Mail::nativeKeyProtocol\|Mail::pauseMediaProtocol\|Mail::mediaToggleProtocol;/);
 assert.match(broker,/Mail::store\(ui_\.ready,baseReady\);/);
 const separate=broker.split('if(e.c!=int(Mail::KeyPhase::legacy)){')[1]?.split('MapVirtualKeyW')[0];
 assert.ok(separate);
 assert.equal((separate.match(/->SendKeyEvent\(/g)||[]).length,1);
});

// DLMS replaces only the command/body region, never the shared application tabs.
test("DLMS keeps the measured navigation and uses a native logical viewport",()=>{
 const app=read("src/Main.cpp"),dlms=read("src/lms/NativeDlmsWorkspace.h");
 assert.match(app,/dlmsNavigationCss_\*zoom/);
 assert.match(app,/setBodyWorkspace\(dlmsWorkspaceActive_\?dlmsViewport_\.get\(\):nullptr,/);
 assert.match(app,/area\.withTrimmedTop\(editorRibbon\)/);
 assert.match(app,/setContentNonOwned\(&mixerShell_,false\)/);
 assert.match(app,/mixerShell_\.addAndMakeVisible\(browser_\)/);
 assert.match(app,/mixerShell_\.addChildComponent\(\*dlmsViewport_\)/);
 assert.match(app,/content->getLocalBounds\(\)/);
 const ribbon=read("site/preview-v2/assets/clean-ribbon-v6.js"),host=read("src/browser/WebViewBrowserHost.h");
 assert.match(ribbon,/\['mixer','Mixer'\]/);
 assert.match(ribbon,/navigationBottom:header\.getBoundingClientRect\(\)\.bottom/);
 assert.match(ribbon,/toggleAttribute\('data-armix-native-body',id==='dlms'\|\|id==='audioeditor'/);
 assert.match(host,/bodyPane_\.addToDesktop\(0,parent\)/);
 assert.match(host,/position\(hwnd,HWND_TOP,body,0\)/);
 assert.match(host,/bodyPane_\.setOpaque\(true\)/);
 assert.match(host,/bp->handleMovedOrResized\(\)/);
 assert.match(host,/bodyPeer=!bodyView->getLocalBounds\(\)\.isEmpty\(\)/);
 assert.match(host,/auto body=area\.withTrimmedTop\(ribbon\)/);
 assert.match(host,/r\.getIntersection\(bounds\)\.translated\(-bounds\.getX\(\),-bounds\.getY\(\)\)/);
 assert.match(host,/mixer_\.setBounds\(mixerPlane_\.getLocalBounds\(\)\)/);
 assert.doesNotMatch(host,/mixer_\.setBounds\([^\n]*withHeight/);
 assert.match(dlms,/body_\.setTransform\(juce::AffineTransform::scale/);
 assert.match(dlms,/g\.setOpacity\(1\.f\);[^\n]*\n\s*g\.drawImage\(cap_/);
 assert.match(dlms,/if\(!dspRect\(\)\.contains\(at\)\)return;/);
 assert.match(dlms,/followOutput\(p\.outputId\)/);
});

// V7.6: exact photographic JPEG with flat cap; no convex gradient or duplicate device selector.
test("DLMS brushed steel and real device-first controls preserve hardware assets",()=>{
 const dlms=read("src/lms/NativeDlmsWorkspace.h"),app=read("src/Main.cpp");
 const sharedPad=read("src/lms/DlmsHardwarePad.h");
 const surface=dlms.slice(dlms.indexOf("static void chamfer("),dlms.indexOf("static void tile("));
 assert.match(surface,/g\.fillPath\(top\);g\.setColour\(shade\);g\.fillPath\(bottom\)/);
 assert.match(sharedPad,/path\.addRoundedRectangle\(face,2\.f\)/);
 assert.match(dlms,/asset\("geq31_brushed_metal\.jpg"\)/);
 assert.match(sharedPad,/drawImage\(buttonMetal_,face,juce::RectanglePlacement::fillDestination\)/);
 assert.doesNotMatch(sharedPad,/ColourGradient|setTiledImageFill|DropShadow/);
 assert.match(dlms,/FADER-ARI-SILVER\.png/);
 assert.match(dlms,/dlms-v72-speaker-skeleton\.png/);
 assert.doesNotMatch(dlms,/picker\(g,deviceKey\(\)/);
 assert.match(read("src/lms/NativeAfsPanel.h"),/paintDlmsPadFace/);
 assert.match(dlms,/picker\(g,port,label,/);
 assert.match(dlms,/auto label=juce::String\("Select output"\)/);
 assert.doesNotMatch(dlms,/externalDriverRow|menuExternal_=|Choose device >|menuDeviceKey|openDevicePicker|choosingDevice_/);
 assert.match(dlms,/void openPorts\([\s\S]*?engine_\.scanDlmsWasapi\(\);loadExternalInventory\(\);/);
 assert.match(dlms,/if\(i>=externalStartRow\(\)\)\{/);
 assert.match(dlms,/menuDevice_\+" \/ "\+port\.name/);
 assert.match(dlms,/label=juce::String\(device.name.c_str\(\)\);/);
 assert.match(dlms,/engine_\.dlmsWasapiSharesMonitor\(device\)\?"SUM MON"/);
 assert.doesNotMatch(dlms,/juce::String\("Not assigned"\)/);
 assert.match(dlms,/faderBay\(strip\(i\)\)\.contains\(at\)/);
 assert.match(dlms,/mainMeterRows\(geo_\.main\.h\)/);
 assert.match(dlms,/const bool down=enabled&&r\.contains\(pressedAt_\),lit=enabled&&\(down\|\|on\|\|selected\)/);
 assert.match(dlms,/stripCapGeometry\(laneLayout\(strip\(i\)\)\)/);
 assert.match(sharedPad,/const auto face=dlmsKeyCap\(r\)\.toFloat\(\)/);
 assert.match(dlms,/const auto legend=dlmsKeyCap\(r\)/);
 assert.match(dlms,/R muteKey\(int i\)const \{return rackRow\(i,4\);\}/);
 assert.match(dlms,/0xff181c1f/);
 assert.match(dlms,/faderSprite_\(asset\("dlms-v76-ari-cast-2x\.png"\)\)/);
 assert.match(dlms,/drawImage\(faderSprite_,dst,juce::RectanglePlacement::stretchToFit\)/);
 assert.match(dlms,/view\.faderSprite_\.getWidth\(\)!=98\|\|view\.faderSprite_\.getHeight\(\)!=182/);
 assert.match(read("src/lms/DlmsWorkspaceLayout.h"),/dlmsCommandHeight=30/);
 assert.match(dlms,/repaint\(meterBox\(s\)\);repaint\(clipKey\(s\)\)/);
 assert.doesNotMatch(read("CMakeLists.txt"),/dlms-v71-(keys|pfl)\.png/);
 assert.match(dlms,/colour\(i\)\.withAlpha\(\.55f\)/);
 assert.doesNotMatch(dlms,/hardwareKey\(g,keyRow\(s,[12]\)/);
 assert.doesNotMatch(dlms,/expectedDeviceGeneration|onDeviceApply|deviceApplyAck|enable all device outputs/i);
 assert.doesNotMatch(app,/dlmsWindow_->(?:onDeviceApply|deviceApplyAck|onDeviceInventory)/);
 assert.match(dlms,/model_\.selectPort\(menuRev_,menuEpoch_,id,p\.physical,p\.name,muted\)/);
 assert.match(dlms,/MAIN stays unchanged/);
});

test("DLMS FIELD uses production-style heap lifetime for large native engine",()=>{
 const dlms=read("src/lms/NativeDlmsWorkspace.h");
 const start=dlms.indexOf("static int fieldQualification(");
 const smoke=dlms.slice(start,dlms.indexOf("void paint(juce::Graphics& g)override",start));
 assert.match(smoke,/auto engineOwner=std::make_unique<LiveAudioEngine>\(\)/);
 assert.match(smoke,/auto viewOwner=std::make_unique<NativeDlmsWorkspace>\(engine\)/);
 assert.doesNotMatch(smoke,/LiveAudioEngine\s+\w+\s*;/);
});

test('Record has one shared shell and follows Mixer',()=>{
 const fs=require('node:fs'),path=require('node:path');
 const read=p=>fs.readFileSync(path.join(__dirname,'..',p),'utf8');
 const app=read('src/Main.cpp'),ribbon=read('site/preview-v2/assets/clean-ribbon-v6.js');
 assert.doesNotMatch(app,/if\(armix::browser::WebViewBrowserHost::featureAvailable\(\)\)\{\s*browserHost_=/);
 assert.match(app,/browserHost_=std::make_unique<armix::browser::WebViewBrowserHost>/);
 assert.match(ribbon,/names\.splice\(1,0,\['audioeditor','Record'\]\)/);
 assert.match(read('engine/audio_editor/WorkspacePlacement.h'),/g\.editor=\{0,ribbonBottom,width,body\}/);
 assert.match(app,/audioEditorView_->setPlacementFeedback\(editorPlacement_\.desired,editorEffective_\)/);
});

test("Ribbon click and native window drag remain separate gestures",()=>{
 const ribbon=read("site/preview-v2/assets/clean-ribbon-v6.js");
 const block=ribbon.split("   let start=null,suppressDragClick=false;")[1]?.split("   tabs.addEventListener('dblclick'")[0];
 assert.ok(block);
 const ev=()=>{const listeners={};return {addEventListener(n,f){listeners[n]=f;},emit(n,e){listeners[n]?.(e);}};};
 const tabs=ev(),win=ev(),sent=[];
 new Function("tabs","window","windowAdmitted","windowMaximised","windowSend","let start=null,suppressDragClick=false;"+block)(tabs,win,true,false,op=>sent.push(op));
 const target={closest:()=>true};
 const pointer=(x=0,buttons=1)=>({pointerId:7,pointerType:"mouse",isPrimary:true,button:0,buttons,target,screenX:x,screenY:0});
 const click=detail=>({detail,preventDefault(){this.prevented=true;},stopImmediatePropagation(){this.stopped=true;}});
 tabs.emit("pointerdown",pointer());
 win.emit("pointermove",pointer(4));
 win.emit("pointerup",pointer(4,0));
 const tap=click(1);tabs.emit("click",tap);assert.equal(tap.stopped,undefined);assert.deepEqual(sent,[]);
 tabs.emit("pointerdown",pointer());win.emit("pointermove",pointer(5));win.emit("pointermove",pointer(9));win.emit("pointerup",pointer(9,0));
 const keyboard=click(0);tabs.emit("click",keyboard);assert.equal(keyboard.stopped,undefined);
 const dragEnd=click(1);tabs.emit("click",dragEnd);assert.equal(dragEnd.stopped,true);assert.deepEqual(sent,["BEGIN_MOVE"]);
});

test("Record audition uses verified physical MAIN after programme fan-out without MON",()=>{
 const engine=read("src/LiveAudioEngine.h");
 const dry=read("src/LiveDryRoutingLab.h");
 const workspace=read("src/audio_editor/NativeAudioEditorWorkspace.h");
 const pos=engine.indexOf("if(editorAudition){");
 assert.ok(pos>engine.indexOf("secondaryProgrammeAppliedTicket_.store(valid?secondaryTicket:0"));
 const block=engine.slice(pos,engine.indexOf("// Reuse the exact post-DSP/fade peaks",pos));
 assert.match(block,/editorMainReady&&outputGate\.hardware/);
 assert.match(block,/editorMainMix_\.apply\(outputLease\.epoch,key,physicalMain\[0\],physicalMain\[1\]/);
 assert.doesNotMatch(block,/nativeMonitor|pflOutputAllowed|routedFxMove/);
 assert.match(dry,/editorMainReady&&channelIdRender&&!masterMuted&&!splitMain&&!missingMain/);
 assert.match(workspace,/PLAYBACK \/ MAIN/);
 assert.doesNotMatch(workspace,/Select \/ enable isolated MON/);
});

test("Remembered application source restores only the selected image into an eligible mixer strip",()=>{
 const host=read("src/Main.cpp"), catalog=read("src/ApplicationInputCatalogWin.h");
 const dry=read("src/LiveDryRoutingLab.h");
 assert.match(host,/application-input-v1-.*\.json/);
 const save=host.slice(host.indexOf("void saveApplicationPreference()"),host.indexOf("void clearApplicationPreferenceFor"));
 assert.match(save,/setProperty\("executable",rememberedApplication_->executable\)/);
 assert.doesNotMatch(save,/creationTime|\.pid|requestId/);
 assert.match(catalog,/row\.executable\.compareIgnoreCase\(image\)!=0[\s\S]*if\(result\)return \{\}/);
 assert.match(host,/safe->mixerSessionId_!=session\|\|safe->applicationIntentRevision_!=intent/);
 assert.match(host,/stageApplicationCapture\(std::move\(\*choice\),preference\.channel/);
 assert.match(host,/clearApplicationPreferenceFor\(armix::mixer::ChannelId\{id\}\)/);
 assert.match(dry,/p\.id==id&&\!\(application\|\|parked\)/);
 assert.match(dry,/logicalInputs_\.assignedPort\(id.value\)/);
 const native={admitted:true,raw:{applicationInputWaitingChannel:"7",applicationInputWaitingLabel:"Brave (waiting)"}};
 const project=(id,source={sourceFormat:"NONE"})=>vm.readbackBindings({native,channel:{id,role:"INPUT",source},channels:[],targets:[],inputLabel:()=>"Hardware IN"});
 assert.equal(project("7").input,"Brave (waiting)");
 assert.equal(project("8").input,"None");
 assert.equal(project("7",{sourceFormat:"MONO",portId:"in:1"}).input,"Hardware IN");
});

test("DLMS WASAPI publishes only protected PCM through the shared render-only endpoint owner",()=>{
 const engine=read("src/LiveAudioEngine.h"), dry=read("src/LiveDryRoutingLab.h");
 const ws=read("src/lms/NativeDlmsWorkspace.h"), sink=read("engine/device/DlmsWasapiSink.h");
 const choice=engine.slice(engine.indexOf("bool selectDlmsWasapi("),engine.indexOf("juce::String dlmsPlaybackDevice()"));
 assert.match(choice,/extWasapi_\.open\(target,device->getName\(\),epoch,rate,period,true\)/);
 assert.doesNotMatch(choice,/applyCustomAudioDevice|setAudioDeviceSetup|secondaryOutput_\.(?:open|arm)\(/);
 assert.match(choice,/if\(dlmsWasapiSharesMonitor\(target\)\)/);
 assert.match(engine,/target\.valid\(\)&&secondaryOutput_\.ready\(\)&&secondaryOutput_\.endpointId\(\)==target\.id/);
 assert.match(choice,/if\(monitor->wasStandalone\)secondaryOutput_\.stop\(\)/);
 assert.ok(choice.indexOf("secondaryOutput_.stop()")<choice.indexOf("extWasapi_.open("));
 const stream=engine.slice(engine.indexOf("juce::String connectSecondaryOutput("),engine.indexOf("bool hasSecondaryProgrammeSource()"));
 assert.ok(stream.indexOf("dlmsOwnsWasapiEndpoint(selected,expectedEndpointId)")>=0);
 assert.ok(stream.indexOf("dlmsOwnsWasapiEndpoint(selected,expectedEndpointId)")<stream.indexOf("secondaryOutput_.open("));
 assert.match(stream,/dlmsOwnsWasapiEndpoint\(\{\},secondaryOutput_\.endpointId\(\)\)/);
 assert.match(engine,/matches\(dlmsWasapiPending_->target\)\)\|\|\s*std::any_of\(dlmsWasapiRoutes_\.begin\(\),dlmsWasapiRoutes_\.end\(\),\[&\]\(const auto& r\)\{return matches\(r.target\);\}\)/);
 assert.match(engine,/if\(p.monitor&&p.monitor->wasStandalone&&monitorSelectionCurrent\(\*p.monitor,p.epoch\)&&\s*!secondaryOutput_\.ready\(\)\)\{\s*secondaryOutput_\.openShared/);
 assert.match(engine,/extBlock\.usesProtectedMonitor\(secondaryTicket\)[\s\S]*?extBlock\.protectedMonitorRendered\(secondaryTicket\)/);
 assert.match(engine,/extWasapi_\.finish\(extBlock,routed&&outputGate\.hardware/);
 assert.doesNotMatch(engine,/DlmsWasapiSink dlmsWasapi_/);
 assert.match(dry,/wasapiExt->addProtectedMonitor\(protectedMonitorTicket,offset,n,pcm\[0\],pcm\[1\]\)/);
 assert.ok(dry.indexOf("wasapiExt->addProtectedMonitor(")<dry.indexOf("dlmsRender.process("));
 assert.match(dry,/wasapiExt->speakerLaneFeed\(lane,offset,n\)/);
 assert.match(dry,/wasapiExt->installSpeakerLanes\(offset,n,processed\)/);
 assert.match(dry,/dest\[lane\]=dlmsAuxiliary\[lane\]\+offset/);
 assert.match(dry,/dlmsRender\.process\([^;]*occupied&~shared,dest,feed,auxFeed,stamps\)/);
 assert.match(ws,/engine_\.keepDlmsDirectRoute\(id\)/);
 assert.match(sink,/LiveSecondaryOutputDevice output_;/);
});

test("DLMS worker owns COM and the real shell timer commits its selected endpoint",()=>{
 const engine=read("src/LiveAudioEngine.h"), shell=read("src/Main.cpp");
 const ws=read("src/lms/NativeDlmsWorkspace.h"), sink=read("engine/device/DlmsWasapiSink.h");
 const worker=sink.slice(sink.indexOf("    void run(){"),sink.indexOf("    LiveSecondaryOutputDevice output_;"));
 assert.match(sink,/inventory_\.reset\(\);scanPending_=true/);
 assert.match(ws,/const int slots=menuExternalAvailable_\?menuRows\(\)/);
 assert.match(worker,/CoInitializeEx\(nullptr,COINIT_MULTITHREADED\)/);
 assert.match(worker,/~Apartment\(\)\{if\(SUCCEEDED\(result\)\)CoUninitialize\(\);\}/);
 assert.ok(worker.indexOf("} apartment;")<worker.indexOf("output_.open("));
 assert.match(worker,/if\(error\.isEmpty\(\)&&\(!c.keepVerifiedStream\|\|close\|\|output_\.faulted\(\)\|\|!output_\.ready\(\)\|\|\s*output_\.endpointId\(\)!=c.selected.id\)\)\s*error=output_\.open\(name,c.primary,c.rate,c.period,c.selected.id\);/);
 assert.match(worker.trimEnd(),/output_\.stop\(\);\s*\}$/);
 assert.match(shell,/servicePendingDeviceApply\(\);[^\n]*\n\s*if\(deviceApply_\.busy\(\)\)return;\s*#if defined\(ARMIX_NATIVE_MIXER_PRIMARY\)\s*if\(nativeAudioIoInventoryPending_&&!sessionLifecycleShuttingDown_&&!updaterProbeMode_&&\s*!nativeShowBusy_&&!studioBackupBusy_&&!mixerSessionWorker_\.busy\(\)&&!automaticDriverLifecycleBlocked\(\)\)\{\s*nativeAudioIoInventoryPending_=false;\s*emitDeviceInventory\(false\);\s*\}\s*#endif\s*const bool extSelected=engine_\.serviceDlmsEndpointControl\(\);/);
 assert.match(engine,/bool serviceDlmsEndpointControl\(\) \{\s*const bool selected=pollExtWasapi\(\);\s*pollDlmsWasapi\(\);\s*return selected;\s*\}/);
 assert.match(engine,/dlmsWasapiFailed_=DlmsWasapiFailure\{p\.id,p\.label\};/);
 assert.match(ws,/pending\.label\+" \(opening\)"/);
 assert.match(ws,/pending\.label\+" \(unavailable\)"/);
 assert.match(ws,/picker\(g,port,label,menuId_==p\.outputId,r!=nullptr&&!opening\)/);
});

test("DLMS persists the per-session design and output intent without serializing a live route",()=>{
 const host=read("src/Main.cpp"), engine=read("src/LiveAudioEngine.h");
 const local=read("src/lms/DlmsLocalProfile.h"), ws=read("src/lms/NativeDlmsWorkspace.h");
 assert.match(local,/dlms-local-/);
 assert.match(local,/Codec::decodeDlmsDesign/);
 assert.match(local,/tmp\.overwriteTargetFileWithTemporary\(\)/);
 assert.doesNotMatch(local,/setProperty\("(epoch|ordinal|armed|ticket)"/);
 assert.match(host,/flushDlmsProfile\(\); \/\/ before session and audio-engine teardown/);
 assert.match(host,/LocalDlmsProfileStore::fileFor\(settingsDirectory\(\),dlmsProfileSession_\)/);
 assert.match(host,/if\(!operatorOutputMuted_\)engine_\.serviceDlmsLocalRecall\(\)/);
 const recall=engine.slice(engine.indexOf("void serviceDlmsLocalRecall()"),engine.indexOf("void scanDlmsWasapi()"));
 assert.match(recall,/!wantsMainContinuation\(\)\|\|isOutputMuted\(\)/);
 assert.match(recall,/dlmsPlaybackDevice\(\)==intent\.device&&dlmsDirectIdentity\(\)==intent\.identity/);
 assert.match(recall,/selectDlmsWasapi\(dlmsDesignRevision\(\),ep,id,target,intent\.pin,intent\.mute\)/);
 assert.doesNotMatch(recall,/armSecondaryOutput|setAudioDeviceSetup|requestMain/);
 assert.match(engine,/rememberDlmsWasapi\(p\.id,p\.target,p\.side,p\.mute\)/);
 assert.match(ws,/engine_\.dlmsSavedMute\(id\)/);
});

test('Browser startup keeps distinct component, engine and first-frame failure messages',()=>{
 const host=read('src/browser/WebViewBrowserHost.h');
 const workspace=read('src/browser/NativeBrowserWorkspace.h');
 assert.match(host,/Browser component setup timed out/);
 assert.match(workspace,/now-startedAt_>=25000&&\(!ready\|\|!heartbeat\)[\s\S]*?Browser engine did not respond/);
 assert.match(workspace,/now-startedAt_>=25000&&desiredVisible_&&!firstWebsiteAt_[\s\S]*?Browser engine ready but no frame/);
 assert.match(workspace,/browserHeartbeatExpired\(now,heartbeat\)[\s\S]*?Browser unresponsive - reopen to retry",true/);
});

test("optional Browser filter is acknowledged and does not control media",()=>{
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 const panel=read("src/browser/NativeBrowserWorkspace.h");
 const mailbox=read("engine/browser/BrowserViewportMailboxWin.h");
 assert.match(mailbox,/zoom,pauseMedia,setAdFilter/); // append without altering wire offsets
 assert.match(panel,/flags&Mail::adFilterProtocol/); // old brokers don't receive the event
 const hook=broker.split('GetResourceRequestHandler(')[1].split('void OnAfterCreated')[0];
 assert.match(hook,/!filterActive_.*isDownload/);
 assert.match(hook,/isNavigation&&kind!=8/);
 assert.match(hook,/requestInitiator\.ToString\(\)/);
 const types=broker.split('static int filterKind(')[1].split('void syncAdFilter')[0];
 assert.deepEqual(types.match(/RT_[A-Z_]+/g),["RT_SCRIPT","RT_IMAGE","RT_MEDIA","RT_SUB_FRAME","RT_OBJECT","RT_SUB_RESOURCE","RT_FAVICON","RT_STYLESHEET","RT_FONT_RESOURCE","RT_XHR","RT_PING"]);
 const extra=types.split('#if defined(ARMIX_BROWSER_BRAVE_STANDARD)')[1].split('#endif')[0];
 assert.match(extra,/RT_XHR/);
 assert.match(extra,/RT_PING/);
 assert.match(hook,/request->GetMethod\(\)!="GET"/);
 assert.match(hook,/!request\|\|!frame/);
 const rust=read("tools/browser-source-probe/ad_filter/src/document.rs");
 assert.match(rust,/youtube_initiator\(source\)/);
 assert.match(rust,/req\.source_hostname_hashes\.is_none\(\)/);
 assert.match(rust,/force_first_party\|\|request\.is_third_party/);
 const toggle=broker.split('case O::setAdFilter:')[1].split('case O::mouseMove:')[0];
 assert.match(toggle,/setFilterWanted\(e.a!=0\)/);
 const request=broker.split('void setFilterWanted(')[1].split('bool waitingForPageFilter')[0];
 assert.match(request,/armix_ad_filter_begin\(\)/);
 assert.doesNotMatch(request,/Reload|audio_|pausePageMedia|LoadURL/);
 assert.doesNotMatch(toggle,/Reload|audio_|pausePageMedia|LoadURL/);
});

test("Browser Shields shows observed site, acknowledged site receipt and separate global preference",()=>{
 const panel=read("src/browser/NativeBrowserWorkspace.h");
 const view=read("src/browser/BrowserShieldsPanel.h");
 assert.match(panel,/shield\.setBounds\(rect\(nav\.shields\)\)/);
 assert.match(panel,/CallOutBox::launchAsynchronously\(std::move\(panel\),shield\.getScreenBounds\(\),nullptr\)/);
 assert.match(panel,/lastObservedUrl_\.isNotEmpty\(\)&&session\.running\(\)[\s\S]{0,100}?juce::URL\(lastObservedUrl_\)\.getDomain\(\)/);
 assert.match(panel,/adBlockedNetworkCount\(\)[\s\S]{0,300}?adNetworkReceiptProtocol[\s\S]{0,280}?adNetworkCountMask/);
 assert.match(panel,/out\.globalActive=session\.adFilterPreference\(\)/);
 assert.match(panel,/out\.active=master==Master::inheritedOn\|\|master==Master::explicitOn/);
 assert.match(panel,/Shields aktif untuk situs ini/);
 assert.match(panel,/Hitungan belum tersedia/);
 assert.match(panel,/Scriptlet profil asli aktif di halaman ini; iklan video belum terverifikasi/);
 assert.match(panel,/session\.toggleAdFilter\(\)[\s\S]{0,100}?onFilterPreference/);
 assert.match(view,/canToggle=false, active=false, canInspect=false/);
 assert.match(view,/inspectButton_\.setVisible\(helpExpanded_&&state_\.canInspect&&bool\(inspect_\)\)/);
 assert.match(view,/paintText\(g,"Blokir domain phishing"/);
 assert.match(view,/state_\.phishingAvailable/);
 assert.match(view,/Daftar lokal global; bukan Safe Browsing\./);
 assert.match(view,/"Matikan JavaScript \(mode ketat\)"/);
 assert.match(view,/scriptButton_\.setToggleState\(s\.scriptBlocked,juce::dontSendNotification\)/);
 assert.match(view,/drawRow\(g,y,"Blokir fingerprinting",true\)/);
 assert.match(view,/Belum tersedia/);
 assert.match(view,/defaultsButton_\.onClick=flip;/);
 assert.match(view,/toggleButton_\.onClick=siteFlip;trackerButton_\.onClick=siteFlip;/);
 assert.match(view,/editSite_\(shownSiteToken_,state_\.active\?1:2\)/);
 assert.match(view,/defaultsButton_\.setToggleState\(s\.globalActive,juce::dontSendNotification\)/);
 assert.doesNotMatch(view,/setClickingTogglesState\(true\)/);
});

test("Shields page inspection is explicit, exact-URL, and independent of the network counter",()=>{
 const panel=read("src/browser/NativeBrowserWorkspace.h");
 const probe=panel.split("bool probeAdPage(")[1].split("AdPageReceipt adPageReceipt(")[0];
 assert.match(panel,/flags&Mail::adPageReceiptProtocol/);
 assert.match(panel,/url==lastConfirmedUrl_/);
 assert.match(panel,/url==adProbeUrl_&&canProbeAdPage\(url\)/);
 assert.match(probe,/Mail::Op::probeAdPage/);
 assert.doesNotMatch(probe,/reload|pause|zoom/i);
 assert.match(panel,/out\.canInspect=out\.active&&session\.canProbeAdPage\(lastObservedUrl_\)/);
 assert.match(panel,/Data iklan disaring\. Ini bukan hitung iklan video\./);
});

test("Shields saves exact painted-site policy for explicit refresh, not by interrupting audio",()=>{
 const workspace=read("src/browser/NativeBrowserWorkspace.h");
 const panel=read("src/browser/BrowserShieldsPanel.h");
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 const edit=workspace.split("void updateSiteException(")[1].split("void dismissShields()")[0];
 assert.match(workspace,/paintedUrl==lastConfirmedUrl_[\s\S]{0,200}siteMasterSupported\(\)/);
 assert.match(workspace,/siteMasterGeneration_==generation_&&siteMasterUrl_==url&&\(ack>>8\)==siteMasterToken_/);
 assert.match(broker,/e\.a>0&&frame&&url==frame->GetURL\(\)\.ToString\(\)&&webUrl\(url\)&&CefParseURL/);
 assert.match(edit,/token!=session\.siteExceptionToken\(lastObservedUrl_\)/);
 assert.match(edit,/loadSiteExceptions\(next\)[\s\S]*?next\.overrideFor\(host\)!=savedSitePolicy_\.overrideFor\(host\)/);
 assert.match(edit,/next\.setOverride\(host,intent==0\?Rule::inherit:intent==1\?Rule::off:Rule::on\)/);
 assert.match(edit,/storeSiteExceptions\(next\)[\s\S]*?markSiteMasterDirty\(\);siteMessage_="Tersimpan\. Klik Refresh Browser untuk menerapkan\."/);
 assert.doesNotMatch(edit,/session\.(stop|start|send|setAdFilter|toggleAdFilter|closeByUser)\s*\(/);
 assert.match(workspace,/juce::TemporaryFile pending\(target\)[\s\S]{0,650}replaceFileIn\(target\)[\s\S]{0,300}confirmation\.view\(\)==text\.view\(\)/);
 assert.match(panel,/!state_\.siteInherited\)editSite_\(shownSiteToken_,0\)/);
 assert.match(broker,/SiteExceptions::fileName/);
 assert.match(broker,/adNetworkReceiptProtocol\|Mail::adSitePolicyProtocol/);
});

test("production BrowserRuntime uses authenticated Brave Standard without fallback claims",()=>{
 const job=read(".github/workflows/native-mixer-hardware.yml").split("  windows-browser-companion:")[1].split("  # Joins already-tested")[0];
 assert.match(job,/prepare_signed_brave_profile[.]ps1/);
 assert.match(job,/ARMIX_BRAVE_EXPECT_STANDARD: '1'/);
 assert.match(job,/-DARMIX_BROWSER_DOCUMENT_FILTER=ON -DARMIX_BROWSER_BRAVE_STANDARD=ON/);
 assert.match(job,/--brave-source-archive \$env:ARMIX_BRAVE_PROFILE_ARCHIVE --brave-profile-sha/);
 assert.doesNotMatch(job,/assemble_easylist[.]py|ARMIX_AD_FILTER_RULES/);
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 assert.match(broker,/#if defined\(ARMIX_BROWSER_BRAVE_STANDARD\)\s+const bool blocked=standard==1;\s+#else/);
 assert.match(broker,/#if defined\(ARMIX_BROWSER_BRAVE_STANDARD\)\s+const auto state=siteExceptions_\.anyEnabled\(filterWanted_\.load\(std::memory_order_acquire\)\)\?armix_ad_filter_standard_state\(\):0;/);
 const smoke=read("tools/browser-source-probe/browser_workspace_smoke_win.cpp");
 assert.match(smoke,/standard-runtime-no-filter-protocol/);
 assert.match(smoke,/adFilterBraveStandardProfile/);
 const source=read("tools/browser-source-probe/ad_filter/prepare_signed_brave_profile.ps1");
 assert.match(source,/Get-AuthenticodeSignature/);
 assert.match(source,/admit_signed_brave_profile[.]py/);
});

test("Shields crest is drawn from acknowledged state and callout points to its toolbar icon",()=>{
 const workspace=read("src/browser/NativeBrowserWorkspace.h");
 const chrome=read("src/browser/BrowserShieldsChrome.h");
 assert.match(workspace,/shieldOn_=BrowserShieldsChrome::createIcon\(true\)/);
 assert.match(workspace,/shieldOff_=BrowserShieldsChrome::createIcon\(false\)/);
 assert.match(workspace,/shield\.setToggleState\(acknowledgedActive,juce::dontSendNotification\)/);
 assert.match(workspace,/CallOutBox::launchAsynchronously\(std::move\(panel\),shield\.getScreenBounds\(\),nullptr\)/);
 assert.match(workspace,/setArrowSize\(BrowserShieldsChrome::arrowSize\)/);
 assert.match(chrome,/#29F960/);
 assert.match(chrome,/arrowSize=10\.f/);
 assert.match(chrome,/0xff36dcff\)\.withAlpha\(\.65f\)/);
 assert.match(chrome,/strokePath\(path,juce::PathStrokeType\(1\.15f\)\)/);
 assert.doesNotMatch(chrome,/shadow\.strokePath/);
 assert.doesNotMatch(read("src/browser/BrowserShieldsPanel.h"),/r\.expanded\(float\(i\)\)/);
});


test("Brave tracking cleanup is real engine-backed explicit typed navigation only",()=>{
 const host=read("src/browser/NativeBrowserWorkspace.h");
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 assert.match(host,/address\.onReturnKey=\[this\]\{navigate\(address\.getText\(\),true\);\};/);
 const nav=host.split('void navigate(juce::String raw,bool privacyClean=false)')[1].split('void reloadPage()')[0];
 assert.match(nav,/session\.send\(Action::navigate,privacyClean\?1:0,0,0,0,0,raw\)/);
 const op=broker.split('case O::navigate:')[1].split('case O::back:')[0];
 assert.match(op,/if\(e\.a==1\)url=cleanExplicitNavigation\(std::move\(url\)\);/);
 const clean=broker.split('std::string cleanExplicitNavigation(')[1].split('void flushFilterNavigation()')[0];
 assert.match(clean,/!filterActive_\.load/); assert.match(clean,/isSiteExcepted\(url\)/);
 assert.match(broker,/return !siteExceptions_\.enabled\(parsed\?CefString\(&parts\.host\)\.ToString\(\):std::string\{\},global\)/); assert.match(clean,/armix_ad_filter_standard_clean_navigation\(1,url\.data\(\)/);
 assert.doesNotMatch(clean,/networkBlocks_|Reload|pausePageMedia|LoadURL/);
 assert.equal((broker.match(/cleanExplicitNavigation\(/g)||[]).length,2);
 const rust=read("tools/browser-source-probe/ad_filter/src/privacy_url.rs");
 assert.match(rust,/let rewritten=result\.rewritten_url\?/);assert.match(rust,/exact_reduction\(url,&rewritten\)/);
});
test("Brave dynamic cosmetic IPC uses exact origin/nonce and broker-owned exceptions",()=>{
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 const renderer=read("tools/browser-source-probe/document_filter_renderer.inc");
 const style=read("tools/browser-source-probe/document_filter_style.inc");
 const rust=read("tools/browser-source-probe/ad_filter/src/document.rs");
 assert.match(broker,/nonce==documentGenericNonce_&&url==documentGenericUrl_/);
 assert.match(broker,/documentGenericExceptions_->Copy\(\)/);
 assert.match(broker,/!dictionary->GetBool\("generichide"\)/);
 assert.match(renderer,/documentGenericRequest/);
 assert.match(style,/MutationObserver/);
 assert.match(style,/seen\.size >= 4096/);
 assert.match(style,/!waiting/);
 assert.doesNotMatch(style,/setInterval\(/);
 assert.match(rust,/hidden_class_id_selectors\(classes,ids,&exceptions\)/);
});

test("native per-origin JavaScript setting uses a bounded exact-page receipt and does not force reload",()=>{
 const mail=read("engine/browser/BrowserViewportMailboxWin.h");
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 const host=read("src/browser/NativeBrowserWorkspace.h");
 const panel=read("src/browser/BrowserShieldsPanel.h");
 const smoke=read("tools/browser-source-probe/browser_workspace_smoke_win.cpp");
 assert.match(mail,/scriptPolicyAck\{\}/);
 assert.match(mail,/offsetof\(BrowserViewportMailbox,frameBusy\)==offsetof\(BrowserViewportLegacyPrefix,frameBusy\)/);
 const setting=broker.slice(broker.indexOf("case O::scriptPolicy:"),broker.indexOf("case O::setAdFilter:"));
 assert.match(setting,/url==frame->GetURL\(\).ToString\(\)/);
 assert.match(setting,/CEF_CONTENT_SETTING_TYPE_JAVASCRIPT/);
 assert.match(setting,/GetContentSetting\(url,url,type\)/);
 assert.match(setting,/SetContentSetting\(url,url,type,CEF_CONTENT_SETTING_VALUE_BLOCK\)/);
 assert.match(setting,/SetContentSetting\(url,url,type,CEF_CONTENT_SETTING_VALUE_DEFAULT\)/);
 assert.match(setting,/scriptPolicyReceipt\(token,result\)/);
 assert.doesNotMatch(setting,/Reload\(|LoadURL\(|ExecuteJavaScript|audio_/);
 assert.match(host,/scriptPolicyGeneration_!=generation_\|\|scriptPolicyUrl_!=url/);
 assert.match(host,/\(ack>>8\)!=scriptPolicyToken_/);
 assert.match(host,/url==safe->lastObservedUrl_/);
 assert.match(panel,/scriptButton_\.setToggleState\(s\.scriptBlocked,juce::dontSendNotification\)/);
 assert.match(smoke,/CEF_NATIVE_SITE_SCRIPT_POLICY_PASS/);
});


test("compact Shields master matches advanced track scale without consuming the header",()=>{
 const panel=read("src/browser/BrowserShieldsPanel.h");
 assert.match(panel,/expandedHeight=527, collapsedHeight=283/);
 assert.match(panel,/toggleButton_\.setBounds\(276,51,66,36\)/);
 assert.match(panel,/r\.withSizeKeepingCentre\(56\.f,28\.f\)/);
 assert.match(panel,/fillEllipse\(knob\.translated\(0,1\.5f\)\.expanded\(\.35f\)\)/);
 assert.match(panel,/ColourGradient cap[\s\S]*?fillEllipse\(face\)/);
 assert.match(panel,/counterY=96, hintY=164, contentTop=187/);
 assert.doesNotMatch(panel,/setBounds\(128,56,98,54\)/);
});

test("explicit global cookie preference uses Chromium ACK and local two-origin qualification",()=>{
 const mail=read("engine/browser/BrowserViewportMailboxWin.h");
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 const host=read("src/browser/NativeBrowserWorkspace.h");
 const panel=read("src/browser/BrowserShieldsPanel.h");
 const smoke=read("tools/browser-source-probe/browser_workspace_smoke_win.cpp");
 const fixture=read("tools/browser-source-probe/ad_filter/fixtures/document/cookie-policy-smoke.html");
 assert.match(mail,/cookiePolicyAck\{\}/);
 const setting=broker.slice(broker.indexOf("case O::cookiePolicy:"),broker.indexOf("case O::scriptPolicy:"));
 assert.match(setting,/"profile\.cookie_controls_mode"/);
 assert.match(setting,/HasPreference\(pref\)/);
 assert.match(setting,/GetPreference\(pref\)/);
 assert.match(setting,/CanSetPreference\(pref\)/);
 assert.match(setting,/SetPreference\(pref,value,error\)/);
 assert.match(setting,/cookiePolicyReceipt\(token,result\)/);
 assert.doesNotMatch(setting,/Reload\(|LoadURL\(|ExecuteJavaScript|audio_|SetContentSetting|DeleteCookies/);
 assert.match(host,/cookiePolicyGeneration_!=generation_/);
 assert.match(host,/\(ack>>8\)!=cookiePolicyToken_/);
 assert.match(panel,/cookieButton_\.setVisible\(globalExpanded_/);
 assert.match(panel,/cookieButton_\.setToggleState\(s\.cookieBlocked,juce::dontSendNotification\)/);
 assert.match(smoke,/CEF_COOKIE_POLICY_TWO_ORIGIN_PASS/);
 assert.match(fixture,/location.hostname === 'localhost'/);
 assert.match(fixture,/location.hostname === '127.0.0.1'/);
 assert.match(fixture,/SameSite=None; Secure/);
});

test("local exact-domain phishing capability is independent, native and truthful",()=>{
 const mail=read("engine/browser/BrowserViewportMailboxWin.h");
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 const host=read("src/browser/NativeBrowserWorkspace.h");
 const panel=read("src/browser/BrowserShieldsPanel.h");
 const source=read("tools/browser-source-probe/ad_filter/prepare_phishing_domains.py");
 assert.match(mail,/phishingPolicyAck\{\}/);
 assert.match(broker,/bool OnBeforeBrowse\([^]*?frame->IsMain\(\)[^]*?armix_phishing_domain_match/);
 assert.match(broker,/pendingPhishingWarning_=true;return true;/);
 assert.match(broker,/Phish|Domain ini tercantum/);
 assert.match(host,/session\.togglePhishingPolicy\(enabled\)/);
 assert.match(panel,/phishingButton_\.setVisible\(advancedExpanded_&&state_\.phishingAvailable/);
 assert.match(source,/5c25727a3208bdb94cf389224e5665da8990d4703de6600d4b9b28f3d9103698/);
 assert.match(panel,/drawRow\(g,y,"Blokir fingerprinting",true\)/);
});

test("Shields explains strict script blocking on streaming sites without overwriting the choice",()=>{
 const view=read("src/browser/BrowserShieldsPanel.h");
 assert.match(view,/Matikan JavaScript \(mode ketat\)/);
 assert.match(view,/host\.endsWith\("\.youtube\.com"\)/);
 assert.match(view,/Video offline\? Matikan, lalu refresh\./);
 assert.match(view,/Biarkan OFF untuk pemutar media\./);
});

test("Standard uses upstream Rust-selected main-world scriptlets and explicit generation refresh",()=>{
 const renderer=read("tools/browser-source-probe/document_filter_renderer.inc");
 const rust=read("tools/browser-source-probe/ad_filter/src/document.rs");
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 const host=read("src/browser/NativeBrowserWorkspace.h");
 const panel=read("src/browser/BrowserShieldsPanel.h");
 assert.match(renderer,/main->IsSame\(context\)/);
 assert.match(renderer,/armix_ad_filter_early_scriptlets\(url\.data\(\)/);
 assert.match(renderer,/context->Eval\(std::string\(earlyBuffer_/);
 assert.match(renderer,/earlyScriptletReceipt/);
 assert.match(rust,/engine\.url_cosmetic_resources\(url\)\.injected_script/);
 assert.match(rust,/VERIFIED_UPSTREAM_YOUTUBE_SCRIPTLET_BYTES/);
 assert.match(broker,/return false;[\s\S]*?return siteExceptions_\.enabled\("www\.youtube\.com",filterWanted_\.load\(std::memory_order_acquire\)\)/);
 assert.match(broker,/return; \/\/ Standard never installs the legacy YouTube-specific CDP shim/);
 assert.match(broker,/extra->SetBool\("armix-early-scriptlets",siteExceptions_\.anyEnabled\(startFilter\)\)/);
 assert.match(broker,/extra->SetBool\("armix-early-default",startFilter\)/);
 assert.match(host,/action==Action::reload&&earlyScriptletPending\(\)/);
 assert.match(host,/stop\(\);restart_=true;automaticRestart_=false;pendingUrl_=url;/);
 assert.match(panel,/Shields menunggu refresh/);
});

test("incomplete installed BrowserRuntime is never launched or silently re-downloaded",()=>{
 const host=read("src/browser/WebViewBrowserHost.h");
 const workspace=read("src/browser/NativeBrowserWorkspace.h");
 const files=workspace.split("inline bool browserRuntimeFilesPresent")[1].split("#if defined")[0];
 for(const name of ["ArSonBrowser.exe","ArSonBrowser.dll","libcef.dll"])
   assert.ok(files.includes('getChildFile("'+name+'").existsAsFile()'));
 const launch=workspace.split("const auto root=resolvedRuntimeRoot();")[1].split("job_.launch(")[0];
 assert.match(launch,/if\(!browserRuntimeFilesPresent\(root\)\)[\s\S]*?return false;/);
 assert.match(workspace,/const bool reopen=complete&&recovery_\.claim\(now,desiredVisible_\);/);
 const guard=host.split("bool installedRuntimeIncomplete()const")[1].split("bool installedFilterHint()")[0];
 assert.match(guard,/preparedRoot_!=juce::File\{\}[\s\S]*?return !completeRuntime\(preparedRoot_\)/);
 assert.match(guard,/if\(root\.exists\(\)\)return true/);
 assert.match(guard,/browserRuntimeDelivery",[\s\S]*?=="VERIFIED"/);
 const prepare=host.split("void beginPreparation(Intent intent)")[1].split('"-PrepareBrowserComponent"')[0];
 assert.match(prepare,/if\(installedRuntimeIncomplete\(\)\)[\s\S]*?Mixer audio remains available\.[\s\S]*?return;/);
 assert.match(host,/preparedRoot_!=juce::File\{\}\?completeRuntime\(preparedRoot_\):runtimeAvailable\(\)/);
 assert.doesNotMatch(host,/prepared_\|\|runtimeAvailable/);
});

test("Native Browser chrome keeps Unicode punctuation explicit and IPC text UTF-8",()=>{
 const work=read("src/browser/NativeBrowserWorkspace.h");
 const panel=read("src/browser/BrowserShieldsPanel.h");
 // Narrow JUCE String literals represent ASCII, never raw UTF-8 source glyphs.
 for(const file of ["NativeBrowserWorkspace.h","BrowserShieldsPanel.h","BrowserLandingView.h","BrowserLandingPresentation.h","WebViewBrowserHost.h","BrowserAddressPolicy.h"])
   assert.doesNotMatch(read("src/browser/"+file),/[^\x00-\x7f]/,file);
 assert.match(work,/charToString\(0x00b7\).*juce::String\(count\)/);
 assert.match(work,/const auto ellipsis=juce::String::charToString\(0x2026\)/);
 for(const phrase of ["Opening website","Taking longer than usual. Still waiting for the website","Preparing Browser","Reconnecting to the browser"])
   assert.ok(work.includes('juce::String("'+phrase+'")+ellipsis'),phrase);
 assert.match(work,/charToString\(0x2022\)\+" Available offline"/);
 assert.match(work,/zoomReset\.setButtonText\(.*charToString\(0x2014\)/);
 assert.ok(panel.includes('juce::String::fromUTF8("\\xe2\\x80\\x94")'));
 assert.match(work,/String::fromUTF8\(m->url,int\(strnlen\(m->url,Mail::textSize\)\)\)/);
 assert.match(work,/String::fromUTF8\(url\.data\(\),static_cast<int>\(url\.size\(\)\)\)/);
 assert.match(work,/memcpy\(e\.text,url\.toRawUTF8\(\),url\.getNumBytesAsUTF8\(\)\)/);
});


test("Browser renderer failure reaches existing bounded host recovery independently of Shields",()=>{
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 const workspace=read("src/browser/NativeBrowserWorkspace.h");
 const mailbox=read("engine/browser/BrowserViewportMailboxWin.h");
 const fixture=read("tools/browser-source-probe/browser_workspace_smoke_win.cpp");
 assert.match(broker,/public CefLoadHandler,public CefRequestHandler\s*#if defined\(ARMIX_BROWSER_AD_FILTER\)\s*,public CefResourceRequestHandler/);
 assert.equal((broker.match(/GetRequestHandler\(\)override/g)||[]).length,1);
 assert.match(broker,/OnRenderProcessUnresponsive[\s\S]*?Mail::rendererUnresponsiveStage/);
 assert.match(broker,/OnRenderProcessTerminated[\s\S]*?Mail::rendererTerminatedStage/);
 assert.match(broker,/Mail::rendererFailed\(Mail::load\(ui_\.startupStage\)\)[\s\S]*?host->CloseBrowser\(true\);return;/);
 assert.match(mailbox,/rendererUnresponsiveStage=6,rendererTerminatedStage=7/);
 assert.match(workspace,/if\(Mail::rendererFailed\(Mail::load\(m->startupStage\)\)\)[\s\S]*?recoverOrStop\(now,rendererFailureReason/);
 assert.match(workspace,/stop\(\); \/\/ Browser PCM only/);
 assert.match(fixture,/--renderer-hang[\s\S]*?RENDERER_HANG_RECOVERY_SIGNAL_MIC_CONTINUED/);
});

test("Browser diagnostics retain fault-time job and IPC counters without adding steady polling",()=>{
 const job=read("engine/browser/BrowserProcessJobWin.h");
 const ws=read("src/browser/NativeBrowserWorkspace.h");
 assert.match(job,/memoryReceipt[\s\S]*?PeakJobMemoryUsed[\s\S]*?JobMemoryLimit/);
 assert.equal((ws.match(/job_\.memoryReceipt\(/g)||[]).length,1);
 assert.match(ws,/void recoverOrStop[\s\S]*?job_\.memoryReceipt[\s\S]*?Pcm::load\(pcm->dropped\)/);
 assert.match(ws,/elapsed\(firstWebsiteAt_\)\+lastFailureReport_/);
});


test("Browser OSR copies CEF dirty pixels and coalesces until mailbox acquired",()=>{
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 const pixels=read("engine/browser/BrowserViewportPixels.h");
 const job=read("engine/browser/BrowserProcessJobWin.h");
 assert.match(broker,/OnPaint[\s\S]*?view_\.accept\(buffer,w,h,dirtyRects,paintedUrl_!=url_\)/);
 assert.match(broker,/!ui_\.tryFrame\(\)\)return;[\s\S]*?view_\.publish\(ui_\.pixels/);
 assert.match(broker,/OnPopupShow[\s\S]*?view_\.invalidatePublication\(\)/);
 assert.match(pixels,/pending_\.merge\(changed\)/);
 assert.match(pixels,/pending_=\{\};forceFull_=false/);
 assert.match(job,/browserCommitBudget\(memoryKnown,memory\.ullTotalPhys,memory\.ullAvailPhys,memory\.ullAvailPageFile\)/);
 assert.match(job,/JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE\|\s*JOB_OBJECT_LIMIT_JOB_MEMORY/);
});

test("Audio-first CEF capture scheduling and notification remain independent of render callback",()=>{
 const broker=read("tools/browser-source-probe/cef_workspace_win.cpp");
 const mailbox=read("engine/browser/BrowserPcmMailboxWin.h");
 const receive=read("engine/browser/BrowserEngineIngress.h");
 const policy=read("engine/browser/BrowserAudioFirstPolicy.h");
 assert.match(broker,/OnAudioStreamStarted[\s\S]{0,900}raiseBrowserCaptureThreadPriority\(\)/);
 assert.match(broker,/if\(audio_\.push\(pcm,n,pts\)>0\)signalPcm\(\)/);
 assert.match(broker,/audioFirst_\.update[\s\S]{0,200}SetWindowlessFrameRate\(fps\)/);
 assert.match(mailbox,/notificationHostSignature/);
 assert.match(receive,/packetReady&&!backlog/);
 assert.match(receive,/WaitForMultipleObjects\(2,wake,FALSE,playing\?20:15\)/);
 assert.match(policy,/normalFps=30,pressureFps=15/);
 assert.match(receive,/void receive\([\s\S]*?renderPressure\.observe[\s\S]{0,150}mailbox->markPressure\(GetTickCount64\(\)\)/);
 assert.doesNotMatch(broker,/SetPriorityClass\(|THREAD_PRIORITY_TIME_CRITICAL|REALTIME_PRIORITY_CLASS/);
 const pull=receive.split("bool pull(float* l,float* r,int frames)noexcept {")[1].split("transferredFrames()")[0];
 assert.doesNotMatch(pull,/SetEvent|WaitFor|lock_guard|CreateEvent|markPressure|renderPressure/);
});
