// SPDX-License-Identifier: AGPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import vm from 'node:vm';

const read = (p) => readFileSync(new URL('../' + p, import.meta.url), 'utf8');
const src = read('tools/browser-source-probe/youtube_standard_script.inc').split('R"ARSONYT(')[1].split(')ARSONYT"')[0];
const broker = read('tools/browser-source-probe/cef_workspace_win.cpp');
const player = '({"playabilityStatus":{"status":"OK"},"videoDetails":{"videoId":"123"},' +
    '"streamingData":{"adaptiveFormats":[{"url":"https://media.example/video"}]},' +
    '"adPlacements":[1],"adSlots":[2],"playerAds":[3]})';
function make(url = 'https://www.youtube.com/watch?v=123', {subframe = false, beforeInstall = ''} = {}) {
    let style, listener;
    const window = {};
    window.top = subframe ? {} : window;
    class Response {
        constructor(url, value) { this.url = url; this.value = value; this.calls = 0; }
        async json() { ++this.calls; return this.value; }
        async text() { ++this.calls; return this.value; }
    }
    class XMLHttpRequest {
        constructor(url, body, kind = '', ready = 4) {
            this.responseURL = url; this.body = body; this.responseType = kind; this.readyState = ready;
        }
        get response() { return this.body; }
        get responseText() {
            if (this.responseType === 'json') throw new TypeError('responseType is json');
            return this.body;
        }
    }
    const document = {
        readyState: 'loading',
        head: {append(s) { style = s; }},
        createElement() { return {remove() { style = undefined; }}; },
        addEventListener(name, callback, options) {
            assert.equal(name, 'DOMContentLoaded');
            assert.equal(options.once, true);
            listener = callback;
        }
    };
    const context = vm.createContext({window, location: new URL(url), document, URL, Response, XMLHttpRequest});
    const evalJS = (s) => vm.runInContext(s, context);
    if (beforeInstall) evalJS(beforeInstall);
    evalJS(src);
    return {evalJS, runReady: () => listener?.(), style: () => style, Response, XMLHttpRequest};
}

test('removes only ad descriptors from playable video or playlist data', () => {
    const {evalJS} = make();
    const desc = evalJS('JSON.parse(JSON.stringify(' + player + '))');
    assert.deepEqual(Object.keys(desc), ['playabilityStatus','videoDetails','streamingData']);
    assert.equal(desc.streamingData.adaptiveFormats[0].url, 'https://media.example/video');
    const initial = evalJS('window.ytInitialPlayerResponse = ' + player + '; window.ytInitialPlayerResponse');
    assert.equal(initial.adPlacements, undefined);
    assert.equal(initial.streamingData.adaptiveFormats[0].url, 'https://media.example/video');
    const list = evalJS('JSON.parse(JSON.stringify([{playerResponse:' + player + '},{ads:[1],adSlots:[2]}]))');
    assert.equal(list[0].playerResponse.adSlots, undefined);
    assert.equal(list[1].adSlots[0], 2);
    assert.equal(evalJS("JSON.parse('{\"adSlots\":[8]}').adSlots[0]"),8);
    const restricted = evalJS('JSON.parse(JSON.stringify({...'+ player + ',playabilityStatus:{status:"LOGIN_REQUIRED"}}))');
    assert.equal(restricted.adSlots[0], 2);
    const revived = evalJS('JSON.parse(JSON.stringify(' + player + '), (k,v) => v)');
    assert.equal(revived.adSlots[0], 2);
});

test('late installation prunes a prepublished playable watch object without redefining it', () => {
    const {evalJS} = make(undefined, {beforeInstall: `
        window.original = ${player};
        Object.defineProperty(window, 'ytInitialPlayerResponse', {
            value: window.original, configurable: false, writable: false
        });`});
    assert.equal(evalJS('window.ytInitialPlayerResponse === window.original'), true);
    const d = evalJS("Object.getOwnPropertyDescriptor(window, 'ytInitialPlayerResponse')");
    assert.equal(d.writable, false);
    assert.equal(d.configurable, false);
    assert.deepEqual(Object.keys(d.value), ['playabilityStatus','videoDetails','streamingData']);
    assert.equal(d.value.streamingData.adaptiveFormats[0].url,'https://media.example/video');
});

