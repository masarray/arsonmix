// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/browser/BrowserViewportMailboxWin.h"
#include "../../engine/browser/BrowserBlockedRequestsWin.h"
#include "resume_endpoint_probe_win.h"
#include "browser_probe_progress_gap.h"
#include "../../engine/browser/BrowserProcessJobWin.h"
#include "../../engine/browser/BrowserEngineIngress.h"
#include "../../engine/core/DynamicPreparedMixerBlock.h"
#include <array>
#include <chrono>
#include <objbase.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
using namespace armix::browser;
using Mail=BrowserViewportMailbox;
int wmain(int argc,wchar_t** argv){
    const bool resumeFixture=argc==3&&std::wstring_view(argv[2])==L"--resume-audio";
    const bool rendererHang=argc==3&&std::wstring_view(argv[2])==L"--renderer-hang";
    const auto soakSeconds=argc==3&&std::wstring_view(argv[2])==L"--soak"?1800:
        argc==3&&std::wstring_view(argv[2])==L"--soak-60"?60:0;
    if(argc!=2&&!resumeFixture&&!rendererHang&&!soakSeconds)return 1;
    GUID id{};if(FAILED(CoCreateGuid(&id)))return 2;
    wchar_t tag[40]{};if(!StringFromGUID2(id,tag,40))return 2;
    auto name=[&](const wchar_t* kind){return std::wstring(L"Local\\ArSonMix.Workspace.")+kind+tag;};
    auto un=name(L"view"),pn=name(L"pcm");
    BrowserViewportMapping ui;BrowserPcmMapping pcm;
    if(!ui.create(un.c_str())||!pcm.create(pn.c_str()))return 3;
    auto& m=*ui.get();
    BrowserBlockedRequestsMapping blockedLog;
    if(!blockedLog.create(un.c_str()))return 61;
    // Pointer flood must not starve a critical ordered release.
    Mail::Event motion{};motion.op=Mail::Op::mouseMove;
    for(int i=0;i<Mail::capacity-16;++i)if(!m.push(motion))return 10;
    if(m.push(motion))return 10;
    Mail::Event critical{};critical.op=Mail::Op::mouseUp;
    if(!m.push(critical))return 10;
    Mail::Event drained{};
    for(int i=0;i<Mail::capacity-16;++i)if(!m.pop(drained)||drained.op!=Mail::Op::mouseMove)return 10;
    if(!m.pop(drained)||drained.op!=Mail::Op::mouseUp||m.pop(drained))return 10;
    m.resize(640,480,1000);Mail::store(m.visible,1);
    auto exe=std::filesystem::absolute(argv[1]);
    std::wstring cmd=L"\""+exe.wstring()+L"\" --armix-ui-map="+un+L" --armix-pcm-map="+pn+
        L" --armix-parent-pid="+std::to_wstring(GetCurrentProcessId())+
        (resumeFixture?L" --armix-workspace-fixture --armix-workspace-resume-fixture":L" --armix-workspace-fixture");
    const auto log=std::filesystem::absolute("browser-workspace-cef.log");
    const auto profile=std::filesystem::temp_directory_path()/(std::wstring(L"ArSonMix.Workspace.")+tag);
    const bool siteSmoke=GetEnvironmentVariableW(L"ARMIX_SITE_MASTER_SMOKE",nullptr,0)>0;
#if !defined(ARMIX_BROWSER_BRAVE_STANDARD)
    if(siteSmoke){std::cerr<<"SITE_MASTER_REQUIRES_STANDARD_BROKER"<<std::endl;return 62;}
#endif
    if(siteSmoke){
        cmd+=L" --host-resolver-rules=\"MAP on.armix.test 127.0.0.1, MAP off.armix.test 127.0.0.1, MAP inherited.armix.test 127.0.0.1, MAP probe.armix.test 127.0.0.1\"";
        std::filesystem::create_directories(profile);
        std::ofstream f(profile/"shields-site-policy-v2.txt");
        f<<"+on.armix.test\noff.armix.test\n";
        if(!f)return 62;
    }
    cmd+=L" --enable-logging --armix-log-file=\""+log.wstring()+L"\" --armix-profile=\""+profile.wstring()+L"\"";
    BrowserProcessJob job;PROCESS_INFORMATION pi{};
    if(!job.launch(exe.c_str(),cmd.data(),exe.parent_path().c_str(),pi))return 4;
    if(!job.limitsActive()){job.terminate();CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return 4;}
    BrowserEngineIngress ingress;
    if(!ingress.prepareDevice(48000,480)||!ingress.attach(pn.c_str(),pi.hProcess)){
        job.terminate();CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return 4;
    }
    // Actual canonical graph: independent physical MIC plus Browser.
    using namespace armix::mixer;
    DynamicChannelRoster roster;
    const auto add=[](std::size_t pos,ChannelRole role,const char* name,ProcessingFormat format){
        ChannelEdit e;e.kind=ChannelEdit::Kind::add;e.position=pos;e.role=role;e.text=name;e.format=format;return e;
    };
    const std::array channels{add(0,ChannelRole::input,"MIC",ProcessingFormat::mono),
        add(1,ChannelRole::input,"BROWSER",ProcessingFormat::stereo),add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    auto added=roster.edit(0,channels);
    if(!added.ok()||added.createdIds.size()!=3){job.terminate();CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return 11;}
    const auto mic=added.createdIds[0],browser=added.createdIds[1],main=added.createdIds[2];
    const auto wire=[&](ChannelId id){ChannelEdit e;e.kind=ChannelEdit::Kind::setPrimaryOutput;e.id=id;e.target=main;return e;};
    const std::array wires{wire(mic),wire(browser)};
    DynamicGraphRequest route;route.physicalInputs=1;route.maxFrames=480;
    route.sources={{mic,0,-1,false},{browser,-1,-1,true,DynamicSourceKind::playerDeck,armix::browser::sourceId}};
    DynamicPreparedMixerBlock graph;DynamicGraphError error;
    if(!roster.edit(1,wires).ok()||!DynamicPreparedMixerBlock::compile(roster,route,graph,error)||
       !graph.prepareLatency([](ChannelId)noexcept{return 0;},route.maxScratchBytes,error)){
        job.terminate();CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return 11;
    }
    std::array<float,480> l{},r{},mainL{},mainR{},physical{};physical.fill(.2f);
    const float* pins[]={physical.data()};
    const auto micSide=.2f*std::sqrt(.5f);
    const auto fx=[](ChannelId,float*,float*,int)noexcept{};
    bool graphOk=true,micOnly=false,browserHeard=false,browserContributing=false;
    std::uint64_t pulseSignalFrames=0;
    probe::ResumeEndpointProbe endpointProbe;
    auto endpointResult=resumeFixture?endpointProbe.start():E_NOTIMPL;
    const auto render=[&]{
        if(resumeFixture&&SUCCEEDED(endpointResult))endpointResult=endpointProbe.poll(true);
        const bool active=ingress.pull(l.data(),r.data(),480);
        const std::array<DynamicPlayerPcmBlock,1> block{{{armix::browser::sourceId,l.data(),r.data()}}};
        const auto view=active?std::span<const DynamicPlayerPcmBlock>(block):std::span<const DynamicPlayerPcmBlock>{};
        graphOk=graph.process(pins,1,mainL.data(),mainR.data(),480,fx,nullptr,nullptr,{},{},view)&&graphOk;
        const auto micSample=[&](float x){return std::abs(x-micSide)<1e-5f;};
        micOnly=std::all_of(mainL.begin(),mainL.end(),micSample)&&std::all_of(mainR.begin(),mainR.end(),micSample);
        browserContributing=active&&!micOnly;
        if(browserContributing){
            browserHeard=true;
            if(resumeFixture)for(std::size_t i=0;i<mainL.size();++i)
                if(std::abs(mainL[i]-micSide)>.04f&&std::abs(mainR[i]-micSide)>.04f)
                    ++pulseSignalFrames;
        }
        if(!active&&!micOnly)graphOk=false;
    };
    Mail* diagnosticMail=&m;
    const char* faultStage="startup";
    DWORD terminationError=0,brokerWait=WAIT_TIMEOUT;
    bool treeEmpty=false;
    auto finish=[&](int code){
        auto& reportMail=*diagnosticMail;
        DWORD before=0;GetExitCodeProcess(pi.hProcess,&before);
        const auto ready=Mail::load(reportMail.ready),serial=Mail::load(reportMail.frameSerial),stage=Mail::load(reportMail.startupStage);
        int width=0,height=0;
        if(reportMail.tryFrame()){width=reportMail.frameWidth;height=reportMail.frameHeight;reportMail.releaseFrame();}
        Mail::store(reportMail.closing,1);
        if(WaitForSingleObject(pi.hProcess,10000)!=WAIT_OBJECT_0){job.terminate();if(!code)code=90;}
        DWORD exit=0;GetExitCodeProcess(pi.hProcess,&exit);CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
        ingress.detach();job.close();
        std::error_code ignored;std::filesystem::remove_all(profile,ignored);
        const int result=code?code:(exit?91:0);
        if(result){
            std::ofstream report("browser-workspace-failure.json");
            report<<"{\"smokeExit\":"<<result<<",\"brokerExitBeforeClose\":"<<before
                <<",\"brokerExitAfterClose\":"<<exit<<",\"startupStage\":"<<stage<<",\"ready\":"<<ready
                <<",\"frameSerial\":"<<serial<<",\"width\":"<<width<<",\"height\":"<<height
                <<",\"faultStage\":\""<<faultStage<<"\",\"terminationError\":"<<terminationError
                <<",\"brokerWait\":"<<brokerWait<<",\"treeEmpty\":"<<(treeEmpty?"true":"false")<<"}\n";
        }
        return result;
    };
    auto wait=[&](auto predicate){
        const auto until=GetTickCount64()+20000;
        while(GetTickCount64()<until&&WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT){
            render();if(predicate())return true;
            Sleep(10);
        }
        return false;
    };
    auto color=[&](int w,int h,std::uint32_t rgb){
        if(!m.tryFrame())return false;
        const bool ok=m.frameWidth==w&&m.frameHeight==h&&
            (m.pixels[std::size_t(h/2)*w+w/2]&0xffffffu)==rgb;
        m.releaseFrame();return ok;
    };
    if(!wait([&]{return Mail::load(m.ready)&&color(640,480,0x223344);}))return finish(5);
    wchar_t phishingSmoke[2]{};
    if(GetEnvironmentVariableW(L"ARMIX_PHISHING_SMOKE",phishingSmoke,2)==1&&phishingSmoke[0]==L'1'){
        const auto policy=[&](int token,int intent,Mail::PhishingPolicy expected){
            Mail::Event e{};e.op=Mail::Op::phishingPolicy;e.a=token;e.b=intent;
            return m.push(e)&&wait([&]{return Mail::load(m.phishingPolicyAck)==Mail::phishingPolicyReceipt(token,expected);});
        };
        const auto navigate=[&](const std::string& url){
            Mail::Event e{};e.op=Mail::Op::navigate;if(url.size()>=sizeof(e.text))return false;
            std::copy(url.begin(),url.end(),e.text);return m.push(e);
        };
        const std::string benign="http://127.0.0.1:18765/phishing-benign.html";
        const auto toFixture="https://arsonmix-phishing.invalid/";
        const auto warningPixel=[&]{if(!m.tryFrame())return false;const bool ok=m.frameWidth==640&&m.frameHeight==480&&(m.pixels[5*640+5]&0xffffffu)==0x922d31;m.releaseFrame();return ok;};
        faultStage="phishing-default-active";
        if(!policy(1,0,Mail::PhishingPolicy::enabled))return finish(56);
        faultStage="phishing-blocked-local-warning";
        if(!navigate(toFixture)||!wait(warningPixel))return finish(57);
        faultStage="phishing-disabled-readback";
        if(!policy(2,2,Mail::PhishingPolicy::disabled))return finish(58);
        faultStage="phishing-benign-allowed";
        if(!navigate(benign)||!wait([&]{return color(640,480,0x223344);}))return finish(59);
        faultStage="phishing-reenabled";
        if(!policy(3,1,Mail::PhishingPolicy::enabled)||!navigate(toFixture)||!wait(warningPixel))return finish(60);
        const auto result=finish(0);
        if(!result)std::cout<<"CEF_PHISHING_LOCAL_DOMAIN_WARNING_AND_POLICY_PASS\\n";
        return result;
    }
#if defined(ARMIX_BROWSER_DOCUMENT_FILTER)
    if(siteSmoke){
        using S=Mail::SiteMaster;
        int token=10;
        const auto visit=[&](std::string_view host,S expected,std::uint32_t rgb,std::string_view path="/document-smoke.html?second"){
            const auto url="http://"+std::string(host)+":18764"+std::string(path);
            Mail::Event nav{};nav.op=Mail::Op::navigate;
            std::copy(url.begin(),url.end(),nav.text);
            std::string observedUrl;
            std::uint32_t observedPixel=0;
            if(!m.push(nav)||!wait([&]{
                if(!m.tryFrame())return false;
                observedUrl.assign(m.url,strnlen(m.url,sizeof(m.url)));
                if(m.frameWidth==640&&m.frameHeight==480)observedPixel=m.pixels[240*640+320]&0xffffffu;
                const bool matches=observedUrl==url&&m.frameWidth==640&&m.frameHeight==480&&observedPixel==rgb;
                m.releaseFrame();return matches;
            })){
                std::cerr<<"SITE_MASTER_FRAME_MISMATCH host="<<host<<" url="<<observedUrl
                    <<" center="<<std::hex<<observedPixel<<" expected="<<rgb<<std::dec<<std::endl;
                return false;
            }
            Mail::Event req{};req.op=Mail::Op::siteMasterPolicy;
            req.a=++token;std::copy(url.begin(),url.end(),req.text);
            if(!m.push(req))return false;
            // Receipt is current main frame-bound; stale previous pixels cannot pass.
            if(!wait([&]{return Mail::load(m.siteMasterAck)==Mail::siteMasterReceipt(token,expected);})){
                std::cerr<<"SITE_MASTER_ACK_MISMATCH host="<<host<<" actual="<<Mail::load(m.siteMasterAck)<<" expected="<<Mail::siteMasterReceipt(token,expected)<<std::endl;return false;
            }
            if(!graphOk)std::cerr<<"SITE_MASTER_GRAPH_FAILED host="<<host<<std::endl;
            return graphOk;
        };
        const auto filter=[&](bool on){
            Mail::Event ev{};ev.op=Mail::Op::setAdFilter;ev.a=on?1:0;
            return m.push(ev)&&wait([&]{return bool(Mail::load(m.ready)&Mail::adFilterEnabled)==on;});
        };
        const auto blocked=[&](std::string_view host){
            BrowserBlockedRequests::Site snap{};bool incomplete=false;
            return blockedLog.get()->read(host,snap,incomplete)&&snap.total>0&&!incomplete;
        };
        faultStage="site-master-global-off-explicit-on";
        if(!visit("on.armix.test",S::explicitOn,0x1f8060))return finish(62);
        if(!wait([&]{return blocked("on.armix.test");})){faultStage="site-master-global-off-explicit-on-network-receipt";return finish(62);}
        faultStage="site-master-global-off-explicit-off";
        if(!visit("off.armix.test",S::explicitOff,0xd88318)||blocked("off.armix.test"))return finish(63);
        faultStage="site-master-global-off-inherited";
        if(!visit("inherited.armix.test",S::inheritedOff,0xd88318)||blocked("inherited.armix.test"))return finish(64);
        faultStage="site-master-global-on-explicit-off";
        if(!filter(true)||!visit("off.armix.test",S::explicitOff,0xd88318)||blocked("off.armix.test"))return finish(65);
        faultStage="site-master-global-on-inherited";
        if(!visit("inherited.armix.test",S::inheritedOn,0x1f8060)||!wait([&]{return blocked("inherited.armix.test");}))return finish(66);
        faultStage="site-master-global-off-explicit-on-retained";
        if(!filter(false)||!visit("on.armix.test",S::explicitOn,0x1f8060))return finish(67);
        // Deliberately permissive referrerpolicy on the local test page.
        // The server classifies the actual HTTP Referer, not a renderer guess.
        faultStage="referrer-cap-site-explicit-on";
        if(!visit("on.armix.test",S::explicitOn,0x29824b,"/referrer-policy-smoke.html?cap"))return finish(68);
        faultStage="referrer-cap-site-explicit-off";
        if(!visit("off.armix.test",S::explicitOff,0x29824b,"/referrer-policy-smoke.html?full"))return finish(69);
        faultStage="referrer-cap-global-inherited";
        if(!filter(true)||!visit("inherited.armix.test",S::inheritedOn,0x29824b,"/referrer-policy-smoke.html?cap"))return finish(70);
        const auto result=finish(0);
        if(!result)std::cout<<"CEF_SITE_MASTER_TRI_STATE_NETWORK_COSMETIC_PCM_PASS\nCEF_NATIVE_CROSS_ORIGIN_REFERRER_CAP_PASS\n";
        return result;
    }
    wchar_t documentSmokeUrl[256]{};
    const auto documentSmokeLength=GetEnvironmentVariableW(L"ARMIX_DOCUMENT_SMOKE_URL",documentSmokeUrl,256);
    if(documentSmokeLength){
        std::wstring_view target(documentSmokeUrl);
        if(documentSmokeLength>=256||!target.starts_with(L"http://127.0.0.1:"))return finish(30);
        const auto navigate=[&](std::string_view suffix){
            Mail::Event nav{};nav.op=Mail::Op::navigate;
            if(target.size()+suffix.size()>=sizeof(nav.text))return false;
            std::size_t index=0;
            for(const auto ch:target){if(ch>127)return false;nav.text[index++]=static_cast<char>(ch);}
            for(const auto ch:suffix)nav.text[index++]=ch;
            return m.push(nav);
        };
        const auto filter=[&](bool enabled){
            Mail::Event event{};event.op=Mail::Op::setAdFilter;event.a=enabled?1:0;return m.push(event);
        };
        faultStage="document-loaded-filter-off";
        if(!navigate("")||!wait([&]{return color(640,480,0xc02b73);}))return finish(31);
        faultStage="same-document-filter-on";
        if(!filter(true)||!wait([&]{return color(640,480,0x20406a);}))return finish(32);
        faultStage="new-document-filter-on";
        if(!navigate("?second")||!wait([&]{return color(640,480,0x1f8060);}))return finish(33);
        faultStage="blocked-request-list-actual-network";
        if(!wait([&]{
            BrowserBlockedRequests::Site snapshot{};bool incomplete=false;
            if(!blockedLog.get()->read("127.0.0.1",snapshot,incomplete)||!snapshot.total||incomplete)return false;
            for(std::size_t i=0;i<std::min<std::size_t>(snapshot.recent,snapshot.entries.size());++i){
                const auto url=BrowserBlockedRequests::view(snapshot.entries[i].url);
                if(url.ends_with("/shields-blocked-beacon.png")&&url.find('?')==std::string_view::npos)return true;
            }
            return false;
        }))return finish(61);
        std::cout<<"CEF_SHIELDS_ACTUAL_BLOCKED_SITE_URL_PASS\n";
        faultStage="same-document-filter-off-again";
        if(!filter(false)||!wait([&]{return color(640,480,0xd88318);}))return finish(34);
        const auto scripts=[&](int token,int intent,std::string_view suffix,Mail::ScriptPolicy expected){
            Mail::Event event{};event.op=Mail::Op::scriptPolicy;event.a=token;event.b=intent;
            if(target.size()+suffix.size()>=sizeof(event.text))return false;
            std::size_t index=0;
            for(const auto ch:target){if(ch>127)return false;event.text[index++]=static_cast<char>(ch);}
            for(const auto ch:suffix)event.text[index++]=ch;
            return m.push(event)&&wait([&]{return Mail::load(m.scriptPolicyAck)==Mail::scriptPolicyReceipt(token,expected);});
        };
        const auto reload=[&]{Mail::Event e{};e.op=Mail::Op::reload;return m.push(e);};
        faultStage="site-script-query";
        if(!scripts(1,0,"?second",Mail::ScriptPolicy::allowed))return finish(35);
        faultStage="stale-site-script-intent";
        if(!scripts(2,1,"?stale",Mail::ScriptPolicy::rejected))return finish(36);
        faultStage="site-script-block-reload";
        if(!scripts(3,1,"?second",Mail::ScriptPolicy::blocked)||!reload()||
           !wait([&]{return color(640,480,0xc02b73);}))return finish(37);
        faultStage="site-script-restore-reload";
        if(!scripts(4,2,"?second",Mail::ScriptPolicy::allowed)||!reload()||
           !wait([&]{return color(640,480,0xd88318);}))return finish(38);
        // Local fixture only: two different schemeful sites on the same HTTP
        // loopback server. First-party Secure/SameSite=None cookie is seeded on
        // localhost; 127.0.0.1 then embeds localhost and receives a boolean.
        const auto cookie=[&](int token,int intent,Mail::CookiePolicy state){
            Mail::Event e{};e.op=Mail::Op::cookiePolicy;e.a=token;e.b=intent;
            return m.push(e)&&wait([&]{return Mail::load(m.cookiePolicyAck)==Mail::cookiePolicyReceipt(token,state);});
        };
        const auto localPath=target.find(L"/",std::wstring_view(L"http://127.0.0.1:").size());
        if(localPath==std::wstring_view::npos)return finish(39);
        const auto port=std::wstring(target.substr(std::wstring_view(L"http://127.0.0.1:").size(),
                                  localPath-std::wstring_view(L"http://127.0.0.1:").size()));
        if(port.empty()||port.find_first_not_of(L"0123456789")!=std::wstring::npos)return finish(39);
        const auto navigateCookie=[&](bool first,std::wstring_view suffix){
            const auto url=(first?L"http://localhost:":L"http://127.0.0.1:")+port+L"/cookie-policy-smoke.html"+std::wstring(suffix);
            Mail::Event e{};e.op=Mail::Op::navigate;
            if(url.size()>=sizeof(e.text))return false;
            for(std::size_t n=0;n<url.size();++n)e.text[n]=static_cast<char>(url[n]);
            return m.push(e);
        };
        faultStage="cookie-policy-initial-default";
        if(!cookie(1,0,Mail::CookiePolicy::normal))return finish(40);
        faultStage="cookie-first-party-baseline";
        if(!navigateCookie(true,L"?seed")||!wait([&]{return color(640,480,0x34a853);}))return finish(41);
        faultStage="cookie-third-party-default";
        if(!navigateCookie(false,L"?parent")||!wait([&]{return color(640,480,0x43a047);}))return finish(42);
        faultStage="cookie-third-party-block";
        if(!cookie(2,1,Mail::CookiePolicy::blocked)||!navigateCookie(false,L"?parent-block")||
           !wait([&]{return color(640,480,0xe65100);}))return finish(43);
        faultStage="cookie-first-party-still-allowed";
        if(!navigateCookie(true,L"?check")||!wait([&]{return color(640,480,0x34a853);}))return finish(44);
        faultStage="cookie-policy-reset";
        if(!cookie(3,2,Mail::CookiePolicy::normal)||!navigateCookie(false,L"?parent-reset")||
           !wait([&]{return color(640,480,0x43a047);}))return finish(45);
        const auto status=finish(0);
        if(!status)std::cout<<"CEF_DOCUMENT_CSS_ON_NAVIGATE_OFF_PASS\nCEF_NATIVE_SITE_SCRIPT_POLICY_PASS\nCEF_COOKIE_POLICY_TWO_ORIGIN_PASS\n";
        return status;
    }
#endif
    if(resumeFixture){
        // Optional exact-runtime diagnostic. The interval leaves at least
        // two seconds of real silence between the two user-initiated bursts.
        std::array<std::uint64_t,2> measured{},endpointWindows{};
        const auto baselineEndpointWindows=endpointProbe.toneWindows;
        for(std::size_t i=0;i<measured.size();++i){
            pulseSignalFrames=0;
            if(SUCCEEDED(endpointResult))endpointResult=endpointProbe.poll(false);
            endpointProbe.resetWindow();
            const auto startEndpointWindows=endpointProbe.toneWindows;
            Mail::Event click{};click.op=Mail::Op::mouseDown;
            click.a=320;click.b=240;click.d=1;click.modifiers=16;
            if(!m.push(click))return finish(20);
            click.op=Mail::Op::mouseUp;click.modifiers=0;
            if(!m.push(click))return finish(20);
            const auto clicked=GetTickCount64();
            if(!wait([&]{return GetTickCount64()-clicked>=4000;}))return finish(20);
            measured[i]=pulseSignalFrames;
            endpointWindows[i]=endpointProbe.toneWindows-startEndpointWindows;
        }
        constexpr std::uint64_t expected=48000;
        const bool complete=graphOk&&std::all_of(measured.begin(),measured.end(),[](auto n){
            return n>=expected*98/100&&n<=expected*102/100;
        });
        std::ofstream("browser-resume-pcm-receipt.json")
            <<"{\"expectedFrames\":"<<expected<<",\"firstSignalFrames\":"<<measured[0]
            <<",\"resumeSignalFrames\":"<<measured[1]<<",\"mixerPcmComplete\":"<<(complete?"true":"false")
            <<",\"directEndpointMeasured\":"<<(SUCCEEDED(endpointResult)?"true":"false")
            <<",\"endpointHresult\":"<<endpointResult
            <<",\"endpointBaselineToneWindows\":"<<baselineEndpointWindows
            <<",\"endpointFirstToneWindows\":"<<endpointWindows[0]
            <<",\"endpointResumeToneWindows\":"<<endpointWindows[1]<<"}\n";
        if(FAILED(endpointResult)||baselineEndpointWindows!=0){
            faultStage="resume-endpoint-inconclusive";return finish(21);
        }
        if(endpointWindows[0]!=0||endpointWindows[1]!=0){
            faultStage="resume-direct-endpoint-leak";return finish(22);
        }
        faultStage="resume-pcm-coverage";
        return finish(complete?0:20);
    }
    // Read actual CEF host zoom, not a host-side optimistic percentage.
    faultStage="zoom-readback";
    if(!wait([&]{return Mail::load(m.zoomPercent)==100;}))return finish(17);
    const auto zoom=[&](int direction,int expected){
        Mail::Event z{};z.op=Mail::Op::zoom;z.a=direction;
        return m.push(z)&&wait([&]{return Mail::load(m.zoomPercent)==expected;});
    };
    if(!zoom(1,110)||!zoom(-1,100)||!zoom(-1,90)||!zoom(0,100))return finish(17);
    faultStage="keyboard-once";
    if(!(Mail::load(m.ready)&Mail::nativeKeyProtocol))return finish(19);
    Mail::Event e{};e.op=Mail::Op::focus;e.a=1;if(!m.push(e))return finish(6);
    e={};e.op=Mail::Op::mouseDown;e.a=30;e.b=20;e.d=1;e.modifiers=16;if(!m.push(e))return finish(19);
    e.op=Mail::Op::mouseUp;e.modifiers=0;if(!m.push(e))return finish(19);
    const auto sendKey=[&](int vk,int text,int modifiers=0){
        using Phase=Mail::KeyPhase;
        const auto scan=int(MapVirtualKeyW(UINT(vk),MAPVK_VK_TO_VSC)<<16)|1;
        Mail::Event key{};key.op=Mail::Op::key;key.a=vk;key.b=scan;
        key.c=int(Phase::down);key.modifiers=modifiers;
        if(!m.push(key))return false;
        if(text){key.a=text;key.c=int(Phase::text);if(!m.push(key))return false;}
        key.a=vk;key.c=int(Phase::up);key.b=scan|0xc0000000u;return m.push(key);
    };
    // Repeated letters must remain, while one Backspace and a shifted
    // punctuation event must each apply exactly once in a real CEF input.
    if(!sendKey('O','o')||!sendKey('O','o')||!sendKey('K','k')||
       !sendKey('X','x')||!sendKey(VK_BACK,8)||!sendKey('1','!',2)||!sendKey(VK_ESCAPE,0)||
       !wait([&]{return color(640,480,0x5f2070)||color(640,480,0xd01010);})||
       !color(640,480,0x5f2070))return finish(19);
    faultStage="pointer-pcm";
    if(soakSeconds&&!sendKey(VK_F7,0))return finish(75);
    e={};e.op=Mail::Op::mouseDown;e.a=320;e.b=240;e.d=1;e.modifiers=16;if(!m.push(e))return finish(6);
    e.op=Mail::Op::mouseUp;e.modifiers=0;if(!m.push(e))return finish(6);
    if(!wait([&]{return color(640,480,0x008040)&&browserHeard&&ingress.transferredFrames()>0;}))return finish(7);
    if(rendererHang){
        faultStage="renderer-hang-with-live-broker";
        const auto beforeBeat=Mail::load(m.heartbeat);
        if(!sendKey(VK_F8,0))return finish(71);
        Sleep(100);
        if(!sendKey(VK_SPACE,0))return finish(71);
        // Unlike broker SuspendThread, this is an actual hung page renderer.
        const auto deadline=GetTickCount64()+25000;
        bool fault=false,brokerAliveAfterInput=false;
        while(GetTickCount64()<deadline){
            render();
            brokerAliveAfterInput|=Mail::load(m.heartbeat)>beforeBeat;
            if(Mail::rendererFailed(Mail::load(m.startupStage))){fault=true;break;}
            if(WaitForSingleObject(pi.hProcess,0)!=WAIT_TIMEOUT)break;
            Sleep(10);
        }
        if(!fault||!brokerAliveAfterInput||!graphOk)return finish(72);
        ingress.requestDetach();render();
        if(!micOnly||!graphOk)return finish(73);
        Mail::store(m.closing,1);
        // Same bounded grace period as the GUI owner, not a requirement that
        // a known-hung renderer shuts down cooperatively.
        const auto grace=GetTickCount64()+5000;
        while(GetTickCount64()<grace&&(!job.empty()||WaitForSingleObject(pi.hProcess,0)!=WAIT_OBJECT_0)){
            render();Sleep(10);
        }
        if(!job.empty()||WaitForSingleObject(pi.hProcess,0)!=WAIT_OBJECT_0){
            if(!job.terminate())return finish(74);
        }
        const auto retired=GetTickCount64()+5000;
        while(GetTickCount64()<retired){
            render();
            if(job.empty()&&WaitForSingleObject(pi.hProcess,0)==WAIT_OBJECT_0&&ingress.tryReap())break;
            Sleep(10);
        }
        if(!job.empty()||WaitForSingleObject(pi.hProcess,0)!=WAIT_OBJECT_0||
           !ingress.tryReap()||!graphOk||!micOnly)return finish(74);
        CloseHandle(pi.hThread);CloseHandle(pi.hProcess);job.close();
        std::error_code ignored;std::filesystem::remove_all(profile,ignored);
        std::cout<<"RENDERER_HANG_RECOVERY_SIGNAL_MIC_CONTINUED\n";
        return 0;
    }
    if(soakSeconds){
        faultStage="viewport-pcm-soak";
        // Use same actual CEF OSR/PCM/graph entrypoint as normal smoke.
        // No website, network, or copyrighted media is required.
        auto beforeFrames=ingress.transferredFrames();
        auto beforeSerial=Mail::load(m.frameSerial);
        auto lastFrames=beforeFrames;
        auto lastSerial=beforeSerial;
        auto lastWrite=BrowserPcmMailbox::load(pcm.get()->write);
        probe::ProgressGap producer(probe::pcmGapLimitMs),consumer(probe::pcmGapLimitMs),
            contribution(probe::pcmGapLimitMs),presentation(probe::visibleFrameGapLimitMs);
        const auto start=GetTickCount64();
        producer.active(true,start);consumer.active(true,start);contribution.active(true,start);
        std::uint64_t windows=0,peak=0,budget=0;
        // A synthetic render clock must schedule absolute 10ms deadlines;
        // Sleep(10) after DSP includes scheduler rounding and DSP work, so
        // a slow test runner can consume much less than 48k frames/sec.
        HANDLE renderTimer=CreateWaitableTimerExW(nullptr,nullptr,0x00000002,TIMER_MODIFY_STATE|SYNCHRONIZE);
        if(!renderTimer){faultStage="soak-render-clock-init";return finish(79);}
        struct CloseRenderTimer{HANDLE timer;~CloseRenderTimer(){CloseHandle(timer);}} timerGuard{renderTimer};
        using RenderClock=std::chrono::steady_clock;
        auto nextRender=RenderClock::now();
        std::uint64_t lateQuanta=0,totalCallbacks=0;
        const auto waitRender=[&] {
            nextRender+=std::chrono::milliseconds(10);
            const auto now=RenderClock::now();
            if(now>nextRender+std::chrono::milliseconds(10)){
                ++lateQuanta;nextRender=now+std::chrono::milliseconds(10);
            }
            if(now<nextRender){
                LARGE_INTEGER due{};
                due.QuadPart=-std::max<std::int64_t>(1,
                    std::chrono::duration_cast<std::chrono::nanoseconds>(nextRender-now).count()/100);
                if(!SetWaitableTimer(renderTimer,&due,0,nullptr,nullptr,FALSE))return false;
                if(WaitForSingleObject(renderTimer,1000)!=WAIT_OBJECT_0)return false;
            }
            return true;
        };
        const auto reportGaps=[&](bool pass){
            std::ofstream("browser-viewport-gap-receipt.json")
                <<"{\"pass\":"<<(pass?"true":"false")<<",\"verifiedWindows\":"<<windows
                <<",\"maxProducerGapMs\":"<<producer.maximumMs()<<",\"maxConsumerGapMs\":"<<consumer.maximumMs()
                <<",\"maxMainContributionGapMs\":"<<contribution.maximumMs()<<",\"maxVisibleFrameGapMs\":"<<presentation.maximumMs()
                <<",\"renderCallbacks\":"<<totalCallbacks<<",\"lateRenderQuanta\":"<<lateQuanta
                <<",\"pcmGapLimitMs\":"<<probe::pcmGapLimitMs<<",\"visibleFrameGapLimitMs\":"<<probe::visibleFrameGapLimitMs<<"}\n";
        };
        const auto failGap=[&](const char* stage){faultStage=stage;reportGaps(false);return finish(78);};
        for(int elapsed=0;elapsed<soakSeconds;elapsed+=5){
            const bool show=elapsed<soakSeconds/3||elapsed>=2*soakSeconds/3;
            Mail::store(m.visible,show?1:0);
            if(!presentation.active(show,GetTickCount64()))return failGap("visible-frame-gap");
            browserHeard=false;
            const auto beforeCallbacks=totalCallbacks;
            const auto deadline=GetTickCount64()+5000;
            while(GetTickCount64()<deadline&&WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT){
                render();++totalCallbacks;
                const auto now=GetTickCount64();
                const auto write=BrowserPcmMailbox::load(pcm.get()->write);
                const auto frames=ingress.transferredFrames();
                const auto serial=Mail::load(m.frameSerial);
                const bool producerOk=producer.sample(now,write>lastWrite);
                const bool consumerOk=consumer.sample(now,frames>lastFrames);
                const bool contributionOk=contribution.sample(now,browserContributing);
                const bool frameOk=presentation.sample(now,serial>lastSerial);
                lastWrite=write;lastFrames=frames;lastSerial=serial;
                if(!producerOk)return failGap("browser-pcm-producer-gap");
                if(!consumerOk)return failGap("browser-pcm-consumer-gap");
                if(!contributionOk)return failGap("browser-main-contribution-gap");
                if(!frameOk)return failGap("visible-frame-gap");
                if(!waitRender()){faultStage="soak-render-clock-wait";reportGaps(false);return finish(79);}
            }
            const auto frames=ingress.transferredFrames();
            const auto serial=Mail::load(m.frameSerial);
            const auto beat=static_cast<ULONGLONG>(Mail::load(m.heartbeat));
            if(WaitForSingleObject(pi.hProcess,0)!=WAIT_TIMEOUT||!beat||
               browserHeartbeatExpired(GetTickCount64(),beat)||!graphOk||!browserHeard||
               frames-beforeFrames<120000||(show&&serial<=beforeSerial)){
                const auto diag=ingress.diagnostic();
                std::ofstream("browser-soak-window-failure.json")
                    <<"{\"windows\":"<<windows<<",\"renderCallbacks\":"<<totalCallbacks-beforeCallbacks
                    <<",\"transferredFrames\":"<<frames-beforeFrames<<",\"ipcDropped\":"<<diag.ipcDropped
                    <<",\"fifoFill\":"<<diag.fifo.fillFrames<<",\"fifoUnderflow\":"<<diag.fifo.underflowFrames
                    <<",\"fifoPriming\":"<<diag.fifo.primingFrames<<",\"fifoOverflow\":"<<diag.fifo.overflowFrames
                    <<",\"graphOk\":"<<(graphOk?"true":"false")<<",\"browserHeard\":"<<(browserHeard?"true":"false")
                    <<",\"frameProgress\":"<<(serial-beforeSerial)<<",\"heartbeatAgeMs\":"<<(GetTickCount64()-beat)<<"}\n";
                reportGaps(false);return finish(76);
            }
            beforeFrames=frames;beforeSerial=serial;++windows;
        }
        reportGaps(true);
        (void)job.memoryReceipt(peak,budget);
        ingress.requestDetach();render();
        if(!graphOk||!micOnly)return finish(77);
        const int result=finish(0);
        if(!result){
            std::ofstream("browser-viewport-soak-receipt.json")<<"{\"seconds\":"<<soakSeconds
                <<",\"verifiedWindows\":"<<windows<<",\"peakCommitBytes\":"<<peak
                <<",\"budgetBytes\":"<<budget<<",\"micContinued\":true}\n";
            std::cout<<"BROWSER_VIEWPORT_PCM_SOAK_PASS\n";
        }
        return result;
    }
    const bool hasAdFilter=(Mail::load(m.ready)&Mail::adFilterProtocol)!=0;
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
    constexpr bool standardRequired=true;
    if(!hasAdFilter){faultStage="standard-runtime-no-filter-protocol";return finish(23);}
#else
    constexpr bool standardRequired=false;
#endif
    if(hasAdFilter){
        faultStage="ad-filter-toggle-live-pcm";
        const auto framesBefore=ingress.transferredFrames();
        if(Mail::load(m.ready)&(Mail::adFilterEnabled|Mail::adFilterPending))return finish(23);
        Mail::Event optIn{};optIn.op=Mail::Op::setAdFilter;optIn.a=1;
        browserHeard=false;
        // The data: PCM fixture is not a web document and launches with the
        // immutable early-scriptlet policy OFF. Standard's live toggle must
        // enable network filtering without falsely reporting executed scriptlets.
        // Legacy still registers its DevTools page script on live enable.
        constexpr LONG64 filterStateMask=Mail::adFilterEnabled|Mail::adFilterPending|
            Mail::adFilterFailed|Mail::adPageScriptRegistered;
        constexpr LONG64 expectedOn=Mail::adFilterEnabled|
            (standardRequired?0:Mail::adPageScriptRegistered);
        if(!m.push(optIn)||!wait([&]{return (Mail::load(m.ready)&filterStateMask)==expectedOn&&
            ingress.transferredFrames()>framesBefore+4800&&browserHeard&&graphOk;}))return finish(23);
        faultStage="ad-filter-disable-live-pcm";
        const auto framesOn=ingress.transferredFrames();
        browserHeard=false;
        optIn.a=0;
        if(!m.push(optIn)||!wait([&]{return (Mail::load(m.ready)&filterStateMask)==0&&
            ingress.transferredFrames()>framesOn+4800&&browserHeard&&graphOk;}))return finish(23);
    }
    m.resize(800,500,1000);
    if(!wait([&]{return color(800,500,0x008040);}))return finish(8);
    faultStage="hidden-pcm";
    Mail::store(m.visible,0);
    const auto hiddenFrames=ingress.transferredFrames(),hiddenAt=GetTickCount64();
    browserHeard=false;
    // Verify producer progress and actual graph contribution while the viewport is hidden.
    if(!wait([&]{return GetTickCount64()-hiddenAt>=500&&
        ingress.transferredFrames()>hiddenFrames+4800&&browserHeard&&graphOk;}))return finish(18);
    if(Mail::load(m.ready)&Mail::mediaToggleProtocol){
        faultStage="hidden-media-ack-retention";
        // The data: fixture is intentionally ineligible for transport. The real
        // worker must return unavailable WITH the request token, while hidden
        // and after several ad-filter ticks. Do not relax the URL guard.
        Mail::Event transport{};transport.op=Mail::Op::toggleMedia;transport.a=41;
        constexpr auto expected=(LONG64(41)<<Mail::mediaTokenShift)|
            Mail::mediaStateBits(Mail::MediaState::unavailable);
        const auto matches=[&]{return
            (Mail::load(m.ready)&(Mail::mediaTokenMask|Mail::mediaStateMask))==expected;};
        if(!m.push(transport)||!wait(matches))return finish(24);
        const auto acknowledgedAt=GetTickCount64();
        if(!wait([&]{return GetTickCount64()-acknowledgedAt>=340;})||
            !matches()||Mail::load(m.visible)!=0||!graphOk)return finish(24);
    }
    const auto serial=Mail::load(m.frameSerial);Mail::store(m.visible,1);
    if(!wait([&]{return Mail::load(m.frameSerial)>serial&&color(800,500,0x008040);}))return finish(9);
    // Real broker UI-thread stall at actual monotonic watchdog expiry.
    faultStage="heartbeat";
    if(!wait([&]{return Mail::load(m.heartbeat)>0;}))return finish(12);
    if(SuspendThread(pi.hThread)==DWORD(-1))return finish(12);
    const auto beat=static_cast<ULONGLONG>(Mail::load(m.heartbeat));
    if(!wait([&]{return browserHeartbeatExpired(GetTickCount64(),beat);})||
       Mail::load(m.heartbeat)!=static_cast<LONG64>(beat)||
       browserHeartbeatExpired(beat+9999,beat)){
        ResumeThread(pi.hThread);return finish(12);
    }
    // Match host recovery: detach the source without waiting for the worker.
    ingress.requestDetach();
    render();if(!graphOk||!micOnly){ResumeThread(pi.hThread);return finish(14);}
    faultStage="terminate";
    if(!job.terminate()){
        terminationError=GetLastError();
        ResumeThread(pi.hThread);return finish(13);
    }
    // Job accounting and process signalling are independent observations.
    // Wait for BOTH, with a bounded deadline and uninterrupted graph pulls.
    faultStage="tree-and-broker-exit";
    const auto deadline=GetTickCount64()+5000;
    do{
        render();treeEmpty=job.empty();
        brokerWait=WaitForSingleObject(pi.hProcess,0);
        if(treeEmpty&&brokerWait==WAIT_OBJECT_0)break;
        Sleep(10);
    }while(GetTickCount64()<deadline);
    if(!treeEmpty||brokerWait!=WAIT_OBJECT_0)return finish(13);
    faultStage="ingress-retire";
    const auto reapDeadline=GetTickCount64()+5000;
    while(GetTickCount64()<reapDeadline&&!ingress.tryReap()){render();Sleep(10);}
    if(!ingress.tryReap())return finish(14);
    render();if(!graphOk||!micOnly)return finish(14);
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);job.close();
    // Restart with fresh IPC but same profile. Keep canonical graph alive.
    const auto un2=un+L".restart",pn2=pn+L".restart";
    BrowserViewportMapping ui2;BrowserPcmMapping pcm2;
    if(!ui2.create(un2.c_str())||!pcm2.create(pn2.c_str()))return 15;
    auto& m2=*ui2.get();diagnosticMail=&m2;faultStage="restart";
    m2.resize(640,480,1000);Mail::store(m2.visible,1);
    // CreateProcess may modify its input: construct a new command line.
    std::wstring cmd2=L"\""+exe.wstring()+L"\" --armix-ui-map="+un2+L" --armix-pcm-map="+pn2+
        L" --armix-parent-pid="+std::to_wstring(GetCurrentProcessId())+L" --armix-workspace-fixture"+
        L" --armix-profile=\""+profile.wstring()+L"\"";
    if(!job.launch(exe.c_str(),cmd2.data(),exe.parent_path().c_str(),pi))return 15;
    if(!ingress.attach(pn2.c_str(),pi.hProcess))return finish(15);
    if(!wait([&]{return Mail::load(m2.ready)&&Mail::load(m2.frameSerial)>0&&Mail::load(m2.heartbeat)>0;})){
        Mail::store(m2.closing,1);return finish(15);
    }
    faultStage="restart-pcm";
    browserHeard=false;
    e={};e.op=Mail::Op::focus;e.a=1;if(!m2.push(e))return finish(15);
    e={};e.op=Mail::Op::mouseDown;e.a=320;e.b=240;e.d=1;e.modifiers=16;if(!m2.push(e))return finish(15);
    e.op=Mail::Op::mouseUp;e.modifiers=0;if(!m2.push(e))return finish(15);
    if(!wait([&]{return browserHeard&&ingress.transferredFrames()>0;}))return finish(15);
    faultStage="restart-clean-exit";
    ingress.requestDetach(); // close follows the same immediate, nonblocking disconnect as the host
    render();if(!graphOk||!micOnly)return finish(19);
    Mail::store(m2.closing,1);
    const auto closeDeadline=GetTickCount64()+10000;
    while(GetTickCount64()<closeDeadline){
        render();if(WaitForSingleObject(pi.hProcess,0)==WAIT_OBJECT_0&&job.empty())break;Sleep(10);
    }
    if(WaitForSingleObject(pi.hProcess,0)!=WAIT_OBJECT_0||!job.empty())return finish(16);
    const auto retireDeadline=GetTickCount64()+5000;
    while(GetTickCount64()<retireDeadline&&!ingress.tryReap()){render();Sleep(10);}
    if(!ingress.tryReap())return finish(19);
    render();if(!graphOk||!micOnly)return finish(19);
    const auto code=finish(0);if(code||!graphOk)return code?code:16;
    std::ofstream("browser-workspace-receipt.json")<<"{\"pass\":true,\"actualCefFrame\":true,\"pointerInput\":true,\"keyboardTextExactlyOnce\":true,\"pcmCaptured\":true,\"resize\":true,\"hideShowSameProcess\":true,\"cleanExit\":true,\"jobLimits\":true,\"heartbeatStall\":true,\"forcedTreeExit\":true,\"micContinued\":true,\"sameProfileRestart\":true,\"zoomReadbackReset\":true,\"hiddenPcmContinued\":true,\"closeMicContinued\":true,\"closeTreeAndWorkerReaped\":true,\"adFilterTogglePreservedPcm\":"<<(hasAdFilter?"true":"false")<<",\"adFilterBraveStandardProfile\":"<<(standardRequired?"true":"false")<<"}\n";
    std::cout<<"CEF_WORKSPACE_FRAME_INPUT_PCM_RESIZE_HIDE_SHOW_PASS\n";return 0;
}