test('late filter ignores accessors, preserves opt-out, and checks a new published value when reenabled', () => {
    const getter = make(undefined, {beforeInstall: `
        window.reads = 0;
        Object.defineProperty(window, 'ytInitialPlayerResponse', {
            get() { ++window.reads; return ${player}; }
        });`});
    getter.runReady();
    assert.equal(getter.evalJS('window.reads'),0);
    const plain = make(undefined,{beforeInstall:'window.ytInitialPlayerResponse = '+ player});
    plain.evalJS("window[Symbol.for('arsonmix.youtube.standard.v1')](false)");
    plain.evalJS('window.ytInitialPlayerResponse = '+player);
    plain.runReady();
    assert.equal(plain.evalJS('window.ytInitialPlayerResponse.adSlots[0]'),2);
    plain.evalJS("window[Symbol.for('arsonmix.youtube.standard.v1')](true)");
    assert.equal(plain.evalJS('window.ytInitialPlayerResponse.adSlots'),undefined);
});

test('media/CDN, unrelated sites, embeds, subframes and other origins are untouched', async () => {
    for (const url of ['https://www.youtube.com.evil.test/watch','https://music.youtube.com/watch',
        'https://www.youtube.com/embed/123','https://www.youtube.com/tv','http://www.youtube.com/watch']) {
        assert.equal(make(url).evalJS('JSON.parse(JSON.stringify(' + player + ')).adSlots[0]'), 2);
    }
    assert.equal(make(undefined,{subframe:true}).evalJS('JSON.parse(JSON.stringify(' + player + ')).adSlots[0]'), 2);
    const {evalJS,Response} = make();
    for (const url of ['https://media.example/videoplayback', 'https://www.youtube.com/youtubei/v1/next',
        'https://offsite.test/youtubei/v1/player']) {
        const value = evalJS(player);
        const res = new Response(url, value);
        assert.equal(await res.json(),value);
        assert.equal(value.adSlots[0], 2);
        assert.equal(res.calls, 1);
    }
    const value = evalJS(player);
    const res = new Response('https://www.youtube.com/youtubei/v1/player?prettyPrint=false', value);
    assert.equal(await res.json(),value);
    assert.equal(value.adSlots, undefined);
    assert.equal(res.calls, 1);
});

test('known player responses delivered as text or XHR retain the same content stream', async () => {
    const {evalJS, Response, XMLHttpRequest} = make();
    const endpoint = 'https://www.youtube.com/youtubei/v1/player?prettyPrint=false';
    const value = evalJS(player);
    const raw = JSON.stringify(value);
    const good = body => {
        const data = typeof body === 'string' ? JSON.parse(body) : body;
        assert.deepEqual(data, {playabilityStatus:{status:'OK'},videoDetails:{videoId:'123'},
            streamingData:{adaptiveFormats:[{url:'https://media.example/video'}]}});
    };
    const res = new Response(endpoint, raw);
    good(await res.text());
    assert.equal(res.calls, 1);
    good(new XMLHttpRequest(endpoint, raw).responseText);
    good(new XMLHttpRequest(endpoint, raw).response);
    const typed = new XMLHttpRequest(endpoint, JSON.parse(raw), 'json');
    good(typed.response);
    assert.throws(() => typed.responseText, /responseType is json/);
    for (const body of ['  {"value":8,"adSlots":[]}  ', '{"adSlots":', raw + ' '.repeat(1048576)])
        assert.equal(await new Response(endpoint, body).text(), body);
    for (const url of ['https://www.youtube.com/youtubei/v1/next',
        'https://www.youtube.com.evil.test/youtubei/v1/player','https://media.example/videoplayback']) {
        assert.equal(await new Response(url, raw).text(), raw);
        assert.equal(new XMLHttpRequest(url, raw).responseText, raw);
    }
    assert.equal(new XMLHttpRequest(endpoint, raw, '', 3).responseText, raw);
    evalJS("window[Symbol.for('arsonmix.youtube.standard.v1')](false)");
    assert.equal(await new Response(endpoint, raw).text(), raw);
    assert.equal(new XMLHttpRequest(endpoint, raw).responseText, raw);
});

test('site UI has one stylesheet, removable and no transport or polling', () => {
    const {evalJS, runReady, style} = make();
    runReady();
    assert.match(style().textContent, /ytd-ad-slot-renderer/);
    assert.doesNotMatch(style().textContent, /video-ads|video-stream/);
    assert.doesNotMatch(src, /setInterval|MutationObserver|\.pause\(|\.play\(|currentTime[ ]*=/);
    const old = style();
    evalJS(src);
    assert.equal(style(), old);
    evalJS("window[Symbol.for('arsonmix.youtube.standard.v1')](false)");
    assert.equal(style(), undefined);
    assert.equal(evalJS('JSON.parse(JSON.stringify(' + player + ')).adSlots[0]'),2);
});

test('legacy broker registers bounded static code; Standard takes native scriptlet path', () => {
    const integration = broker.slice(broker.indexOf('void configurePageFilter'),broker.indexOf('static int filterKind'));
    assert.match(integration,/Page\.addScriptToEvaluateOnNewDocument/);
    assert.match(integration,/Page\.removeScriptToEvaluateOnNewDocument/);
    assert.match(integration,/SetBool\("runImmediately", true\)/);
    assert.match(integration,/youtube_standard_script\.inc/);
    assert.match(integration,/Standard never installs the legacy YouTube-specific CDP shim/);
    assert.doesNotMatch(integration,/Reload\(|LoadURL\(|ShowDevTools/);
    assert.match(broker,/if\(pageFilterRequest_&&id==pageFilterRequest_\)/);
    const types=broker.split('static int filterKind(')[1].split('void syncAdFilter')[0];
    assert.doesNotMatch(types,/RT_MAIN_FRAME/);
    assert.match(types,/RT_MEDIA\)return 3/);
    assert.match(types,/RT_SUB_FRAME\)return 8/);
    assert.match(types,/#if defined\(ARMIX_BROWSER_BRAVE_STANDARD\)[\s\S]*RT_XHR[\s\S]*#endif/);
    assert.match(broker,/request->GetMethod\(\)!="GET"/);
});

test('broker arms the persisted filter preference at document start with a bounded YouTube navigation wait', () => {
    const panel = read('src/browser/NativeBrowserWorkspace.h');
    assert.match(panel, /bool adFilterRequested_\{true\}/);
    assert.match(panel, /restoreAdFilterPreference\(!blockAds.isBool\(\)\|\|bool\(blockAds\)\)/);
    assert.match(panel, /setProperty\("blockAds",panel_\.session\.adFilterPreference\(\)\)/);
    assert.match(panel, /if\(adFilterRequested_\)command\+=" --armix-block-ads"/);
    assert.match(panel, /m&&m->push\(event\)\)\{\s*if\(adFilterRequested_!=\(event.a!=0\)&&earlyScriptletStatus\(\)!=EarlyScriptlet::unavailable\)earlyPolicyDirty_=true;\s*adFilterRequested_=event.a!=0/);
    assert.match(broker, /HasSwitch\("armix-block-ads"\)/);
    assert.match(broker, /startFilter=filterOnLaunch_&&!fixture_[\s\S]*?\|\|\(!fixture_&&siteExceptions_\.anyEnabled\(false\)\)[\s\S]*?\?std::string\("about:blank"\):initial/);
    assert.match(broker, /setFilterWanted\(filterAtStartup_\);[\s\S]*?deferredFilterUrl_="https:\/\/www\.youtube\.com\/"[\s\S]*?ui_\.pop\(e\);\+\+i\)dispatch\(e\);[\s\S]*?flushFilterNavigation\(\)/);
    assert.match(broker, /if\(siteExceptions_\.anyEnabled\(enabled\)&&!filterActive_\.load\(std::memory_order_acquire\)\)pageFilterDeadline_=GetTickCount64\(\)\+400/);
    assert.match(broker, /requested&&!registered&&now<deadline/);
    assert.match(broker, /waitingForPageFilter\(url\)\)\{deferredFilterUrl_=std::move\(url\);break;\}/);
    const request=broker.split('void setFilterWanted(')[1].split('bool waitingForPageFilter')[0];
    assert.doesNotMatch(request, /Reload|pausePageMedia|LoadURL|audio_/);
});

test('assistant checks filter without opening a browser and requires an explicit choice', () => {
    const panel = read('src/browser/NativeBrowserWorkspace.h');
    const toast = read('src/native_mixer/NativeSmartIoToast.h');
    const offer = panel.split('AdFilterAnswer respondToAdFilterOffer(')[1].split('AdFilterAnswer::nextOpen;')[0];
    assert.match(panel,/panel_\.session\.running\(\)\?adFilterStatus\(\)==AdFilter::off:\s*!requestedAdFilter\(\)&&installedFilterHint/);
    assert.match(offer,/if\(!accepted\)\{[\s\S]*?adFilterSnoozeUntil_[\s\S]*?return AdFilterAnswer::declined;[\s\S]*?setAdFilter\(true\)/);
    assert.match(offer,/if\(!running\)panel_\.session\.restoreAdFilterPreference\(true\)/);
    assert.doesNotMatch(offer,/\.start\(|\.open\(|\.reload\(/);
    assert.doesNotMatch(panel,/adFilterChoiceMade_/);
    assert.match(panel,/restoreAdFilterPreference\(!blockAds.isBool\(\)\|\|bool\(blockAds\)\)/);
    assert.match(panel,/if\(adFilterSnoozeUntil_>juce::Time::getCurrentTime\(\).toMilliseconds\(\)\)return false/);
    assert.match(toast,/browserAdOffer\)\{if\(onBrowserAdFilter\)onBrowserAdFilter\(true\)/);
    assert.match(toast,/browserAdOffer\)\{if\(onBrowserAdFilter\)onBrowserAdFilter\(false\)/);
});

test('assistant waits for the runtime receipt and does not restart playback', () => {
    const shell = read('src/Main.cpp');
    const flow = shell.split('void serviceBrowserAdFilterAssistant(){')[1].split('void serviceBrowserMediaIntent(){')[0];
    assert.match(flow,/if\(!browserHost_->requestedAdFilter\(\)\)browserAdDeadline_=0/);
    assert.match(flow,/browserAdReceipt_=state==Filter::on\?BrowserAdFeedback::active/);
    assert.match(flow,/browserAdNextCheck_=now\+/);
    assert.match(flow,/browserAdFilterSpeech\(\*browserAdReceipt_\)/);
    assert.match(flow,/now>=browserAdDeadline_/);
    assert.doesNotMatch(flow,/Reload|reload|audioSessionActive|\.pause\(|setAdFilter\(/);
});

test('filters get_watch and Mix responses without touching media or unrelated URLs', async () => {
    const {evalJS, Response, XMLHttpRequest} = make();
    const raw=JSON.stringify([{playerResponse:evalJS(player)},{adSlots:[42]}]);
    for (const route of ['/youtubei/v1/get_watch?prettyPrint=false','/get_watch',
        '/playlist?list=RD123','/watch?v=123&list=RD123&start_radio=1']) {
        const url='https://www.youtube.com'+route;
        const res=new Response(url,raw);
        for(const received of [await res.text(),new XMLHttpRequest(url,raw).responseText]){
            const [watch,unrelated]=JSON.parse(received);
            assert.equal(watch.playerResponse.adSlots,undefined);
            assert.equal(watch.playerResponse.streamingData.adaptiveFormats[0].url,'https://media.example/video');
            assert.deepEqual(unrelated.adSlots,[42]);
        }
        assert.equal(res.calls,1);
        assert.equal(await new Response(url,'<!doctype html><p>Watch</p>').text(),'<!doctype html><p>Watch</p>');
    }
    for(const route of ['/watch','/playlist','/youtubei/v1/get_watch_more','/youtubei/v1/next'])
        assert.equal(await new Response('https://www.youtube.com'+route,raw).text(),raw);
});

test('watch prefetch from resolve_url removes only ads inside the verified YouTube envelope', async () => {
    const {evalJS, Response, XMLHttpRequest} = make();
    const makePayload = () => ({endpoint:{watchEndpoint:{videoId:'123',
        unserializedPrefetchData:{playerResponse:evalJS(player)}}},
        other:{playerResponse:evalJS(player)}, adSlots:['unrelated']});
    for (const path of ['/youtubei/v1/resolve_url?prettyPrint=false','/resolve_url?prettyPrint=false']) {
        const url='https://www.youtube.com'+path;
        const original=makePayload();
        const raw=JSON.stringify(original);
        const json=await new Response(url,makePayload()).json();
        const text=JSON.parse(await new Response(url,raw).text());
        const xhr=JSON.parse(new XMLHttpRequest(url,raw).responseText);
        for(const payload of [json,text,xhr]){
            const w=payload.endpoint.watchEndpoint;
            assert.equal(w.videoId,'123');
            assert.equal(w.unserializedPrefetchData.playerResponse.adSlots,undefined);
            assert.equal(w.unserializedPrefetchData.playerResponse.streamingData.adaptiveFormats[0].url,
                         'https://media.example/video');
            assert.deepEqual(Array.from(payload.other.playerResponse.adSlots),[2]);
            assert.deepEqual(payload.adSlots,['unrelated']);
        }
    }
    const raw=JSON.stringify(makePayload());
    for (const url of ['https://other.example/youtubei/v1/resolve_url',
        'https://www.youtube.com/youtubei/v1/resolve_url_other']) {
        assert.equal(await new Response(url,raw).text(),raw);
    }
    evalJS("window[Symbol.for('arsonmix.youtube.standard.v1')](false)");
    assert.equal(await new Response('https://www.youtube.com/youtubei/v1/resolve_url',raw).text(),raw);
});

test('Global ad setting distinguishes network-only receipt; site state requires exact broker receipt',()=>{
    const header=read('src/browser/NativeBrowserWorkspace.h');
    const status=header.split('AdFilter adFilter()noexcept{')[1].split('void restoreAdFilterPreference')[0];
    assert.match(status,/if\(flags&Mail::adFilterEnabled\)\s*return flags&Mail::adPageScriptRegistered\?AdFilter::on:AdFilter::networkOnly/);
    assert.match(header,/filter==Filter::unavailable\?"Global ad filter unavailable":"Block ads by default \(global\)",\s*filter!=Filter::unavailable,session\.adFilterPreference\(\)/);
    assert.match(header,/out\.active=master==Master::inheritedOn\|\|master==Master::explicitOn/);
    assert.match(header,/siteMasterGeneration_==generation_&&siteMasterUrl_==url&&\(ack>>8\)==siteMasterToken_/);
    assert.match(header,/toggleAdFilter\(\)\{return setAdFilter\(!adFilterRequested_\);\}/);
});

test('broker rearms after a detached DevTools session and retries only known failures', () => {
    const detach = broker.split('void OnDevToolsAgentDetached(')[1].split('void OnDevToolsMethodResult')[0];
    assert.match(detach, /pageFilterRequest_=0;\s*pageFilterId_\.clear\(\)/);
    assert.match(detach, /pageFilterRetryAt_=wantYouTubePageScript\(\)\?/);
    const reply = broker.split('void OnDevToolsMethodResult(')[1].split('if\(!mediaRequest_')[0];
    assert.match(reply, /if\(wantYouTubePageScript\(\)!=adding\)[\s\S]*?configurePageFilter\(\)/);
    const retry = broker.split('void retryPageFilter()')[1].split('static int filterKind')[0];
    assert.match(retry, /pageFilterAttempts_<3\?/);
    assert.match(retry, /if\(pageFilterRequest_\)return;/);
    assert.match(retry, /if\(!pageFilterRequest_\)retryPageFilter\(\)/);
    assert.match(broker, /if\(pageFilterRetryAt_&&GetTickCount64\(\)>=pageFilterRetryAt_\)/);
});

test('status bar reports actual network cancellations and not a synthetic YouTube result', () => {
    const panel=read('src/browser/NativeBrowserWorkspace.h');
    const mailbox=read('engine/browser/BrowserViewportMailboxWin.h');
    const handler = broker.split('cef_return_value_t OnBeforeResourceLoad(')[1].split('void OnAfterCreated(')[0];
    assert.match(handler, /const auto standard=armix_ad_filter_standard_match\([^;]+\);/);
    assert.match(handler, /const bool blocked=standard>=0\?standard==1:\s*armix_ad_filter_match\([^;]+\)!=0;/);
    assert.match(handler, /#else\s*const bool blocked=armix_ad_filter_match\([^;]+\)!=0;\s*#endif/);
    assert.match(handler, /if\(!blocked\)return RV_CONTINUE;\s*recordBlock\(browser,url\);\s*return RV_CANCEL;/);
    assert.match(broker,/blocked\)<<Mail::adNetworkCountShift/);
    assert.match(mailbox,/adNetworkCountMask&mediaTokenMask\)==0/);
    assert.match(panel,/if\(flags&Mail::adNetworkReceiptProtocol\)[\s\S]*?if\(count>0\)text\+=/);
    assert.match(panel,/shields\.isNotEmpty\(\)\?shields\+" \| "/);
});

test('assistant offers with MAIN FX unset, and announces confirmed default-on once', () => {
    const flow=read('src/Main.cpp').split('void serviceBrowserAdFilterAssistant(){')[1].split('void serviceBrowserMediaIntent(){')[0];
    assert.doesNotMatch(flow,/starterMainFxPassDone_|starterMixerPending\(/);
    assert.match(flow,/if\(!browserAdActivationAnnounced_&&browserHost_->requestedAdFilter\(\)&&\s*browserHost_->adFilterStatus\(\)==Filter::on\)/);
    assert.match(flow,/if\(nativeMixerHost_->browserAdFilterSpeech\(BrowserAdFeedback::active\)\)\s*browserAdActivationAnnounced_=true;/);
    assert.match(flow,/if\(dismissed\)browserAdOfferShown_=true/);
});

test('known first-party Watch envelopes admit missing stream formats, never using global scope', async () => {
    const {evalJS, Response, XMLHttpRequest} = make();
    const value = () => evalJS('(({streamingData, ...r}) => r)(' + player + ')');
    const raw = JSON.stringify({playerResponse:value(),adSlots:['unrelated']});
    const watch = 'https://www.youtube.com/youtubei/v1/get_watch';
    assert.equal(evalJS('JSON.parse(' + JSON.stringify(raw) + ').playerResponse.adSlots')[0], 2);
    const data = await new Response(watch,raw).text();
    assert.deepEqual(JSON.parse(data).adSlots,['unrelated']);
    assert.equal(JSON.parse(data).playerResponse.adSlots,undefined);
    const wrapped=await new Response(watch,{playerResponse:value()}).json();
    assert.equal(wrapped.playerResponse.adPlacements,undefined);
    assert.equal(new XMLHttpRequest(watch,{playerResponse:value()},'json').response.playerResponse.playerAds,undefined);
    assert.equal(await new Response('https://www.youtube.com/youtubei/v1/next',raw).text(),raw);
    const noIdentity = JSON.stringify({...value(),videoDetails:{}});
    const badStreamingData = JSON.stringify({...value(),streamingData:null});
    for(const body of [noIdentity,badStreamingData])
        assert.equal(await new Response(watch,body).text(),body);
    const result=evalJS("window[Symbol.for('arsonmix.youtube.standard.v1')].receipt()");
    assert.deepEqual(JSON.parse(JSON.stringify(result)),{enabled:true,recognized:3,descriptors:9});
});

test('explicit page receipt reports only executed work for the expected address', async () => {
    const {evalJS, Response} = make();
    const block = broker.split('R"ARMIX(')[1].split(')ARMIX"')[0];
    const probe = url => evalJS(block + JSON.stringify([url]) + ')');
    const watch = 'https://www.youtube.com/watch?v=123';
    assert.equal(probe(watch),1);
    assert.equal(probe('https://www.youtube.com/watch?v=other'),0);
    const bare = evalJS('(({streamingData, ...r}) => r)(' + player + ')');
    await new Response('https://www.youtube.com/youtubei/v1/get_watch',{playerResponse:bare}).json();
    assert.equal(probe(watch),3);
    evalJS("window[Symbol.for('arsonmix.youtube.standard.v1')](false)");
    assert.equal(probe(watch),0);
    evalJS("window[Symbol.for('arsonmix.youtube.standard.v1')](true)");
    assert.equal(probe(watch),1); // do not attribute pre-toggle results to the new enabled interval
    await new Response('https://www.youtube.com/youtubei/v1/get_watch',{
      playerResponse:evalJS('(({streamingData, ...r}) => r)(' + player + ')')
    }).json();
    assert.equal(probe(watch),3);
    evalJS("location.href='https://www.youtube.com/watch?v=other'");
    assert.equal(probe(watch),0);
    assert.equal(probe('https://www.youtube.com/watch?v=other'),1);
    evalJS("window[Symbol.for('arsonmix.youtube.standard.v1')](false)");
    assert.equal(probe('https://www.youtube.com/watch?v=other'),0);
    assert.match(broker,/case O::probeAdPage:[\s\S]*probeAdPage\(b,e\)/);
    assert.match(broker,/if\(loading\)invalidateAdPageReceipt\(\)/);
    assert.match(broker,/pageLoading_\|\|!frame\|\|frame->GetURL\(\).ToString\(\)!=pageReceiptUrl_/);
});

test('site exception belongs to the top-level host, not the request or embedded frame', () => {
    const handler = broker.split('cef_return_value_t OnBeforeResourceLoad(')[1].split('void OnAfterCreated(')[0];
    assert.match(handler, /browser->GetMainFrame\(\):nullptr;[\s\S]*?isSiteExcepted\(main\?main->GetURL\(\).ToString\(\):std::string\{\}\)/);
    assert.doesNotMatch(handler, /isSiteExcepted\(frame->GetURL/);
    assert.match(broker,/!filterActive_.*isDownload/);
    assert.match(broker,/isNavigation&&kind!=8/); // subframe matches upstream; main navigation remains separate
    assert.doesNotMatch(broker.split('static int filterKind(')[1].split('void syncAdFilter')[0],/RT_MAIN_FRAME/);
    assert.match(broker, /CefParseURL\(mainUrl,parts\)[\s\S]*?siteExceptions_\.enabled\(parsed\?CefString\(&parts\.host\)/);
    assert.match(broker, /frame->GetURL\(\).ToString\(\)!=url\|\|isSiteExcepted\(url\)/);
    assert.match(broker, /return siteExceptions_\.enabled\("www\.youtube\.com",filterWanted_\.load\(std::memory_order_acquire\)\)/);
    assert.match(broker, /holdYouTubeNavigation\(url,wantYouTubePageScript\(\),/);
});


test('reviewed Standard stubs retain original URL and normal browser CORS, never media',()=>{
 const response=broker.split('class LocalStubResponse final')[1].split('class WorkspaceClient;')[0];
 assert.match(response,/SetStatus\(200\)/);assert.match(response,/SetHeaderByName\("Cache-Control","no-store",true\)/);
 assert.match(response,/SetHeaderByName\("X-Content-Type-Options","nosniff",true\)/);
 assert.doesNotMatch(response,/Access-Control-Allow-Origin|SetURL|SetHeaderByName\("Location"/);
 const filter=broker.split('class StandardResourceRequest final')[1].split('CefRefPtr<CefRequestHandler> GetRequestHandler')[0];
 assert.match(filter,/armix_ad_filter_standard_decide/);assert.match(filter,/decision==1\)\{owner_->recordBlock\(browser,url\);return RV_CANCEL;\}/);
 assert.match(filter,/kind==1&&payload\.mime==1/);assert.match(filter,/kind==4&&payload\.mime==2/);
 assert.match(filter,/kind==2&&payload\.mime==3/);assert.match(filter,/kind==2&&payload\.mime==4/);
 assert.match(filter,/GetHeaderByName\("Range"\)/);assert.match(filter,/request->GetURL\(\)\.ToString\(\)!=url_/);
 assert.match(filter,/initiator_\.data\(\),initiator_\.size\(\),method\.data\(\),method\.size\(\)/);
 assert.match(filter,/networkReplacements_\.fetch_add/);assert.match(filter,/owner_->filterActive_\.load/);assert.match(filter,/owner_->isSiteExcepted/);
 assert.doesNotMatch(filter,/SetURL|Reload|pausePageMedia|audio_|RT_MEDIA/);
 assert.match(broker,/return new StandardResourceRequest\(this,origin\);/);
});


test('only cancellation receipts feed the local per-site URL list', () => {
    const method=broker.split('void recordBlock(')[1].split('bool filterWanted_')[0];
    assert.equal((method.match(/networkBlocks_\.fetch_add/g)||[]).length,1);
    assert.match(method,/CefParseURL\(top->GetURL\(\),site\)/);
    assert.match(method,/blockedLog_->record\(host,safe\)/);
    assert.doesNotMatch(method,/request\.(query|fragment|username|password)/);
    const panel=read('src/browser/NativeBrowserWorkspace.h');
    assert.match(panel,/blockedRequestsForSite\(out.host,lastObservedUrl_\)/);
    assert.match(panel,/paintedUrl!=lastConfirmedUrl_/);
});
