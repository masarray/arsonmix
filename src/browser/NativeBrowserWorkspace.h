// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "BrowserWorkspaceLayout.h"
#include "../native_mixer/MixerRibbonGeometry.h"
#include "BrowserAddressPolicy.h"
#include "BrowserLandingPresentation.h"
#include "BrowserLandingView.h"
#include "../../engine/browser/BrowserEngineIngress.h"
#include "../../engine/browser/BrowserMediaTransport.h"
#if defined(_WIN32)
#include "../../engine/browser/BrowserViewportMailboxWin.h"
#include "../../engine/browser/BrowserBlockedRequestsWin.h"
#include "../../engine/browser/BrowserProcessJobWin.h"
#include "../../engine/browser/BrowserRecoveryBudget.h"
#include <commctrl.h>
#endif
#include "BrowserChromeMenu.h"
#include "BrowserShieldsPanel.h"
#include "BrowserShieldsChrome.h"
#include "../../engine/browser/BrowserShieldsSiteExceptions.h"
#include "../NativeOwnedFloatingWindow.h"
#include "../ArSonFloatingCloseButton.h"
#include <optional>
#include <utility>
#include <functional>
#include <memory>
#include <new>
#include <cstring>
#include <cmath>
namespace armix::native_mixer {
using BrowserLayout=armix::browser::BrowserWorkspaceLayout;
using BrowserDock=armix::browser::DockSide;
// One minimum runtime completeness check for UI admission and broker relaunch.
// A missing critical binary is not a normal process crash: never launch the
// executable alone, copy another DLL into it, or restore a quarantined file.
inline bool browserRuntimeFilesPresent(const juce::File& root){
    return root.getChildFile("ArSonBrowser.exe").existsAsFile()&&
           root.getChildFile("ArSonBrowser.dll").existsAsFile()&&
           root.getChildFile("libcef.dll").existsAsFile();
}
#if defined(_WIN32)
// Presentation only: an empty browser HWND region keeps its CEF view,
// audio ingress, focus policy and stored dock geometry alive underneath.
inline bool setBrowserPeerOccluded(HWND peer,bool occluded)noexcept{
    if(!peer)return true;
    if(!occluded)return SetWindowRgn(peer,nullptr,TRUE)!=FALSE;
    const auto empty=CreateRectRgn(0,0,0,0);
    if(!empty)return false;
    if(SetWindowRgn(peer,empty,TRUE))return true; // OS owns successful region
    DeleteObject(empty);return false;
}
#endif
class BrowserRuntimeSession final : private juce::Timer {
public:
    ~BrowserRuntimeSession(){
        stop();stopTimer();
#if defined(_WIN32)
        releaseProcess(); // closing was signalled; broker also watches parent exit
#endif
    }
    void configure(armix::browser::BrowserEngineIngress& ingress,juce::File profile){ingress_=&ingress;profile_=std::move(profile);}
    void setVerifiedRuntimeRoot(juce::File root){runtimeRoot_=std::move(root);}
    void setPresentationMuted(bool muted)noexcept{
#if defined(_WIN32)
        if(ingress_)ingress_->setPresentationMuted(muted);
#else
        juce::ignoreUnused(muted);
#endif
    }
    // Visibility alone is not a media command (e.g. Focus Tuning).
    void pausePageMedia(){
#if defined(_WIN32)
        if(running()){pendingMediaPause_=true;flushMediaPause();}
#endif
    }
    std::function<void(const juce::String&)> onMediaFeedback;
    // A remote view sees only a bounded host capability and exact broker receipt.
    armix::browser::MediaTransportObservation mediaTransportState(){
#if defined(_WIN32)
        auto* m=ui_.get();const bool available=running()&&m&&lastConfirmedUrl_.isNotEmpty()&&
            (Mail::load(m->ready)&Mail::mediaToggleProtocol)!=0;
        return mediaReceipt_.observe(available,mediaPending_);
#else
        return mediaReceipt_.observe(false,false);
#endif
    }
    std::optional<armix::browser::MediaTransportObservation> startRemoteMediaToggle(std::uint64_t context,std::uint64_t revision){
        const auto before=mediaTransportState();
        if(!before.ready||before.busy||before.context!=context||before.revision!=revision||!toggleMediaPlayback())return {};
        const auto after=mediaTransportState();
        if(after.command==before.command||!after.busy)return {};
        return after;
    }
    // A transport click never opens, unmutes, or remaps the mixer pipeline.
    bool toggleMediaPlayback(){
#if defined(_WIN32)
        auto* mailbox=ui_.get();
        if(!running()||!mailbox){status="Open Browser and start media first";return false;}
        const auto ready=Mail::load(mailbox->ready);
        const auto now=juce::Time::getMillisecondCounter();
        if(!(ready&Mail::mediaToggleProtocol)){status="Play/Pause requires updated BrowserRuntime";return false;}
        if(mediaPending_)return true;
        if(lastConfirmedUrl_.isEmpty()){status="Start media in the current page first";return false;}
        const int token=mediaToken_==0x7fffffff?1:mediaToken_+1;
        Mail::Event e{};e.op=Mail::Op::toggleMedia;e.a=token;
        std::memcpy(e.text,lastConfirmedUrl_.toRawUTF8(),lastConfirmedUrl_.getNumBytesAsUTF8());
        if(!mailbox->push(e)){status="Browser input busy; retry";return false;}
        mediaToken_=token;
        mediaPending_=true;mediaReceipt_.submitted();
        showMediaFeedback("Requesting Play/Pause",now);
        return true;
#else
        status="Browser runtime is available in Windows FIELD only";return false;
#endif
    }
    juce::String mediaCommandStatus()const{
#if defined(_WIN32)
        return mediaFeedback_;
#else
        return {};
#endif
    }
    bool hasFirstWebsiteFrame()const noexcept{
#if defined(_WIN32)
        return firstWebsiteAt_!=0;
#else
        return false;
#endif
    }
    juce::String startupTiming()const{
#if defined(_WIN32)
        if(!startupBeginAt_)return {};
        const auto elapsed=[this](ULONGLONG at){return at?
            juce::String(juce::int64(at-startupBeginAt_))+" ms":juce::String("not observed");};
        return "BrowserRuntime ready (observed): "+elapsed(runtimeReadyAt_)+
            "\nFirst HTTP viewport paint received: "+elapsed(firstWebsiteAt_)+lastFailureReport_;
#else
        return {};
#endif
    }
    bool start(){
#if defined(_WIN32)
        if(process_){
            if(running())return true;
            restart_=true;automaticRestart_=false;
            return true; // wait for old tree and ingress to retire
        }
        startupBeginAt_=GetTickCount64();runtimeReadyAt_=firstWebsiteAt_=0;
        if(!ingress_){status="Audio ingress unavailable";return false;}
        const auto root=resolvedRuntimeRoot();
        if(!browserRuntimeFilesPresent(root)){
            status="BrowserRuntime files missing or incomplete. Mixer audio remains available.";
            return false;
        }
        const auto exe=root.getChildFile("ArSonBrowser.exe");
        const auto id=juce::Uuid().toDashedString();
        const juce::String pcmName="Local\\ArSonMix.PCM."+id,uiName="Local\\ArSonMix.View."+id;
        if(!pcm_.create(pcmName.toWideCharPointer())||!ui_.create(uiName.toWideCharPointer())){
            status="Unable to create browser session";stop();return false;
        }
        // Optional diagnostic mapping. Failure must not block browser or audio startup.
        (void)blockedRequests_.create(uiName.toWideCharPointer());
        blockedCache_={};blockedCacheHost_.clear();
        resize(desiredWidth_,desiredHeight_,desiredScale_,desiredVisible_);
        if(profile_.getFullPathName().isNotEmpty()&&profile_.createDirectory().failed()){
            status="Unable to open browser profile";stop();return false;
        }
        auto command=exe.getFullPathName().quoted()+" --armix-pcm-map="+pcmName.quoted()+
            " --armix-ui-map="+uiName.quoted()+" --armix-parent-pid="+juce::String(GetCurrentProcessId())+" --force-dark-mode";
        if(profile_.getFullPathName().isNotEmpty())command+=" --armix-profile="+profile_.getFullPathName().quoted();
        earlyLaunchRequested_=adFilterRequested_;earlyPolicyDirty_=false;
        if(adFilterRequested_)command+=" --armix-block-ads";
        std::wstring writable(command.toWideCharPointer());
        PROCESS_INFORMATION pi{};
        if(!job_.launch(exe.getFullPathName().toWideCharPointer(),writable.data(),
                        exe.getParentDirectory().getFullPathName().toWideCharPointer(),pi)){
            status="Browser isolation could not start - retry";stop();return false;
        }
        CloseHandle(pi.hThread);process_=pi.hProcess;
        ++generation_;mediaReceipt_.contextChanged();recovery_.begin();startedAt_=GetTickCount64();startTimer(100);
        if(!ingress_->attach(pcmName.toWideCharPointer(),process_)){
            status="Unable to attach browser audio";stop();return false;
        }
        attached_=true;status="Starting Browser";
        if(pendingUrl_.isNotEmpty()){
            auto url=std::move(pendingUrl_);pendingUrl_.clear();
            send(Action::navigate,0,0,0,0,0,url);
        }
        return true;
#else
        status="Browser runtime is available in Windows FIELD only";return false;
#endif
    }
    bool running()const noexcept{
#if defined(_WIN32)
        return process_&&!stopping_&&WaitForSingleObject(process_,0)==WAIT_TIMEOUT;
#else
        return false;
#endif
    }
    // Readback is derived from the actual session owner, never from view visibility.
    bool hasRuntime()const noexcept{
#if defined(_WIN32)
        return process_!=nullptr;
#else
        return false;
#endif
    }
    bool closing()const noexcept{return hasRuntime()&&!running();}
    bool reopenPending()const noexcept{
#if defined(_WIN32)
        return restart_;
#else
        return false;
#endif
    }
    void closeByUser(){
        status="Closing Browser";
#if defined(_WIN32)
        recovery_.reset();lastConfirmedUrl_.clear();
#endif
        stop(); // cancels queued restart and navigation, disconnects Browser PCM immediately
        if(!hasRuntime())status="Browser closed";
    }
    void stop()noexcept{
#if defined(_WIN32)
        restart_=false;automaticRestart_=false;pendingUrl_.clear();pendingMediaPause_=false;mediaPending_=false;mediaFeedback_.clear();mediaReceipt_.contextChanged();
        if(process_&&!stopping_){
            stopping_=true;stopAt_=GetTickCount64();
            if(auto* m=ui_.get())Mail::store(m->closing,1);
            startTimer(100);
        }
        detachAudio();
        if(!process_)releaseProcess();
#endif
    }
    std::uint64_t generation()const noexcept{return generation_;}
    int zoomPercent()const noexcept{
#if defined(_WIN32)
        if(auto* m=ui_.get();m&&running()&&Mail::load(m->ready))
            return int(Mail::load(m->zoomPercent));
#endif
        return 0;
    }
    void resize(int w,int h,float scale,bool show)noexcept{
#if defined(_WIN32)
        desiredWidth_=std::max(1,w);desiredHeight_=std::max(1,h);desiredScale_=scale;desiredVisible_=show;
        if(auto* m=ui_.get()){
            m->resize(w,h,int(std::lround(scale*1000.f)));
            const LONG64 visible=show?1:0;
            if(Mail::load(m->visible)!=visible)Mail::store(m->visible,visible);
        }
#else
        juce::ignoreUnused(w,h,scale,show);
#endif
    }
    // Frames/commands are UI-only. A missed busy frame is retried on the
    // next UI tick; no producer or realtime callback is blocked.
    bool frame(juce::Image& image,std::int64_t& serial,juce::String& url){
#if defined(_WIN32)
        auto* m=ui_.get();
        if(!m||!running()||!Mail::load(m->ready)||!Mail::load(m->heartbeat)||
           Mail::load(m->frameSerial)==serial||!m->tryFrame())return false;
        struct Guard{Mail& m;~Guard(){m.releaseFrame();}} guard{*m};
        const auto next=Mail::load(m->frameSerial);
        const int w=m->frameWidth,h=m->frameHeight;
        if(next==serial||w<1||h<1||w>Mail::maxWidth||h>Mail::maxHeight)return false;
        url=juce::String::fromUTF8(m->url,int(strnlen(m->url,Mail::textSize)));
        const bool website=(lastConfirmedUrl_.isNotEmpty()&&url==lastConfirmedUrl_)||
            armix::browser::isHttpAddress(url.toStdString());
        // Accept an actual drawable HTTP frame, not READY or a blank OSR paint.
        if(!firstWebsiteAt_&&(!website||!armix::browser::hasVisibleWebsiteContent(m->pixels,w,h))){
            serial=next;return false;
        }
        if(image.getWidth()!=w||image.getHeight()!=h){
            try{
                juce::Image nextImage(juce::Image::ARGB,w,h,true);
                if(!nextImage.isValid()){status="Browser viewport memory unavailable";return false;}
                image=std::move(nextImage);
            }catch(const std::bad_alloc&){status="Browser viewport memory unavailable";return false;}
        }
        juce::Image::BitmapData dest(image,juce::Image::BitmapData::writeOnly);
        for(int y=0;y<h;++y)std::memcpy(dest.getLinePointer(y),m->pixels+std::size_t(y)*w,std::size_t(w)*4);
        serial=next;
        if(Mail::load(m->ready)&&Mail::load(m->heartbeat)){
            const auto observedAt=GetTickCount64();
            if(!runtimeReadyAt_)runtimeReadyAt_=observedAt;
            if(website){
                if(!firstWebsiteAt_)firstWebsiteAt_=observedAt;
                recovery_.observedFrame(observedAt);
                if(url!=lastConfirmedUrl_&&url.getNumBytesAsUTF8()<Mail::textSize){lastConfirmedUrl_=url;mediaReceipt_.contextChanged();}
                if(status!="Browser ready")status="Browser ready";
            }
        }
        return true;
#else
        juce::ignoreUnused(image,serial,url);return false;
#endif
    }
    enum class Action {navigate,back,forward,reload,mouseMove,mouseDown,mouseUp,mouseLeave,wheel,key,focus,zoom};
#if defined(_WIN32)
    bool hasNativeKeyProtocol()noexcept{
        auto* m=ui_.get();
        return m&&!stopping_&&(Mail::load(m->ready)&Mail::nativeKeyProtocol)!=0;
    }
#endif
    bool send(Action action,int a=0,int b=0,int c=0,int d=0,int mods=0,const juce::String& value={}){
#if defined(_WIN32)
        // Deliberate Refresh applies browser-generation policy changes; mixer remains running.
        if(action==Action::reload&&earlyScriptletPending()){
            const auto url=lastConfirmedUrl_;
            stop();restart_=true;automaticRestart_=false;pendingUrl_=url;
            status="Applying Shields and reloading Browser";return true;
        }
        if(restart_&&!running()&&action==Action::navigate){
            if(value.getNumBytesAsUTF8()>=Mail::textSize){status="Address too long";return false;}
            pendingUrl_=value;return true;
        }
        if(auto* m=ui_.get();m&&running()){
            Mail::Event e{};e.op=static_cast<Mail::Op>(action);e.a=a;e.b=b;e.c=c;e.d=d;e.modifiers=mods;
            if(value.getNumBytesAsUTF8()>=Mail::textSize){status="Address too long";return false;}
            if(value.isNotEmpty())std::memcpy(e.text,value.toRawUTF8(),value.getNumBytesAsUTF8());
            if(m->push(e)){
                if(action==Action::navigate||action==Action::back||action==Action::forward||action==Action::reload)mediaReceipt_.contextChanged();
                return true;
            }
            if(action!=Action::mouseMove)status="Browser input busy; retry";
            return false;
        }
#else
        juce::ignoreUnused(action,a,b,c,d,mods,value);
#endif
        return false;
    }
    enum class CookiePolicy { unavailable,checking,normal,blocked,lockedNormal,lockedBlocked };
    CookiePolicy cookiePolicy(){
#if defined(_WIN32)
        auto* m=ui_.get();
        if(!m||!running())return CookiePolicy::unavailable;
        const auto ack=Mail::load(m->cookiePolicyAck);
        if(!ack)return CookiePolicy::unavailable;
        if(cookiePolicyGeneration_!=generation_){
            if(!sendCookiePolicy(0))return CookiePolicy::unavailable;
            return CookiePolicy::checking;
        }
        if((ack>>8)!=cookiePolicyToken_)
            return juce::Time::getMillisecondCounter()-cookiePolicyRequestedAt_<2000u?
                CookiePolicy::checking:CookiePolicy::unavailable;
        switch(static_cast<Mail::CookiePolicy>(ack&255)){
            case Mail::CookiePolicy::normal:return CookiePolicy::normal;
            case Mail::CookiePolicy::blocked:return CookiePolicy::blocked;
            case Mail::CookiePolicy::lockedNormal:return CookiePolicy::lockedNormal;
            case Mail::CookiePolicy::lockedBlocked:return CookiePolicy::lockedBlocked;
            default:return CookiePolicy::unavailable;
        }
#else
        return CookiePolicy::unavailable;
#endif
    }
    bool toggleCookiePolicy(bool block){
#if defined(_WIN32)
        if(cookiePolicy()!=(block?CookiePolicy::normal:CookiePolicy::blocked))return false;
        return sendCookiePolicy(block?1:2);
#else
        juce::ignoreUnused(block);return false;
#endif
    }
    void refreshCookiePolicy(){cookiePolicyGeneration_=0;}
#if defined(_WIN32)
    bool sendCookiePolicy(int intent){
        auto* m=ui_.get();
        if(!m||!running()||!Mail::load(m->cookiePolicyAck))return false;
        const int token=cookiePolicyToken_==0x7fffffff?1:cookiePolicyToken_+1;
        Mail::Event e{};e.op=Mail::Op::cookiePolicy;e.a=token;e.b=intent;
        if(!m->push(e))return false;
        cookiePolicyToken_=token;cookiePolicyGeneration_=generation_;
        cookiePolicyRequestedAt_=juce::Time::getMillisecondCounter();return true;
    }
#endif
    enum class PhishingPolicy { unavailable,checking,enabled,disabled };
    PhishingPolicy phishingPolicy(){
#if defined(_WIN32)
        auto* m=ui_.get();
        if(!m||!running())return PhishingPolicy::unavailable;
        const auto ack=Mail::load(m->phishingPolicyAck);
        if(!ack)return PhishingPolicy::unavailable;
        if(phishingPolicyGeneration_!=generation_){
            if(!sendPhishingPolicy(0))return PhishingPolicy::unavailable;
            return PhishingPolicy::checking;
        }
        if((ack>>8)!=phishingPolicyToken_)return juce::Time::getMillisecondCounter()-phishingPolicyRequestedAt_<2000u?
            PhishingPolicy::checking:PhishingPolicy::unavailable;
        switch(static_cast<Mail::PhishingPolicy>(ack&255)){
            case Mail::PhishingPolicy::enabled:return PhishingPolicy::enabled;
            case Mail::PhishingPolicy::disabled:return PhishingPolicy::disabled;
            default:return PhishingPolicy::unavailable;
        }
#else
        return PhishingPolicy::unavailable;
#endif
    }
    bool togglePhishingPolicy(bool enable){
#if defined(_WIN32)
        if(phishingPolicy()!=(enable?PhishingPolicy::disabled:PhishingPolicy::enabled))return false;
        return sendPhishingPolicy(enable?1:2);
#else
        juce::ignoreUnused(enable);return false;
#endif
    }
    void refreshPhishingPolicy(){phishingPolicyGeneration_=0;}
#if defined(_WIN32)
    bool sendPhishingPolicy(int intent){
        auto* m=ui_.get();
        if(!m||!running()||!Mail::load(m->phishingPolicyAck))return false;
        const int token=phishingPolicyToken_==0x7fffffff?1:phishingPolicyToken_+1;
        Mail::Event e{};e.op=Mail::Op::phishingPolicy;e.a=token;e.b=intent;
        if(!m->push(e))return false;
        phishingPolicyToken_=token;phishingPolicyGeneration_=generation_;
        phishingPolicyRequestedAt_=juce::Time::getMillisecondCounter();return true;
    }
#endif
    enum class ScriptPolicy { unavailable,checking,allowed,blocked };
    ScriptPolicy scriptPolicy(const juce::String& url){
#if defined(_WIN32)
        auto* m=ui_.get();
        if(!m||!running()||url.isEmpty()||url!=lastConfirmedUrl_||
           !(url.startsWith("https://")||url.startsWith("http://"))||
           url.getNumBytesAsUTF8()>=Mail::textSize)return ScriptPolicy::unavailable;
        const auto ack=Mail::load(m->scriptPolicyAck);
        if(!ack)return ScriptPolicy::unavailable;
        if(scriptPolicyGeneration_!=generation_||scriptPolicyUrl_!=url){
            if(!sendScriptPolicy(url,0))return ScriptPolicy::unavailable;
            return ScriptPolicy::checking;
        }
        if((ack>>8)!=scriptPolicyToken_)
            return juce::Time::getMillisecondCounter()-scriptPolicyRequestedAt_<2000u?
                ScriptPolicy::checking:ScriptPolicy::unavailable;
        switch(static_cast<Mail::ScriptPolicy>(ack&255)){
            case Mail::ScriptPolicy::allowed:return ScriptPolicy::allowed;
            case Mail::ScriptPolicy::blocked:return ScriptPolicy::blocked;
            default:return ScriptPolicy::unavailable;
        }
#else
        juce::ignoreUnused(url);
        return ScriptPolicy::unavailable;
#endif
    }
    bool toggleScriptPolicy(const juce::String& url,bool block){
#if defined(_WIN32)
        const auto actual=scriptPolicy(url);
        if(actual!=(block?ScriptPolicy::allowed:ScriptPolicy::blocked))return false;
        return sendScriptPolicy(url,block?1:2);
#else
        juce::ignoreUnused(url,block);return false;
#endif
    }
    void refreshScriptPolicy(){scriptPolicyUrl_.clear();}
#if defined(_WIN32)
    bool sendScriptPolicy(const juce::String& url,int intent){
        auto* m=ui_.get();
        if(!m||!running()||!Mail::load(m->scriptPolicyAck)||url!=lastConfirmedUrl_||
           url.isEmpty()||url.getNumBytesAsUTF8()>=Mail::textSize)return false;
        const int token=scriptPolicyToken_==0x7fffffff?1:scriptPolicyToken_+1;
        Mail::Event e{};e.op=Mail::Op::scriptPolicy;e.a=token;e.b=intent;
        std::memcpy(e.text,url.toRawUTF8(),url.getNumBytesAsUTF8());
        if(!m->push(e))return false;
        scriptPolicyToken_=token;scriptPolicyUrl_=url;scriptPolicyGeneration_=generation_;
        scriptPolicyRequestedAt_=juce::Time::getMillisecondCounter();return true;
    }
#endif
    enum class SiteMaster { unavailable,checking,inheritedOff,inheritedOn,explicitOff,explicitOn,failed };
    bool siteMasterSupported()const noexcept{
#if defined(_WIN32)
        return ui_.get()&&Mail::load(ui_.get()->siteMasterAck)!=0;
#else
        return false;
#endif
    }
    SiteMaster siteMasterPolicy(const juce::String& url){
#if defined(_WIN32)
        auto* m=ui_.get();
        if(!m||!running()||!siteMasterSupported()||url.isEmpty()||url!=lastConfirmedUrl_||
           !(url.startsWith("https://")||url.startsWith("http://"))||url.getNumBytesAsUTF8()>=Mail::textSize)
            return SiteMaster::unavailable;
        const auto now=juce::Time::getMillisecondCounter();
        const auto ack=Mail::load(m->siteMasterAck);
        const bool fresh=siteMasterGeneration_==generation_&&siteMasterUrl_==url&&(ack>>8)==siteMasterToken_;
        if(!fresh){
            if(siteMasterGeneration_!=generation_||siteMasterUrl_!=url||now-siteMasterRequestedAt_>=2000u){
                const int token=siteMasterToken_==0x7fffffff?1:siteMasterToken_+1;
                Mail::Event e{};e.op=Mail::Op::siteMasterPolicy;e.a=token;
                std::memcpy(e.text,url.toRawUTF8(),url.getNumBytesAsUTF8());
                if(!m->push(e))return SiteMaster::unavailable;
                siteMasterToken_=token;siteMasterGeneration_=generation_;siteMasterUrl_=url;siteMasterRequestedAt_=now;
            }
            return SiteMaster::checking;
        }
        switch(static_cast<Mail::SiteMaster>(ack&255)){
            case Mail::SiteMaster::inheritedOff:return SiteMaster::inheritedOff;
            case Mail::SiteMaster::inheritedOn:return SiteMaster::inheritedOn;
            case Mail::SiteMaster::explicitOff:return SiteMaster::explicitOff;
            case Mail::SiteMaster::explicitOn:return SiteMaster::explicitOn;
            case Mail::SiteMaster::failed:return SiteMaster::failed;
            case Mail::SiteMaster::pending:
            case Mail::SiteMaster::rejected:
                if(now-siteMasterRequestedAt_>=250u)siteMasterUrl_.clear();return SiteMaster::checking;
            default:return SiteMaster::unavailable;
        }
#else
        juce::ignoreUnused(url);return SiteMaster::unavailable;
#endif
    }
    void markSiteMasterDirty() noexcept { earlyPolicyDirty_=true; }
    using SitePolicy=armix::browser::ShieldsSiteExceptions;
    juce::String siteExceptionToken(const juce::String& paintedUrl){
#if defined(_WIN32)
        if(auto* m=ui_.get();m&&running()&&paintedUrl.isNotEmpty()&&paintedUrl==lastConfirmedUrl_&&
           profile_!=juce::File{}&&siteMasterSupported())
            return juce::String(juce::int64(generation_))+":"+paintedUrl;
#else
        juce::ignoreUnused(paintedUrl);
#endif
        return {};
    }
    bool loadSiteExceptions(SitePolicy& policy)const{
        if(profile_==juce::File{})return false;
        auto file=profile_.getChildFile(SitePolicy::fileName);
        if(!file.exists())file=profile_.getChildFile(SitePolicy::legacyFileName);
        if(!file.exists()){policy={};return true;}
        juce::FileInputStream input(file);
        if(!input.openedOk())return false;
        std::array<char,SitePolicy::maxText+1> bytes{};
        const auto n=input.read(bytes.data(),static_cast<int>(bytes.size()));
        return input.getStatus().wasOk()&&n>=0&&input.isExhausted()&&
            SitePolicy::parseChecked({bytes.data(),static_cast<std::size_t>(n)},policy);
    }
    bool storeSiteExceptions(const SitePolicy& policy)const{
        if(profile_==juce::File{}||!profile_.isDirectory())return false;
        const auto target=profile_.getChildFile(SitePolicy::fileName);
        juce::TemporaryFile pending(target);
        const auto text=policy.serialize();
        {
            juce::FileOutputStream stream(pending.getFile());
            if(!stream.openedOk()||!stream.write(text.bytes.data(),text.size))return false;
            stream.flush();
            if(stream.getStatus().failed())return false;
        }
        if(!pending.getFile().replaceFileIn(target))return false;
        SitePolicy confirmed;
        if(!loadSiteExceptions(confirmed))return false;
        const auto confirmation=confirmed.serialize();
        return confirmation.view()==text.view();
    }
    enum class AdFilter { unsupported,off,starting,networkOnly,on,unavailable };
    AdFilter adFilter()noexcept{
#if defined(_WIN32)
        if(auto* m=ui_.get();m&&running()){
            const auto flags=Mail::load(m->ready);
            if(!(flags&Mail::adFilterProtocol))return AdFilter::unsupported;
            if(flags&Mail::adFilterFailed)return AdFilter::unavailable;
            if(flags&Mail::adFilterEnabled)
                return flags&Mail::adPageScriptRegistered?AdFilter::on:AdFilter::networkOnly;
            if(flags&Mail::adFilterPending)return AdFilter::starting;
            return AdFilter::off;
        }
#endif
        return AdFilter::unsupported;
    }
    juce::String adBlockedNetworkCount()noexcept{
#if defined(_WIN32)
        if(auto* m=ui_.get();m&&running()){
            const auto flags=Mail::load(m->ready);
            if(flags&Mail::adNetworkReceiptProtocol){
                const auto count=int((flags&Mail::adNetworkCountMask)>>Mail::adNetworkCountShift);
                return juce::String(count)+(count==Mail::adNetworkCountMax?"+":"");
            }
        }
#endif
        return {};
    }
    struct BlockedRequestsSnapshot {
        bool available{},incomplete{};
        juce::String count;
        juce::StringArray urls;
    };
    BlockedRequestsSnapshot blockedRequestsForSite(const juce::String& host,const juce::String& paintedUrl){
#if defined(_WIN32)
        if(!running()||paintedUrl!=lastConfirmedUrl_||!armix::browser::BrowserBlockedRequests::validHost(host.toStdString()))return {};
        auto* diagnostic=blockedRequests_.get();
        if(!diagnostic||!diagnostic->available())return {};
        if(blockedCacheHost_!=host){blockedCacheHost_=host;blockedCache_={};}
        armix::browser::BrowserBlockedRequests::Site snapshot{};
        bool incomplete=false;
        if(diagnostic->read(host.toStdString(),snapshot,incomplete)){
            BlockedRequestsSnapshot next;
            next.available=true;next.incomplete=incomplete;
            next.count=juce::String(static_cast<juce::int64>(std::min<std::uint64_t>(snapshot.total,0x7fffffffffffffffULL)));
            const auto n=std::min<std::size_t>(snapshot.recent,snapshot.entries.size());
            for(std::size_t i=0;i<n;++i){
                const auto url=armix::browser::BrowserBlockedRequests::view(snapshot.entries[i].url);
                if(!url.empty())next.urls.add(juce::String::fromUTF8(url.data(),static_cast<int>(url.size())));
            }
            blockedCache_=std::move(next);
        }
        return blockedCache_;
#else
        juce::ignoreUnused(host,paintedUrl);return {};
#endif
    }
    enum class AdPageReceipt { unverified, running, descriptorsFiltered };
    bool canProbeAdPage(const juce::String& url)noexcept{
#if defined(_WIN32)
        if(auto* m=ui_.get();m&&running()&&url==lastConfirmedUrl_&&
           url.startsWith("https://www.youtube.com/")&&url.getNumBytesAsUTF8()<Mail::textSize){
            const auto flags=Mail::load(m->ready);
            return (flags&Mail::adPageReceiptProtocol)&&(flags&Mail::adPageScriptRegistered);
        }
#else
        juce::ignoreUnused(url);
#endif
        return false;
    }
    bool probeAdPage(const juce::String& url){
#if defined(_WIN32)
        if(canProbeAdPage(url)){
            Mail::Event event{};event.op=Mail::Op::probeAdPage;
            std::memcpy(event.text,url.toRawUTF8(),url.getNumBytesAsUTF8());
            if(auto* m=ui_.get();m&&m->push(event)){adProbeUrl_=url;return true;}
        }
#else
        juce::ignoreUnused(url);
#endif
        return false;
    }
    AdPageReceipt adPageReceipt(const juce::String& url)noexcept{
#if defined(_WIN32)
        if(url==adProbeUrl_&&canProbeAdPage(url)){
            const auto flags=Mail::load(ui_.get()->ready);
            if(flags&Mail::adPageExecuted)return flags&Mail::adPageDescriptorsRemoved?
                AdPageReceipt::descriptorsFiltered:AdPageReceipt::running;
        }
#else
        juce::ignoreUnused(url);
#endif
        return AdPageReceipt::unverified;
    }
    juce::String shieldsStatus(){
        using Filter=AdFilter;
        const auto state=adFilter();
        switch(state){
            case Filter::unsupported: return running()?"Anti-iklan tidak tersedia":juce::String{};
            case Filter::off: return "Anti-iklan mati";
            case Filter::starting: return "Anti-iklan mulai";
            case Filter::unavailable: return "Anti-iklan gagal aktif";
            case Filter::on:
            case Filter::networkOnly: break;
        }
        const bool networkOnly=state==Filter::networkOnly;
        auto text=juce::String(networkOnly?"Anti-iklan: jaringan saja":"Anti-iklan aktif");
#if defined(_WIN32)
        if(auto* m=ui_.get()){
            const auto flags=Mail::load(m->ready);
            if(flags&Mail::adNetworkReceiptProtocol){
                const auto count=int((flags&Mail::adNetworkCountMask)>>Mail::adNetworkCountShift);
                if(count>0)text+=" "+juce::String::charToString(0x00b7)+" "+juce::String(count)+(count==Mail::adNetworkCountMax?"+":"")+" diblokir (jaringan)";
            }
        }
#endif
        return text;
    }
    void restoreAdFilterPreference(bool requested) noexcept {adFilterRequested_=requested;}
    bool adFilterPreference()const noexcept{return adFilterRequested_;}
    enum class EarlyScriptlet { unavailable,launchOff,waiting,noRules,executed,failed };
    EarlyScriptlet earlyScriptletStatus() noexcept{
#if defined(_WIN32)
        if(auto* m=ui_.get();m&&running())switch(static_cast<Mail::EarlyScriptlet>(Mail::load(m->earlyScriptletAck))){
            case Mail::EarlyScriptlet::launchOff:return EarlyScriptlet::launchOff;
            case Mail::EarlyScriptlet::waiting:return EarlyScriptlet::waiting;
            case Mail::EarlyScriptlet::noRules:return EarlyScriptlet::noRules;
            case Mail::EarlyScriptlet::executed:return EarlyScriptlet::executed;
            case Mail::EarlyScriptlet::failed:return EarlyScriptlet::failed;
            default:break;
        }
#endif
        return EarlyScriptlet::unavailable;
    }
    bool earlyScriptletPending() noexcept{return earlyScriptletStatus()!=EarlyScriptlet::unavailable&&(earlyPolicyDirty_||earlyLaunchRequested_!=adFilterRequested_);}
    bool toggleAdFilter(){return setAdFilter(!adFilterRequested_);}
    bool setAdFilter(bool enabled){
#if defined(_WIN32)
        const auto state=adFilter();
        if(state!=AdFilter::unsupported){
            Mail::Event event{};event.op=Mail::Op::setAdFilter;event.a=enabled?1:0;
            if(auto* m=ui_.get();m&&m->push(event)){
                if(adFilterRequested_!=(event.a!=0)&&earlyScriptletStatus()!=EarlyScriptlet::unavailable)earlyPolicyDirty_=true;
                adFilterRequested_=event.a!=0;siteMasterUrl_.clear();
                return true; // remember accepted user intent, not a filter-ready receipt
            }
            status="Browser input busy; retry";
        }
#else
        juce::ignoreUnused(enabled);
#endif
        return false;
    }
    juce::String status{"Browser idle"};
private:
    void timerCallback()override{
#if defined(_WIN32)
        flushMediaPause();
        if(!process_){stopTimer();return;}
        const auto now=GetTickCount64();
        pollMediaFeedback(juce::Time::getMillisecondCounter());
        if(WaitForSingleObject(process_,0)==WAIT_OBJECT_0){
            if(!stopping_)recoverOrStop(now,rendererFailureReason("Browser closed - reopen to retry"));
            detachAudio();
            if(!job_.empty()){
                if(!terminationRequested_)terminationRequested_=job_.terminate();
                return;
            }
            if(ingress_&&!ingress_->tryReap())return;
            const bool reopen=restart_&&(!automaticRestart_||desiredVisible_),userClose=status=="Closing Browser";
            if(automaticRestart_&&!reopen){pendingUrl_.clear();status="Browser closed";}
            releaseProcess();
            if(reopen){start();return;}
            if(userClose)status="Browser closed";
            return;
        }
        if(stopping_){
            if(now-stopAt_>=5000&&!terminationRequested_){
                terminationRequested_=job_.terminate(); // isolated browser tree only
            }
        }else if(auto* m=ui_.get()){
            const auto heartbeat=static_cast<ULONGLONG>(Mail::load(m->heartbeat));
            const auto ready=Mail::load(m->ready);
            if(!runtimeReadyAt_&&ready&&heartbeat)runtimeReadyAt_=now;
            if(Mail::rendererFailed(Mail::load(m->startupStage)))
                recoverOrStop(now,rendererFailureReason("Browser stopped - reopen to retry"));
            else if(now-startedAt_>=25000&&(!ready||!heartbeat))
                recoverOrStop(now,"Browser engine did not respond - reopen to retry");
            else if(now-startedAt_>=25000&&desiredVisible_&&!firstWebsiteAt_)
                recoverOrStop(now,"Browser engine ready but no frame - reopen to retry");
            else if(armix::browser::browserHeartbeatExpired(now,heartbeat))
                recoverOrStop(now,"Browser unresponsive - reopen to retry",true);
        }
#endif
    }
    std::uint64_t generation_{};
    armix::browser::MediaTransportReceipt mediaReceipt_;
    armix::browser::BrowserEngineIngress* ingress_=nullptr;
    juce::File profile_,runtimeRoot_;
    juce::String adProbeUrl_,scriptPolicyUrl_,siteMasterUrl_;
    std::uint64_t scriptPolicyGeneration_{},cookiePolicyGeneration_{},phishingPolicyGeneration_{},siteMasterGeneration_{};
    int scriptPolicyToken_{},cookiePolicyToken_{},phishingPolicyToken_{},siteMasterToken_{};
    juce::uint32 scriptPolicyRequestedAt_{},cookiePolicyRequestedAt_{},phishingPolicyRequestedAt_{},siteMasterRequestedAt_{};
    bool adFilterRequested_{true}; // default on, preserve explicit choice across broker recovery
    bool earlyLaunchRequested_{true},earlyPolicyDirty_{}; // immutable early policy for one browser generation
#if defined(_WIN32)
    using Mail=armix::browser::BrowserViewportMailbox;
    armix::browser::BrowserViewportMapping ui_;
    armix::browser::BrowserBlockedRequestsMapping blockedRequests_;
    BlockedRequestsSnapshot blockedCache_;
    juce::String blockedCacheHost_;
    armix::browser::BrowserPcmMapping pcm_;
    HANDLE process_{};
    armix::browser::BrowserProcessJob job_;
    bool attached_{},stopping_{},restart_{},automaticRestart_{},terminationRequested_{},desiredVisible_{};
    bool pendingMediaPause_{};
    juce::uint32 mediaFeedbackAt_{};
    int mediaToken_{};
    bool mediaPending_{};
    juce::String mediaFeedback_;
    void showMediaFeedback(const juce::String& message,juce::uint32 now){
        mediaFeedback_=message;
        mediaFeedbackAt_=now;
        if(onMediaFeedback)onMediaFeedback(mediaFeedback_);
    }
    void pollMediaFeedback(juce::uint32 now){
        if(!mediaPending_){
            if(mediaFeedback_.isNotEmpty()&&now-mediaFeedbackAt_>=4200u)showMediaFeedback({},now);
            return;
        }
        const auto bits=ui_.get()?Mail::load(ui_.get()->ready):0;
        const auto token=(bits&Mail::mediaTokenMask)>>Mail::mediaTokenShift;
        const auto state=static_cast<Mail::MediaState>((bits&Mail::mediaStateMask)>>8);
        using Receipt=armix::browser::MediaTransportResult;
        const char* result=nullptr;auto receipt=Receipt::outcomeUnknown;
        if(token==mediaToken_){
            switch(state){
                case Mail::MediaState::playing:result="Browser playing";receipt=Receipt::playing;break;
                case Mail::MediaState::paused:result="Browser paused";receipt=Receipt::paused;break;
                case Mail::MediaState::unavailable:result="Use the page player";receipt=Receipt::unavailable;break;
                case Mail::MediaState::blocked:result="Page blocked Play/Pause";receipt=Receipt::blocked;break;
                default:break;
            }
        }
        if(!result&&(!running()||now-mediaFeedbackAt_>=6500u))result="No playback response";
        if(result){mediaPending_=false;mediaReceipt_.complete(receipt);showMediaFeedback(result,now);}
    }
    void flushMediaPause(){
        if(!pendingMediaPause_||!running())return;
        if(auto* m=ui_.get()){
            const auto ready=Mail::load(m->ready);
            if(!ready)return; // runtime can still be starting
            if(!(ready&Mail::pauseMediaProtocol)){pendingMediaPause_=false;return;}
            Mail::Event event{};
            event.op=Mail::Op::pauseMedia;
            if(m->push(event))pendingMediaPause_=false; // retry a busy queue on the next UI tick
        }
    }
    armix::browser::BrowserRecoveryBudget recovery_;
    int desiredWidth_=800,desiredHeight_=600;
    float desiredScale_=1.f;
    ULONGLONG startedAt_{},stopAt_{},startupBeginAt_{},runtimeReadyAt_{},firstWebsiteAt_{};
    juce::String pendingUrl_,lastConfirmedUrl_,lastFailureReport_;
    juce::File resolvedRuntimeRoot()const{
        return runtimeRoot_==juce::File{}
            ?juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile("BrowserRuntime")
            :runtimeRoot_;
    }
    const char* rendererFailureReason(const char* fallback)const noexcept{
        if(auto* m=ui_.get()){
            const auto stage=Mail::load(m->startupStage);
            if(stage==Mail::rendererUnresponsiveStage)return "Website stopped responding - reopen to retry";
            if(stage==Mail::rendererTerminatedStage)return "Website renderer closed - reopen to retry";
        }
        return fallback;
    }
    void recoverOrStop(ULONGLONG now,const char* reason,bool workerStuck=false){
        // Fault-time receipts only; no extra polling or blocking audio queries.
        lastFailureReport_="\nLast Browser failure: "+juce::String(reason)+
            "\nSession uptime: "+juce::String(juce::int64(now-startedAt_))+" ms; visible: "+(desiredVisible_?"yes":"no");
        std::uint64_t peak=0,limit=0;
        if(job_.memoryReceipt(peak,limit))lastFailureReport_+="\nBrowser commit peak / budget: "+
            juce::String(juce::int64(peak/(1024*1024)))+" / "+juce::String(juce::int64(limit/(1024*1024)))+" MiB";
        if(auto* pcm=pcm_.get()){
            using Pcm=armix::browser::BrowserPcmMailbox;
            lastFailureReport_+="\nBrowser PCM packets written / read: "+juce::String(juce::int64(Pcm::load(pcm->write)))+
                " / "+juce::String(juce::int64(Pcm::load(pcm->read)))+"; dropped frames: "+
                juce::String(juce::int64(Pcm::load(pcm->dropped)));
        }
        // Recheck only on a recovery transition, never on the PCM callback.
        const bool complete=browserRuntimeFilesPresent(resolvedRuntimeRoot());
        const bool reopen=complete&&recovery_.claim(now,desiredVisible_);
        stop(); // Browser PCM only; existing process and ingress retire asynchronously.
        if(workerStuck&&!terminationRequested_)terminationRequested_=job_.terminate();
        if(reopen){
            restart_=true;automaticRestart_=true;pendingUrl_=lastConfirmedUrl_;
            status="Recovering Browser";
        }else status=complete?juce::String(reason):
            juce::String("BrowserRuntime files missing or incomplete. Mixer audio remains available.");
    }
    void detachAudio()noexcept{if(attached_&&ingress_)ingress_->requestDetach();attached_=false;}
    void releaseProcess()noexcept{
        stopTimer();detachAudio();
        mediaPending_=false;adProbeUrl_.clear();
        if(process_)CloseHandle(process_);
        process_=nullptr;job_.close();ui_.close();pcm_.close();blockedRequests_.close();
        blockedCache_={};blockedCacheHost_.clear();
        stopping_=false;restart_=false;automaticRestart_=false;terminationRequested_=false;
    }
#endif
};

class BrowserViewport final:public juce::Component,private juce::Timer{
public:
    using Action=BrowserRuntimeSession::Action;
    explicit BrowserViewport(BrowserRuntimeSession& session):session_(session){
        setOpaque(true);setWantsKeyboardFocus(true);setTitle("Browser website viewport");
        retry_.setTitle("Retry Browser");
        retry_.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff25434c));
        retry_.setColour(juce::TextButton::textColourOffId,juce::Colour(0xffedf8fa));
        retry_.onClick=[this]{if(onRetry)onRetry();};
        addChildComponent(retry_);
    }
    ~BrowserViewport()override{
#if defined(_WIN32)
        detachKeyPeer();
#endif
        stopTimer();
    }
    std::function<void(const juce::String&)> onAddress;
    std::function<void()> onStatus,onAddressFocus,onInteraction,onRetry;
    void refreshSession(){serial_=0;generation_=session_.generation();image_=juce::Image{};pendingMove_.reset();landingFadeSince_.reset();pressedInPage_=false;updateStartupFace();repaint();sync();if(isShowing())startTimerHz(30);}
    void paint(juce::Graphics& g)override{
        const auto websiteAlpha=landingFadeSince_
            ?armix::browser::landingWebsiteOpacity(juce::Time::getMillisecondCounter()-*landingFadeSince_,motionEnabled_)
            :1.f;
        if(face_==Face::page&&websiteAlpha>=1.f){
            g.fillAll(juce::Colour(0xff111719));
            g.drawImage(image_,getLocalBounds().toFloat(),juce::RectanglePlacement::stretchToFit);
            return;
        }
        const bool loading=face_==Face::loading;
        // JUCE narrow strings are ASCII; construct display punctuation as Unicode codepoints.
        const auto ellipsis=juce::String::charToString(0x2026);
        auto landingStatus=juce::String("Opening website")+ellipsis;
        if(loading&&slowLoading_)landingStatus=juce::String("Taking longer than usual. Still waiting for the website")+ellipsis;
        else if(loading&&lastStatus_=="Preparing Browser")landingStatus=juce::String("Preparing Browser")+ellipsis;
        else if(loading&&lastStatus_=="Recovering Browser")landingStatus=juce::String("Reconnecting to the browser")+ellipsis;
        else if(face_==Face::failed)landingStatus=lastStatus_;
        else if(face_==Face::idle)landingStatus=juce::String("ArSonMix ")+juce::String::charToString(0x2022)+" Available offline";
        // The animated rail repaints just three rows, not the landing artwork.
        if(!loading||g.clipRegionIntersects(getLocalBounds().withTrimmedTop(3)))
            armix::browser::paintBrowserLanding(g,getLocalBounds(),landingStatus);
        if(face_==Face::page){
            g.setOpacity(websiteAlpha);
            g.drawImage(image_,getLocalBounds().toFloat(),juce::RectanglePlacement::stretchToFit);
            return;
        }
        if(loading&&g.clipRegionIntersects(startupRail())){
            const auto rail=startupRail().toFloat();
            g.setColour(juce::Colour(0xff23343c));
            g.fillRect(rail);
            const float span=juce::jmin(164.f,rail.getWidth()*.32f);
            const float t=float(loadAge()%1280u)/1280.f;
            const float x=(slowLoading_||!motionEnabled_)?rail.getX():
                rail.getX()+t*(rail.getWidth()+span)-span;
            const auto sweep=juce::Rectangle<float>{x,rail.getY(),span,rail.getHeight()}.getIntersection(rail);
            if(!sweep.isEmpty()){
                const auto edge=juce::Colour(slowLoading_?0xff8b612e:0xff225965);
                auto sheen=juce::ColourGradient(edge,x,0.f,edge,x+span,0.f,false);
                sheen.addColour(.65,juce::Colour(slowLoading_?0xffe7b571:0xff80f4ff));
                g.setGradientFill(sheen);
                g.fillRect(sweep);
            }
        }
    }
    void resized()override{
        layoutRetry();
        sync();
    }
    void visibilityChanged()override{
        sync();
        if(isShowing()){if(!isTimerRunning())startTimerHz(30);}
        else{pendingMove_.reset();if(isTimerRunning())stopTimer();}
    }
    void parentHierarchyChanged()override{
#if defined(_WIN32)
        if(hasKeyboardFocus(false))attachKeyPeer();else detachKeyPeer();
#endif
        visibilityChanged();
    }
    void focusGained(FocusChangeType)override{
#if defined(_WIN32)
        attachKeyPeer();
#endif
        session_.send(Action::focus,1);
    }
    void focusLost(FocusChangeType)override{
#if defined(_WIN32)
        detachKeyPeer();
#endif
        pendingMove_.reset();session_.send(Action::focus,0);
    }
    void mouseMove(const juce::MouseEvent& e)override{if(face_==Face::page)pendingMove_=Pointer{e.x,e.y,modifiers(e.mods)};}
    void mouseDrag(const juce::MouseEvent& e)override{mouseMove(e);}
    void mouseExit(const juce::MouseEvent& e)override{pendingMove_.reset();mouse(Action::mouseLeave,e);}
    void mouseDown(const juce::MouseEvent& e)override{
        if(face_!=Face::page)return;
        pressedInPage_=true;
        if(onInteraction)onInteraction();
        pendingMove_.reset();grabKeyboardFocus();button_=e.mods.isRightButtonDown()?2:e.mods.isMiddleButtonDown()?1:0;
        session_.send(Action::mouseDown,e.x,e.y,button_,e.getNumberOfClicks(),modifiers(e.mods));
    }
    void mouseUp(const juce::MouseEvent& e)override{pendingMove_.reset();if(!std::exchange(pressedInPage_,false))return;session_.send(Action::mouseUp,e.x,e.y,button_,e.getNumberOfClicks(),modifiers(e.mods));}
    void mouseWheelMove(const juce::MouseEvent& e,const juce::MouseWheelDetails& wheel)override{
        if(face_!=Face::page)return;
        pendingMove_.reset();session_.send(Action::wheel,e.x,e.y,int(std::lround(wheel.deltaX*360.f)),int(std::lround(wheel.deltaY*360.f)),modifiers(e.mods));
    }
    bool keyPressed(const juce::KeyPress& key)override{
        const auto m=key.getModifiers();const auto code=key.getKeyCode();
        if(m.isCtrlDown()&&(code=='L'||code=='l')){if(onAddressFocus)onAddressFocus();return true;}
        if(m.isCtrlDown()&&!m.isAltDown()){
            const auto ch=key.getTextCharacter();
            if(code=='0'){session_.send(Action::zoom,0);return true;}
            if(code=='-'||ch=='-'){session_.send(Action::zoom,-1);return true;}
            if(code=='+'||code=='='||ch=='+'){session_.send(Action::zoom,1);return true;}
        }
        if(m.isAltDown()&&code==juce::KeyPress::leftKey){session_.send(Action::back);return true;}
        if(m.isAltDown()&&code==juce::KeyPress::rightKey){session_.send(Action::forward);return true;}
#if defined(_WIN32)
        // An attached Windows peer owns all page input, even when a legacy
        // BrowserRuntime is installed. Never replay the synthesized JUCE event.
        if(keyPeer_&&GetFocus()==keyPeer_)return true;
        int vk=0;
        if(code==juce::KeyPress::returnKey)vk=VK_RETURN;
        else if(code==juce::KeyPress::escapeKey)vk=VK_ESCAPE;
        else if(code==juce::KeyPress::backspaceKey)vk=VK_BACK;
        else if(code==juce::KeyPress::deleteKey)vk=VK_DELETE;
        else if(code==juce::KeyPress::tabKey)vk=VK_TAB;
        else if(code==juce::KeyPress::leftKey)vk=VK_LEFT;
        else if(code==juce::KeyPress::rightKey)vk=VK_RIGHT;
        else if(code==juce::KeyPress::upKey)vk=VK_UP;
        else if(code==juce::KeyPress::downKey)vk=VK_DOWN;
        else if(code==juce::KeyPress::homeKey)vk=VK_HOME;
        else if(code==juce::KeyPress::endKey)vk=VK_END;
        else if(code==juce::KeyPress::pageUpKey)vk=VK_PRIOR;
        else if(code==juce::KeyPress::pageDownKey)vk=VK_NEXT;
        else if(code>0&&code<128){const SHORT scan=VkKeyScanW(static_cast<wchar_t>(code));vk=scan==-1?code:(scan&255);}
        else if(key.getTextCharacter())vk=VK_PACKET;
        if(!vk||face_!=Face::page)return false;
        if(onInteraction)onInteraction();
        return session_.send(Action::key,vk,int(key.getTextCharacter()),0,0,modifiers(m));
#else
        return false;
#endif
    }
private:
#if defined(_WIN32)
    using KeyMail=armix::browser::BrowserViewportMailbox;
    HWND keyPeer_{};
    unsigned consumedShortcut_{};
    UINT_PTR keySubclassId()const noexcept{return reinterpret_cast<UINT_PTR>(this);}
    void detachKeyPeer()noexcept{
        consumedShortcut_=0;
        if(auto hwnd=std::exchange(keyPeer_,nullptr))
            RemoveWindowSubclass(hwnd,&BrowserViewport::keyPeerMessage,keySubclassId());
    }
    void attachKeyPeer()noexcept{
        auto* peer=getPeer();
        auto hwnd=peer?static_cast<HWND>(peer->getNativeHandle()):nullptr;
        if(hwnd==keyPeer_)return;
        detachKeyPeer();
        if(hwnd&&SetWindowSubclass(hwnd,&BrowserViewport::keyPeerMessage,keySubclassId(),reinterpret_cast<DWORD_PTR>(this)))
            keyPeer_=hwnd;
    }
    static LRESULT CALLBACK keyPeerMessage(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data){
        auto& self=*reinterpret_cast<BrowserViewport*>(data);
        if(msg==WM_NCDESTROY){
            self.keyPeer_=nullptr;self.consumedShortcut_=0;
            RemoveWindowSubclass(hwnd,&BrowserViewport::keyPeerMessage,id);
        }else if((msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN||msg==WM_CHAR||msg==WM_SYSCHAR||
                  msg==WM_KEYUP||msg==WM_SYSKEYUP)&&self.hasKeyboardFocus(false)&&
                 GetFocus()==hwnd){
            self.forwardNativeKey(msg,w,l);
            return 0; // one owner: never also send the JUCE synthesized KeyPress
        }
        return DefSubclassProc(hwnd,msg,w,l);
    }
    void forwardNativeKey(UINT msg,WPARAM key,LPARAM flags){
        const bool down=msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN;
        const bool text=msg==WM_CHAR||msg==WM_SYSCHAR;
        const bool system=msg==WM_SYSKEYDOWN||msg==WM_SYSKEYUP||msg==WM_SYSCHAR;
        const auto held=[](int vk){return (GetKeyState(vk)&0x8000)!=0;};
        const bool ctrl=held(VK_CONTROL), alt=held(VK_MENU);
        if(!text&&!down&&key==consumedShortcut_){consumedShortcut_=0;return;}
        if(down){
            if(ctrl&&!alt&&key=='L'){
                consumedShortcut_=unsigned(key);if(onAddressFocus)onAddressFocus();return;
            }
            if(ctrl&&!alt&&(key=='0'||key==VK_NUMPAD0||key==VK_OEM_MINUS||key==VK_SUBTRACT||
                            key==VK_OEM_PLUS||key==VK_ADD)){
                consumedShortcut_=unsigned(key);
                session_.send(Action::zoom,key=='0'||key==VK_NUMPAD0?0:key==VK_OEM_MINUS||key==VK_SUBTRACT?-1:1);
                return;
            }
            if(alt&&!ctrl&&(key==VK_LEFT||key==VK_RIGHT)){
                consumedShortcut_=unsigned(key);session_.send(key==VK_LEFT?Action::back:Action::forward);return;
            }
            if(face_==Face::page&&onInteraction)onInteraction();
        }
        if(face_!=Face::page)return;
        // Windows already translated the key into WM_CHAR. Keep actual scan,
        // modifiers and UTF-16 so repeats, punctuation and shortcuts stay distinct.
        // Do not insert control bytes for native Ctrl chords.
        if(text&&(key==0||(ctrl&&(key<' '||key==0x7f))))return;
        int mods=(held(VK_SHIFT)?2:0)|(ctrl?4:0)|(alt?8:0);
        const bool altGr=ctrl&&alt&&held(VK_RMENU);
        if(text&&altGr)mods=(mods&~(4|8))|(1<<12); // CEF ALTGR
        if(!session_.hasNativeKeyProtocol()){
            // Legacy accepts a complete key transaction. Printable input is
            // emitted only from Windows' translated stream, never KEYDOWN too.
            if(text){
                if(key<' '||key>0xffff)return;
                const auto scan=VkKeyScanW(static_cast<wchar_t>(key));
                session_.send(Action::key,scan==-1?VK_PACKET:scan&255,int(key),0,0,mods);
            }else if(down&&key!=VK_PROCESSKEY&&key!=VK_PACKET&&
                     ((ctrl&&!altGr)||(!altGr&&MapVirtualKeyW(UINT(key),MAPVK_VK_TO_CHAR)<' '))){
                session_.send(Action::key,int(key),0,0,0,mods);
            }
            return;
        }
        const auto phase=text?KeyMail::KeyPhase::text:down?KeyMail::KeyPhase::down:KeyMail::KeyPhase::up;
        session_.send(Action::key,int(key),int(flags),int(phase),system?1:0,mods);
    }
#endif
    static int modifiers(const juce::ModifierKeys& m)noexcept{
        // cef_event_flags_t stable wire values, no CEF headers in mixer.
        return (m.isShiftDown()?2:0)|(m.isCtrlDown()?4:0)|(m.isAltDown()?8:0)|
            (m.isLeftButtonDown()?16:0)|(m.isMiddleButtonDown()?32:0)|(m.isRightButtonDown()?64:0);
    }
    void mouse(Action op,const juce::MouseEvent& e){session_.send(op,e.x,e.y,0,0,modifiers(e.mods));}
    void sync(){
        const auto* d=juce::Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds());
        session_.resize(getWidth(),getHeight(),d?float(d->scale):1.f,isShowing());
    }
    enum class Face { idle, loading, page, failed };
    void layoutRetry(){
        const auto area=getLocalBounds();
        retry_.setBounds(juce::jmax(0,area.getWidth()-92),juce::jmax(0,area.getHeight()-54),
                         juce::jmin(78,area.getWidth()),24);
    }
    juce::Rectangle<int> startupRail()const noexcept{return {0,0,getWidth(),3};}
    juce::uint32 loadAge()const noexcept{return juce::Time::getMillisecondCounter()-loadingSince_;}
    static bool systemAllowsMotion()noexcept{
#if defined(_WIN32)
        BOOL enabled=TRUE;
        if(SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0))return enabled!=FALSE;
#endif
        return true;
    }
    void updateStartupFace(){
        const bool active=session_.running();
        const auto& status=session_.status;
        const bool inactive=status=="Browser idle"||status=="Closing Browser"||status=="Browser closed";
        const auto next=active&&image_.isValid()&&session_.hasFirstWebsiteFrame()?Face::page:
            active||session_.reopenPending()||status=="Preparing Browser"?Face::loading:inactive?Face::idle:Face::failed;
        if(next==face_&&lastStatus_==status)return;
        const bool shouldRepaint=next!=face_||next!=Face::page;
        if(next==Face::loading&&face_!=Face::loading){
            loadingSince_=juce::Time::getMillisecondCounter();
            slowLoading_=false;
        }
        if(next!=Face::page){landingFadeSince_.reset();pressedInPage_=false;}
        else if(face_!=Face::page&&motionEnabled_)landingFadeSince_=juce::Time::getMillisecondCounter();
        face_=next;lastStatus_=status;
        layoutRetry();
        retry_.setVisible(face_==Face::failed);
        if(shouldRepaint)repaint();
    }
    void timerCallback()override{
        if(generation_!=session_.generation())refreshSession();
        if(++dpiTick_>=8){dpiTick_=0;sync();}
        if(pendingMove_){const auto p=*pendingMove_;pendingMove_.reset();session_.send(Action::mouseMove,p.x,p.y,0,0,p.mods);}
        juce::String url;
        if(session_.frame(image_,serial_,url)){if(onAddress)onAddress(url);repaint();}
        else if(!session_.running()&&image_.isValid()){image_=juce::Image{};repaint();}
        updateStartupFace();
        if(face_==Face::loading&&!slowLoading_){
            if(loadAge()>=6000u){
                slowLoading_=true;
                repaint();
            }else if(motionEnabled_)repaint(startupRail());
        }
        if(landingFadeSince_){
            if(juce::Time::getMillisecondCounter()-*landingFadeSince_>=armix::browser::landingDissolveMs)
                landingFadeSince_.reset();
            repaint();
        }
        if(onStatus)onStatus();
    }
    struct Pointer{int x,y,mods;};
    std::optional<Pointer> pendingMove_;
    BrowserRuntimeSession& session_;juce::Image image_;std::int64_t serial_{};int button_{},dpiTick_{};
    std::uint64_t generation_{};juce::String lastStatus_{"Browser idle"};
    Face face_=Face::idle;
    juce::uint32 loadingSince_{};
    std::optional<juce::uint32> landingFadeSince_;
    bool pressedInPage_{};
    const bool motionEnabled_=systemAllowsMotion();
    bool slowLoading_{};
    juce::TextButton retry_{"Retry"};
};

// Browser-only crystal keys. The face is a small vector optical stack,
// shared across dock/float. No blur, image allocation or SVG parse in paint.
// Glyph source: Lucide 0.468.0 (arrow-left, arrow-right, rotate-cw, house,
// minus, plus, ellipsis). See the retained ISC notice below.
// Mouse activation and keyboard navigation are separate feedback channels.
// Preserve the Button's focus, accessibility and click implementation.
class BrowserGlassButton final:public juce::TextButton{
public:
    using juce::TextButton::TextButton;
    bool showKeyboardFocus()const noexcept{return keyboardFocus_&&hasKeyboardFocus(false);}
    void focusGained(FocusChangeType cause)override{
        keyboardFocus_=cause!=focusChangedByMouseClick;
        juce::Button::focusGained(cause);
    }
    void focusLost(FocusChangeType cause)override{
        keyboardFocus_=false;
        juce::Button::focusLost(cause);
    }
    void mouseDown(const juce::MouseEvent& e)override{
        if(keyboardFocus_){keyboardFocus_=false;repaint();}
        juce::Button::mouseDown(e);
    }
    bool keyPressed(const juce::KeyPress& key)override{
        if(hasKeyboardFocus(false)&&!keyboardFocus_){keyboardFocus_=true;repaint();}
        return juce::Button::keyPressed(key);
    }
private:
    bool keyboardFocus_=false;
};

class BrowserChromeLook final:public BrowserChromeMenu{
    struct Palette{juce::uint32 top,bottom,rim,ink;};
    static constexpr Palette palette(bool enabled,bool selected,bool hover,bool down,bool focus)noexcept{
        if(!enabled)return {0xff363d42,0xff282d31,0xff465056,0xff87929a};
        if(down)return {0xff25343c,0xff40525c,0xff61727b,0xffe9f2f5};
        if(selected)return {0xff346878,0xff194651,0xff649ba6,0xffeef5f7};
        if(focus)return {0xff5b727e,0xff344b56,0xff8daebc,0xffeef5f7};
        if(hover)return {0xff334a56,0xff273b46,0xff678393,0xfff0faff};
        return {0xff23323a,0xff1b262d,0xff435762,0xffe9f5fa};
    }
    static bool opticalFocus(const juce::Button& b)noexcept{
        const auto* glass=dynamic_cast<const BrowserGlassButton*>(&b);
        return glass&&b.isEnabled()&&glass->showKeyboardFocus();
    }
    static int iconRole(const juce::Button& b){return int(b.getProperties().getWithDefault("armixBrowserIcon",0));}
    static juce::Rectangle<float> face(const juce::Button& b)noexcept{
        return {2.f,1.f,float(b.getWidth())-4.f,float(b.getHeight())-3.f};
    }
    // Exact original Lucide SVG geometry, cached once per LookAndFeel on the UI thread.
    // ISC License
    // Copyright (c) for portions of Lucide are held by Cole Bemis 2013-2022 as part of Feather (MIT).
    // All other copyright (c) for Lucide are held by Lucide Contributors 2022.
    // Permission to use, copy, modify, and/or distribute this software for any
    // purpose with or without fee is hereby granted, provided that the above
    // copyright notice and this permission notice appear in all copies.
    // THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
    // WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
    // MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
    // ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
    // WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
    // ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
    // OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
    static constexpr std::array<const char*,8> glyphs{
        R"SVG(<path d="m12 19-7-7 7-7"/><path d="M19 12H5"/>)SVG",
        R"SVG(<path d="M5 12h14"/><path d="m12 5 7 7-7 7"/>)SVG",
        R"SVG(<path d="M21 12a9 9 0 1 1-9-9c2.52 0 4.93 1 6.74 2.74L21 8"/><path d="M21 3v5h-5"/>)SVG",
        R"SVG(<rect x="2.5" y="5.5" width="19" height="13" rx="3.5" stroke="#ff969f" fill="#542b35"/><path d="M10 9l6 3-6 3z" fill="#fff1f2" stroke="none"/>)SVG",
        R"SVG(<path d="M5 12h14"/>)SVG",
        R"SVG(<path d="M5 12h14"/><path d="M12 5v14"/>)SVG",
        R"SVG(<circle cx="12" cy="12" r="1"/><circle cx="19" cy="12" r="1"/><circle cx="5" cy="12" r="1"/>)SVG",
        R"SVG(<path d="m18 6-12 12"/><path d="m6 6 12 12"/>)SVG"};
    std::array<std::unique_ptr<juce::Drawable>,8> artwork_{};
    std::unique_ptr<juce::Drawable> shieldOn_=BrowserShieldsChrome::createIcon(true),
        shieldOff_=BrowserShieldsChrome::createIcon(false);
public:
    BrowserChromeLook(){
        for(std::size_t i=0;i<glyphs.size();++i){
            const auto svg=juce::String(R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="#eef5f7" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">)SVG")
                +glyphs[i]+"</svg>";
            if(auto xml=juce::parseXML(svg))artwork_[i]=juce::Drawable::createFromSVG(*xml);
        }
    }
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool hover,bool down)override{
        const auto a=face(b);if(a.getWidth()<5.f||a.getHeight()<5.f)return;
        const bool focus=opticalFocus(b);
        const auto p=palette(b.isEnabled(),iconRole(b)!=9&&b.getToggleState(),hover,down,focus);
        constexpr float radius=5.f;
        // Planar ribbon glass: single shallow tonal gradient, no dome,
        // reflective cap, pill geometry or extraneous focus outline.
        g.setGradientFill(juce::ColourGradient(juce::Colour(p.top),0,a.getY(),
            juce::Colour(p.bottom),0,a.getBottom(),false));
        g.fillRoundedRectangle(a,radius);
        g.setColour(juce::Colour(p.rim));g.drawRoundedRectangle(a,radius,.8f);
    }
    void drawButtonText(juce::Graphics& g,juce::TextButton& b,bool hover,bool down)override{
        const bool focus=opticalFocus(b);
        const auto p=palette(b.isEnabled(),b.getToggleState(),hover,down,focus);
        const int role=iconRole(b);
        if(role==9){
            if(auto* icon=(b.getToggleState()?shieldOn_:shieldOff_).get()){
                const auto centre=b.getLocalBounds().toFloat().getCentre();
                const float size=b.getHeight()>=armix::browser::browserToolbarControlHeight?21.f:18.f;
                icon->draw(g,b.isEnabled()?1.f:.57f,juce::AffineTransform::scale(size/24.f)
                    .translated(centre.x-size*.5f,centre.y-size*.5f+(down?.8f:0.f)));
            }
            return;
        }
        if(role>0&&role<=int(artwork_.size())){
            const auto& icons=artwork_;
            if(auto* icon=icons[std::size_t(role-1)].get()){
                const auto c=b.getLocalBounds().toFloat().getCentre();
                const float size=b.getHeight()>=armix::browser::browserToolbarControlHeight?18.f:16.f;
                icon->draw(g,b.isEnabled()?1.f:.57f,
                    juce::AffineTransform::scale(size/24.f).translated(c.x-size*.5f,c.y-size*.5f-.25f+(down?.8f:0.f)));
            }
            return;
        }
        g.setColour(juce::Colour(p.ink));g.setFont(juce::FontOptions(
            b.getHeight()>=armix::browser::browserToolbarControlHeight?11.f:10.5f));
        g.drawFittedText(b.getButtonText(),b.getLocalBounds().reduced(3,0).translated(0,down?1:0),
            juce::Justification::centred,1,.85f);
    }
};

inline juce::String browserSetupGeneration(){
#if defined(_WIN32)
    // Inno writes beside the installed EXE; a portable in another folder
    // never inherits an unrelated Windows install's welcome state.
    const auto marker=juce::File::getSpecialLocation(juce::File::currentExecutableFile)
        .getSiblingFile("browser-welcome.ini");
    wchar_t stamp[64]{};
    const auto len=GetPrivateProfileStringW(L"Setup",L"Generation",L"",stamp,
        DWORD(std::size(stamp)),marker.getFullPathName().toWideCharPointer());
    if(len>0&&len<std::size(stamp)-1){
        const juce::String token(stamp);
        if(token.containsOnly("0123456789-"))return token;
    }
#endif
    return {};
}

class BrowserPanel final:public juce::Component {
public:
    BrowserPanel():viewport(session){
        setOpaque(true);
        for(auto* b:buttons()){
            b->setLookAndFeel(&look);addAndMakeVisible(*b);
        }
        addAndMakeVisible(address);addAndMakeVisible(viewport);addAndMakeVisible(status);
        address.setMultiLine(false);address.setReturnKeyStartsNewLine(false);address.setSelectAllWhenFocused(true);
        address.setFont(juce::FontOptions("Segoe UI",16.f,juce::Font::plain));
        address.setIndents(8,0);address.setJustification(juce::Justification::centredLeft);
        address.setInputRestrictions(2047);
        address.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff151c21));
        address.setColour(juce::TextEditor::textColourId,juce::Colour(0xffe9f2f5));
        address.setColour(juce::TextEditor::outlineColourId,juce::Colour(0xff61727b));
        address.setColour(juce::TextEditor::focusedOutlineColourId,juce::Colour(0xff61727b));
        address.setColour(juce::TextEditor::highlightColourId,juce::Colour(0xff346878));
        address.setTextToShowWhenEmpty("Search or enter address",juce::Colour(0xffa7b6be));
        const std::array<juce::TextButton*,7> glyphs{&back,&forward,&reload,&home,&zoomMinus,&zoomPlus,&more};
        for(std::size_t i=0;i<glyphs.size();++i)glyphs[i]->getProperties().set("armixBrowserIcon",int(i+1));
        closeButton.getProperties().set("armixBrowserIcon",8);
        shield.getProperties().set("armixBrowserIcon",9);
        shield.setTitle("Perlindungan Browser");
        shield.setTooltip("Lihat status filter iklan Browser");
        shield.onClick=[this]{showShields();};
        closeButton.setTitle("Hide Browser and mute its audio");
        closeButton.setTooltip("Hide Browser and mute its audio (keep page open)");
        closeButton.onClick=[this]{if(onQuietHide)onQuietHide();};
        zoomMinus.setTitle("Zoom out (Ctrl+-)");zoomPlus.setTitle("Zoom in (Ctrl++)");
        zoomReset.setTitle("Reset page zoom to 100% (Ctrl+0)");
        zoomMinus.setEnabled(false);zoomReset.setEnabled(false);zoomPlus.setEnabled(false);
        address.setTitle("Browser address or search");setAddress(savedAddress());
        address.onReturnKey=[this]{navigate(address.getText(),true);};
        address.onTextChange=[this]{completeDraft();};
        // Uncommitted inline completions must not masquerade as the loaded page.
        address.onFocusLost=[this]{if(!address.hasKeyboardFocus(false))setAddress(savedAddress());};
        address.onEscapeKey=[this]{
            if(address.getHighlightedRegion().getStart()==lastDraft_.length()&&
               !address.getHighlightedRegion().isEmpty()){
                address.setText(lastDraft_,false);address.setCaretPosition(lastDraft_.length());
            }else setAddress(savedAddress());
        };
        viewport.onAddress=[this](const auto& url){
            if(url==lastObservedUrl_||!validHistoryUrl(url))return;
            lastObservedUrl_=url;
            const bool changed=currentUrl!=url;
            if(changed){
                currentUrl=url;
                if(!address.hasKeyboardFocus(false))setAddress(url);
            }
            if(rememberAddress(url)||changed)if(onPreferences)onPreferences();
        };
        viewport.onAddressFocus=[this]{address.grabKeyboardFocus();address.selectAll();};
        viewport.onInteraction=[this]{showSavedPage(true);};
        viewport.onStatus=[this]{updateStatus();};
        viewport.onRetry=[this]{reloadPage();};
        back.onClick=[this]{send(Action::back);};forward.onClick=[this]{send(Action::forward);};
        reload.onClick=[this]{reloadPage();};home.onClick=[this]{openShortcut(armix::browser::youtubeWelcome);};
        zoomMinus.onClick=[this]{session.send(Action::zoom,-1);};
        zoomReset.onClick=[this]{session.send(Action::zoom,0);};
        zoomPlus.onClick=[this]{session.send(Action::zoom,1);};
        more.onClick=[this]{
            juce::PopupMenu m;m.setLookAndFeel(&look);
            const auto saved=bookmarks;
            const auto history=recent;
            const auto url=savedAddress();
            m.addItem(1,"Copy current address",url.isNotEmpty());
            m.addItem(2,"Reload");
            m.addItem(11,"Copy Browser startup timing",session.startupTiming().isNotEmpty());
            using Filter=BrowserRuntimeSession::AdFilter;
            const auto filter=session.adFilter();
            if(filter!=Filter::unsupported)
                m.addItem(10,filter==Filter::unavailable?"Global ad filter unavailable":"Block ads by default (global)",
                    filter!=Filter::unavailable,session.adFilterPreference());
            m.addSeparator();m.addItem(8,"Hide Browser (keep audio)");m.addItem(3,"Close Browser (stop audio)");
            m.addSeparator();m.addItem(4,saved.contains(url)?"Remove bookmark":"Save bookmark",url.isNotEmpty());
            m.addSeparator();m.addSectionHeader("Browser placement");
            m.addItem(5,"Dock left",true,!toolbarFloating_&&toolbarDock_==BrowserDock::left);
            m.addItem(6,"Dock right",true,!toolbarFloating_&&toolbarDock_==BrowserDock::right);
            m.addItem(7,toolbarFloating_?"Dock back":"Float");
            if(!saved.isEmpty()){m.addSeparator();for(int i=0;i<saved.size();++i)m.addItem(100+i,saved[i]);}
            if(!history.isEmpty()){
                m.addSeparator();m.addSectionHeader("Recent pages");
                for(int i=history.size();i-->0;)m.addItem(200+i,history[i]);
                m.addItem(9,"Clear recent pages");
            }
            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&more),
                [safe=juce::Component::SafePointer<BrowserPanel>(this),saved,history,url](int i){
                    if(!safe||!safe->isShowing())return; // ignore a popup callback after the view was hidden/closed
                    if(i==1)juce::SystemClipboard::copyTextToClipboard(url);
                    else if(i==2)safe->reloadPage();
                    else if(i==11)juce::SystemClipboard::copyTextToClipboard(safe->session.startupTiming());
                    else if(i==10){
                        if(safe->session.toggleAdFilter()&&safe->onFilterPreference)safe->onFilterPreference();
                    }
                    else if(i==3){if(safe->onClose)safe->onClose();}
                    else if(i==8){if(safe->onHide)safe->onHide();}
                    else if(i==4){if(safe->bookmarks.contains(url))safe->bookmarks.removeString(url);
                        else if(safe->bookmarks.size()<64)safe->bookmarks.add(url);
                        if(safe->onPreferences)safe->onPreferences();}
                    else if(i==5&&safe->onDock)safe->onDock(BrowserDock::left);
                    else if(i==6&&safe->onDock)safe->onDock(BrowserDock::right);
                    else if(i==7&&safe->onFloat)safe->onFloat();
                    else if(i==9){safe->recent.clear();if(safe->onPreferences)safe->onPreferences();}
                    else if(i>=200&&i-200<history.size())safe->navigate(history[i-200]);
                    else if(i>=100&&i-100<saved.size())safe->navigate(saved[i-100]);
                });
        };
        status.setFont(juce::FontOptions(10.f));status.setColour(juce::Label::textColourId,juce::Colour(0xffa6aaad));
        back.setTitle("Back");forward.setTitle("Forward");reload.setTitle("Reload");home.setTitle("8D-SonKu demo on YouTube");more.setTitle("Browser menu and bookmarks");
    }
    ~BrowserPanel()override{dismissShields();for(auto* b:buttons())b->setLookAndFeel(nullptr);}
    std::function<void(BrowserDock)> onDock;
    std::function<void()> onFloat,onPreferences,onFilterPreference,onHide,onQuietHide,onClose,onAudioStarted;
    void configure(armix::browser::BrowserEngineIngress& input,juce::File profile){session.configure(input,std::move(profile));}
    void syncPresentation(){if(!isShowing())dismissShields();viewport.visibilityChanged();}
    void ensureStarted(bool requestAudio=true){
        if(!session.running()&&!session.reopenPending()){
            audioIntentSent_=false;lastObservedUrl_.clear();
            const bool started=session.start();
            viewport.refreshSession();updateStatus();
            if(!started)return;
        }
        // Restoring a view is not an operator playback gesture. First actual
        // interaction uses the same existing MAIN/source coordinator once.
        if(requestAudio&&!audioIntentSent_){
            // Actual in-page interaction can re-arm the feed after Browser X.
            // Showing the existing view alone cannot re-arm or resume playback.
            session.setPresentationMuted(false);
            if(onAudioStarted){audioIntentSent_=true;onAudioStarted();}
        }
    }
    void showSavedPage(bool requestAudio){
        const bool alreadyActive=session.running()||session.reopenPending();
        ensureStarted(requestAudio);
        if(!alreadyActive)
            session.send(Action::navigate,0,0,0,0,0,savedAddress());
    }
    void openYouTube(){
        if(currentUrl.startsWithIgnoreCase("https://www.youtube.com/")||
           currentUrl.startsWithIgnoreCase("https://youtube.com/"))showSavedPage(true);
        else navigate(armix::browser::youtubeWelcome);
    }
    void openShortcut(const juce::String& url){
        if(currentUrl==url)showSavedPage(true);
        else navigate(url);
    }
    void restoreAddress(const juce::String& value){
        currentUrl=armix::browser::isHttpAddress(value.toStdString())&&value.getNumBytesAsUTF8()<2048
            ?juce::String::fromUTF8(armix::browser::resolveAddress(value.toStdString()).c_str())
            :juce::String(armix::browser::youtubeWelcome);
        setAddress(currentUrl);
    }
    juce::String savedAddress()const{return currentUrl.isNotEmpty()?currentUrl:juce::String(armix::browser::youtubeWelcome);}
    std::function<bool()> retryRuntimeSetup;
    void showLocalLanding(const juce::String& status){
        session.status=status;
        viewport.refreshSession();updateStatus();
    }
    void closeRuntime(){
        dismissShields();session.closeByUser();audioIntentSent_=false;lastObservedUrl_.clear();setAddress(savedAddress());
        viewport.refreshSession();updateStatus();
    }
    void setPresentation(bool floating,BrowserDock side){
        toolbarFloating_=floating;toolbarDock_=side;
    }
    void paint(juce::Graphics& g)override{
        // Actual approved mixer grain, shared decoder and chassis paint.
        // One continuous body under toolbar, viewport edge and footer.
        drawBrowserChassis(g,getLocalBounds());
        g.setColour(juce::Colour(0xff151719));
        g.drawHorizontalLine(armix::browser::browserToolbarHeight-1,0.f,float(getWidth()));
        g.drawHorizontalLine(getHeight()-mixerStatusBarHeight,0.f,float(getWidth()));
    }
    void resized()override{
        auto r=getLocalBounds();
        r.removeFromTop(armix::browser::browserToolbarHeight);
        const auto nav=armix::browser::browserToolbarGeometry(getWidth());
        const auto rect=[](armix::browser::Bounds b){return juce::Rectangle<int>{b.x,b.y,b.w,b.h};};
        const std::array<juce::TextButton*,4> navigation{&back,&forward,&reload,&home};
        for(std::size_t i=0;i<navigation.size();++i)navigation[i]->setBounds(rect(nav.navigation[i]));
        shield.setBounds(rect(nav.shields));more.setBounds(rect(nav.more));closeButton.setBounds(rect(nav.close));address.setBounds(rect(nav.address));
        auto foot=r.removeFromBottom(mixerStatusBarHeight).reduced(2,1);
        zoomPlus.setBounds(foot.removeFromRight(26));foot.removeFromRight(4);
        zoomReset.setBounds(foot.removeFromRight(46));foot.removeFromRight(4);
        zoomMinus.setBounds(foot.removeFromRight(26));foot.removeFromRight(6);
        status.setBounds(foot.withTrimmedLeft(8));
        viewport.setBounds(r.withTrimmedTop(3).withTrimmedBottom(4).reduced(4,0));
    }
    bool toggleMediaPlayback(){
        const bool sent=session.toggleMediaPlayback();
        updateStatus();
        return sent;
    }
    void mutePresentation(bool muted){
        session.setPresentationMuted(muted);
        if(muted){audioIntentSent_=false;session.pausePageMedia();}
    }
    static bool validHistoryUrl(const juce::String& url){
        return url.getNumBytesAsUTF8()<2048&&armix::browser::isHttpAddress(url.toStdString());
    }
    bool rememberAddress(const juce::String& url){
        if(!validHistoryUrl(url)||(!recent.isEmpty()&&recent[recent.size()-1]==url))return false;
        recent.removeString(url);
        if(recent.size()>=12)recent.remove(0);
        recent.add(url);return true;
    }
    BrowserRuntimeSession session;juce::StringArray bookmarks,recent;
private:
    using Action=BrowserRuntimeSession::Action;
    std::array<juce::TextButton*,10> buttons(){return {&back,&forward,&reload,&home,&shield,&more,&closeButton,&zoomMinus,&zoomReset,&zoomPlus};}
    BrowserShieldsPanel::State shieldsReadback(){
        using Filter=BrowserRuntimeSession::AdFilter;
        const auto filter=session.adFilter();
        BrowserShieldsPanel::State out;
        out.host=lastObservedUrl_.isNotEmpty()&&session.running()
            ?juce::URL(lastObservedUrl_).getDomain():juce::String{};
        if(out.host.isEmpty())out.host="Belum ada situs aktif";
        using Master=BrowserRuntimeSession::SiteMaster;
        out.siteSupported=session.siteMasterSupported();
        out.globalActive=session.adFilterPreference();out.canToggleGlobal=filter!=Filter::unsupported;
        const auto master=session.siteMasterPolicy(lastObservedUrl_);
        out.active=master==Master::inheritedOn||master==Master::explicitOn;
        out.canToggle=master==Master::inheritedOn||master==Master::explicitOn||master==Master::explicitOff||master==Master::inheritedOff;
        out.status=out.active?"Shields aktif untuk situs ini":out.canToggle?"Shields nonaktif untuk situs ini":
            master==Master::checking?"Memeriksa perlindungan situs":master==Master::failed?"Filter gagal aktif":"Perlindungan situs belum tersedia";
        out.button=out.active?"Matikan":"Aktifkan";
        const auto count=session.adBlockedNetworkCount();
        out.counter=count;
        out.count=count.isNotEmpty()?count+" permintaan diblokir (sesi Browser)":juce::String("Hitungan belum tersedia");
        const auto blocked=session.blockedRequestsForSite(out.host,lastObservedUrl_);
        if(blocked.available){
            out.blockedAvailable=true;out.blockedIncomplete=blocked.incomplete;out.blockedUrls=blocked.urls;
            out.counter=blocked.count;
            out.count=blocked.count+" permintaan situs diblokir (sesi)";
        }
        out.detail=out.active?"Filter iklan dan pelacak aktif untuk situs ini; hasil iklan video belum terverifikasi.":juce::String("Pengaturan cookie, phishing, pemblokiran skrip umum dan fingerprinting terpisah dari filter iklan.");
        out.canInspect=out.active&&session.canProbeAdPage(lastObservedUrl_);
        if(out.canInspect){
            using Receipt=BrowserRuntimeSession::AdPageReceipt;
            switch(session.adPageReceipt(lastObservedUrl_)){
                case Receipt::unverified: out.detail="Skrip terdaftar; belum terverifikasi di halaman ini.";break;
                case Receipt::running: out.detail="Skrip berjalan; belum mencatat data iklan yang disaring.";break;
                case Receipt::descriptorsFiltered: out.detail="Data iklan disaring. Ini bukan hitung iklan video.";break;
            }
        }
        using Early=BrowserRuntimeSession::EarlyScriptlet;
        out.earlyPending=session.earlyScriptletPending();
        if(auto state=session.earlyScriptletStatus();state!=Early::unavailable){
            out.canInspect=false; // Legacy YouTube shim diagnostics do not describe native scriptlets.
            if(out.earlyPending)out.detail="Klik refresh untuk menerapkan semua aturan Shields pada Browser.";
            else if(state==Early::executed)out.detail="Scriptlet profil asli aktif di halaman ini; iklan video belum terverifikasi.";
            else if(state==Early::noRules)out.detail="Profil scriptlet aktif; tidak ada aturan yang cocok pada halaman ini.";
            else if(state==Early::failed)out.detail="Scriptlet halaman gagal. Filter jaringan tetap bekerja jika aktif.";
            else if(state==Early::waiting)out.detail="Menunggu scriptlet halaman; belum ada hasil.";
            else out.detail="Scriptlet tidak aktif pada generasi Browser ini.";
        }
        using R=BrowserRuntimeSession::SitePolicy::EditResult;
        const auto domain=juce::URL(lastObservedUrl_).getDomain().toStdString();
        BrowserRuntimeSession::SitePolicy validator;
        const auto cookie=session.cookiePolicy();
        using Cookie=BrowserRuntimeSession::CookiePolicy;
        out.cookieAvailable=cookie==Cookie::normal||cookie==Cookie::blocked;
        out.cookieBlocked=cookie==Cookie::blocked||cookie==Cookie::lockedBlocked;
        out.cookieLocked=cookie==Cookie::lockedNormal||cookie==Cookie::lockedBlocked;
        out.cookiePending=cookie==Cookie::checking;
        const auto phishing=session.phishingPolicy();
        using Phishing=BrowserRuntimeSession::PhishingPolicy;
        out.phishingAvailable=phishing==Phishing::enabled||phishing==Phishing::disabled;
        out.phishingEnabled=phishing==Phishing::enabled;
        out.phishingPending=phishing==Phishing::checking;
        const auto script=session.scriptPolicy(lastObservedUrl_);
        using Script=BrowserRuntimeSession::ScriptPolicy;
        out.scriptAvailable=script==Script::allowed||script==Script::blocked;
        out.scriptBlocked=script==Script::blocked;
        out.scriptPending=script==Script::checking;
        out.scriptUrl=out.scriptAvailable?lastObservedUrl_:juce::String{};
        out.siteToken=session.siteExceptionToken(lastObservedUrl_);
        out.canEditSite=out.canToggle&&sitePolicyReadable_&&out.siteToken.isNotEmpty()&&validator.setExcluded(domain,false)==R::unchanged;
        out.canToggle=out.canEditSite;
        if(out.canEditSite){
            using Rule=BrowserRuntimeSession::SitePolicy::Override;
            const auto value=savedSitePolicy_.overrideFor(domain);
            out.siteInherited=value==Rule::inherit;
            out.siteHint=siteMessage_.isNotEmpty()&&session.earlyScriptletPending()?siteMessage_:
                out.siteInherited?juce::String("Ikuti pengaturan filter global."):
                    value==Rule::on?juce::String("Pilihan ON khusus situs ini."):juce::String("Pilihan OFF khusus situs ini.");
        }else if(out.siteToken.isNotEmpty()&&!sitePolicyReadable_){
            out.siteHint="Aturan situs tidak terbaca. Tidak ada yang diubah.";
        }
        return out;
    }
    void updateSiteException(const juce::String& token,int intent){
        if(token.isEmpty()||token!=session.siteExceptionToken(lastObservedUrl_)){
            siteMessage_="Halaman berubah. Coba lagi pada situs yang tampil.";return;
        }
        BrowserRuntimeSession::SitePolicy next;
        if(!session.loadSiteExceptions(next)){
            sitePolicyReadable_=false;return;
        }
        const auto host=juce::URL(lastObservedUrl_).getDomain().toStdString();
        using R=BrowserRuntimeSession::SitePolicy::EditResult;
        // Do not silently reverse a newer edit made outside this panel.
        if(next.overrideFor(host)!=savedSitePolicy_.overrideFor(host)){
            savedSitePolicy_=next;siteMessage_="Daftar berubah. Periksa pilihan dan klik lagi.";return;
        }
        using Rule=BrowserRuntimeSession::SitePolicy::Override;
        if(intent<0||intent>2)return;
        const auto edit=next.setOverride(host,intent==0?Rule::inherit:intent==1?Rule::off:Rule::on);
        if(edit!=R::changed){
            siteMessage_=edit==R::full?"Daftar penuh. Hapus satu pengecualian dulu.":"Situs ini tidak dapat diubah.";return;
        }
        if(!session.storeSiteExceptions(next)){
            sitePolicyReadable_=session.loadSiteExceptions(savedSitePolicy_);
            siteMessage_="Penyimpanan belum terverifikasi.";return;
        }
        savedSitePolicy_=next;session.markSiteMasterDirty();siteMessage_="Tersimpan. Klik Refresh Browser untuk menerapkan.";
        // The site master is immutable for this broker generation; never interrupt PCM implicitly.
    }
    void dismissShields(){if(auto* box=shieldsBox_.getComponent()){box->setLookAndFeel(nullptr);box->dismiss();}}
    void showShields(){
        if(shieldsBox_){dismissShields();return;}
        siteMessage_.clear();session.refreshScriptPolicy();session.refreshCookiePolicy();session.refreshPhishingPolicy();
        sitePolicyReadable_=session.loadSiteExceptions(savedSitePolicy_);
        const auto safe=juce::Component::SafePointer<BrowserPanel>(this);
        auto panel=std::make_unique<BrowserShieldsPanel>(
            [safe]{return safe? safe->shieldsReadback():BrowserShieldsPanel::State{};},
            [safe]{
                if(!safe||!safe->isShowing()||!safe->session.toggleAdFilter())return false;
                if(safe->onFilterPreference)safe->onFilterPreference();
                return true;
            },
            [safe]{if(safe&&safe->isShowing())safe->session.probeAdPage(safe->lastObservedUrl_);},
            [safe](const juce::String& token,int intent){if(safe&&safe->isShowing())safe->updateSiteException(token,intent);},
            [safe](const juce::String& url,bool block){if(safe&&safe->isShowing()&&url==safe->lastObservedUrl_)safe->session.toggleScriptPolicy(url,block);},
            [safe](bool block){if(safe&&safe->isShowing())safe->session.toggleCookiePolicy(block);},
            [safe](bool enabled){if(safe&&safe->isShowing())safe->session.togglePhishingPolicy(enabled);});
        // The reference popover is tall when advanced controls are expanded.
        // A small or high-DPI display gets a local scroll viewport, not clipped toggles.
        if(const auto* display=juce::Desktop::getInstance().getDisplays().getDisplayForPoint(shield.getScreenBounds().getCentre());
           display&&display->userArea.getHeight()<720){
            auto scroller=std::make_unique<juce::Viewport>();
            scroller->setScrollBarsShown(true,false);
            scroller->setScrollBarThickness(7);
            scroller->setViewedComponent(panel.release(),true);
            scroller->setSize(BrowserShieldsPanel::panelWidth+7,
                juce::jlimit(240,BrowserShieldsPanel::expandedHeight,display->userArea.getHeight()-72));
            shieldsBox_=&juce::CallOutBox::launchAsynchronously(std::move(scroller),shield.getScreenBounds(),nullptr);
            if(auto* box=shieldsBox_.getComponent()){box->setLookAndFeel(&shieldsLook_);box->setArrowSize(BrowserShieldsChrome::arrowSize);}
            return;
        }
        shieldsBox_=&juce::CallOutBox::launchAsynchronously(std::move(panel),shield.getScreenBounds(),nullptr);
        if(auto* box=shieldsBox_.getComponent()){box->setLookAndFeel(&shieldsLook_);box->setArrowSize(BrowserShieldsChrome::arrowSize);}
    }
    void setAddress(juce::String url){
        // Hide only the redundant secure scheme. Copy current address still
        // returns the complete accepted URL; HTTP remains explicit.
        if(url.startsWithIgnoreCase("https://"))url=url.substring(8);
        address.setText(url,false);lastDraft_=url;
        address.setCaretPosition(0);
    }
    void completeDraft(){
        const auto raw=address.getText();
        const bool deleting=lastDraft_.startsWithIgnoreCase(raw);
        lastDraft_=raw;
        if(deleting||!address.hasKeyboardFocus(false)||
           address.getCaretPosition()!=raw.length()||!address.getHighlightedRegion().isEmpty())return;
        const auto completed=armix::browser::completeAddress(raw.toStdString());
        if(completed.empty())return;
        const auto suggestion=juce::String::fromUTF8(completed.c_str());
        address.setText(suggestion,false);
        address.setHighlightedRegion({raw.length(),suggestion.length()});
    }
    void navigate(juce::String raw,bool privacyClean=false){
        const auto resolved=armix::browser::resolveAddress(raw.toStdString());
        if(resolved.empty())return;
        if(resolved.size()>=2048){session.status="Address too long";updateStatus();return;}
        raw=juce::String::fromUTF8(resolved.c_str());
        ensureStarted();if(session.send(Action::navigate,privacyClean?1:0,0,0,0,0,raw)){
            currentUrl=raw;setAddress(raw);viewport.grabKeyboardFocus();
            if(onPreferences)onPreferences();
        }updateStatus();
    }
    void reloadPage(){
        if(!session.running()&&retryRuntimeSetup&&retryRuntimeSetup())return;
        if(!session.running()){
            // Explicit retry uses the visible address if automatic recovery did
            // not restore it. Closing preserves that address for the next open.
            navigate(currentUrl.isNotEmpty()?currentUrl:address.getText());
            return;
        }
        send(Action::reload);
    }
    void send(Action a){if(a==Action::back||a==Action::forward||a==Action::reload)ensureStarted();session.send(a);updateStatus();}
    void updateStatus(){
        const auto media=session.mediaCommandStatus();
        const auto protection=session.adFilter();
        using Master=BrowserRuntimeSession::SiteMaster;
        const auto site=session.siteMasterPolicy(lastObservedUrl_);
        const bool siteActive=site==Master::inheritedOn||site==Master::explicitOn;
        const auto shields=session.siteMasterSupported()?
            juce::String(siteActive?"Anti-iklan aktif di situs ini":site==Master::checking?"Memeriksa filter situs":
                site==Master::failed?"Filter situs gagal":site==Master::unavailable?"Filter situs belum tersedia":"Anti-iklan mati di situs ini"):
                session.shieldsStatus();
        const bool acknowledgedActive=session.siteMasterSupported()?siteActive:
            (protection==BrowserRuntimeSession::AdFilter::on||protection==BrowserRuntimeSession::AdFilter::networkOnly);
        if(shield.getToggleState()!=acknowledgedActive)shield.setToggleState(acknowledgedActive,juce::dontSendNotification);
        const auto next=(shields.isNotEmpty()?shields+" | ":juce::String{})+
            (media.isNotEmpty()?media:session.status)+(currentUrl.isNotEmpty()?" | "+currentUrl:juce::String{});
        if(status.getText()!=next)status.setText(next,juce::dontSendNotification);
        const int percent=session.zoomPercent();
        if(percent!=lastZoom_){
            lastZoom_=percent;
            zoomReset.setButtonText(percent>0?juce::String(percent)+"%":juce::String::charToString(0x2014));
            zoomMinus.setEnabled(percent>50);zoomReset.setEnabled(percent>0);zoomPlus.setEnabled(percent>0&&percent<200);
        }
    }
    BrowserChromeLook look;
    BrowserShieldsChrome shieldsLook_;
    BrowserGlassButton back{"Back"},forward{"Forward"},reload{"Reload"},home{"Home"},
        shield{"Perlindungan Browser"},more{"Menu"},closeButton{"Hide Browser"},
        zoomMinus{"-"},zoomReset{"100%"},zoomPlus{"+"};
    juce::Component::SafePointer<juce::CallOutBox> shieldsBox_;
    BrowserRuntimeSession::SitePolicy savedSitePolicy_;
    juce::String siteMessage_;
    bool sitePolicyReadable_=false;
    int lastZoom_=-1;
    juce::TextEditor address;juce::Label status;BrowserViewport viewport;juce::String currentUrl,lastDraft_,lastObservedUrl_;
    bool audioIntentSent_=false,toolbarFloating_=false;
    BrowserDock toolbarDock_=BrowserDock::right;
};

// The model remains the only layout state; presentation never owns audio.
class NativeBrowserWorkspace final : private juce::Timer {
    class FloatWindow final:public juce::DocumentWindow{
    public:
        FloatWindow(juce::Component& owner,BrowserPanel& content):
            juce::DocumentWindow("ArSon Browser",juce::Colour(0xff282b2e),
                juce::DocumentWindow::allButtons,true),owner_(owner){
            setUsingNativeTitleBar(false);setLookAndFeel(&caption_);
            setTitleBarButtonsRequired(juce::DocumentWindow::allButtons,false);
            setTitleBarHeight(34);setResizable(true,false);setResizeLimits(480,340,3840,2160);
            setContentNonOwned(&content,false);centreWithSize(980,680);
        }
        ~FloatWindow()override{clearContentComponent();setLookAndFeel(nullptr);}
        std::function<void()> onClose,onHide,onSave;
        std::function<void(std::optional<BrowserDock>)> onPreview;
        std::function<void(BrowserDock)> onDock;
        void closeButtonPressed()override{if(onClose)onClose();}
        void minimiseButtonPressed()override{if(onHide)onHide();}
        void mouseDown(const juce::MouseEvent& e)override{drag_=e.eventComponent==this&&e.y<34;juce::DocumentWindow::mouseDown(e);}
        void mouseDrag(const juce::MouseEvent& e)override{
            juce::DocumentWindow::mouseDrag(e);
            if(drag_&&onPreview)onPreview(target(e.getScreenPosition()));
        }
        void mouseUp(const juce::MouseEvent& e)override{
            juce::DocumentWindow::mouseUp(e);const auto dock=drag_?target(e.getScreenPosition()):std::nullopt;
            drag_=false;if(onPreview)onPreview({});if(onSave)onSave();if(dock&&onDock)onDock(*dock);
        }
        bool keyPressed(const juce::KeyPress& k)override{
            if(k.getKeyCode()==juce::KeyPress::escapeKey&&drag_){drag_=false;if(onPreview)onPreview({});return true;}
            return juce::DocumentWindow::keyPressed(k);
        }
        void moved()override{juce::DocumentWindow::moved();if(onSave)onSave();}
        void resized()override{juce::DocumentWindow::resized();if(onSave)onSave();}
    private:
        std::optional<BrowserDock> target(juce::Point<int> p)const{
            const auto b=owner_.getScreenBounds().withTrimmedTop(76);
            if(!b.contains(p)||b.getWidth()<776)return {};
            if(p.x<b.getX()+48)return BrowserDock::left;
            if(p.x>b.getRight()-48)return BrowserDock::right;
            return {};
        }
        juce::Component& owner_;armix::ui::FloatingCaptionLookAndFeel caption_;bool drag_{};
    };
    class Divider final:public juce::Component{
    public:
        explicit Divider(NativeBrowserWorkspace& workspace):w(workspace){setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);setWantsKeyboardFocus(true);setTitle("Resize browser workspace");}
        void paint(juce::Graphics& g)override{
            g.setColour(juce::Colour(0xff18252d));g.fillAll();
            g.setColour(juce::Colour(isMouseOverOrDragging()?0xff6ab0c2:0xff415862));
            auto r=getLocalBounds().withSizeKeepingCentre(2,48);g.fillRect(r);
        }
        void mouseDown(const juce::MouseEvent& e)override{grabKeyboardFocus();original=w.model.browserRatio;offset=e.x;drag=true;repaint();}
        void mouseDrag(const juce::MouseEvent& e)override{if(drag){const auto x=w.owner_.getLocalPoint(this,e.getPosition()).x-w.body_.getX()-offset;
            const auto next=w.model.ratioForDivider(w.body_.getWidth(),x);if(next!=w.model.browserRatio){w.model.browserRatio=next;w.change();}}}
        void mouseUp(const juce::MouseEvent&)override{if(drag){drag=false;w.save();repaint();}}
        void mouseDoubleClick(const juce::MouseEvent&)override{drag=false;w.model.resetSplit();w.change();w.save();}
        bool keyPressed(const juce::KeyPress& k)override{if(drag&&k.getKeyCode()==juce::KeyPress::escapeKey){cancel();return true;}return false;}
        void focusLost(FocusChangeType)override{cancel();}
        void mouseEnter(const juce::MouseEvent&)override{repaint();}
        void mouseExit(const juce::MouseEvent&)override{repaint();}
    private:
        void cancel(){if(drag){drag=false;w.model.browserRatio=original;w.change();repaint();}}
        NativeBrowserWorkspace& w;int original{},offset{};bool drag{};
    };
    class Preview final:public juce::Component{
    public:void paint(juce::Graphics& g)override{g.fillAll(juce::Colour(0x4054c5df));}
    };
public:
    explicit NativeBrowserWorkspace(juce::Component& owner,juce::File preferences):owner_(owner),prefs_(std::move(preferences)),divider_(*this){
        owner_.addChildComponent(panel_);owner_.addChildComponent(divider_);owner_.addChildComponent(preview_);
        preview_.setInterceptsMouseClicks(false,false);
        panel_.onDock=[this](auto side){model.dock(side);change();save();};
        panel_.onFloat=[this]{if(floating_||model.placement==armix::browser::Placement::floating)model.dockBack();else model.undock();change();save();};
        panel_.onPreferences=[this]{startTimer(450);};
        panel_.onFilterPreference=[this]{
            // A manual OFF is respected without disabling assistance forever.
            adFilterSnoozeUntil_=requestedAdFilter()?0:
                juce::Time::getCurrentTime().toMilliseconds()+adFilterManualOffSnoozeMs;
            save();
        };
        panel_.onHide=[this]{hide();};panel_.onClose=[this]{close();};
        panel_.onQuietHide=[this]{hideAndMute();};
        panel_.onAudioStarted=[this]{if(onAudioRequested)onAudioRequested();};
        if(prefs_.existsAsFile()&&prefs_.getSize()<=262144){
            const auto p=juce::JSON::parse(prefs_);
            const auto blockAds=p.getProperty("blockAds",{});
            // blockAds is the actual preference. Ignore the old permanent
            // adFilterChoiceMade latch: it also meant a manual OFF.
            panel_.session.restoreAdFilterPreference(!blockAds.isBool()||bool(blockAds));
            const auto snooze=p.getProperty("adFilterSnoozeUntil",{});
            if(snooze.isInt64()||snooze.isInt())
                adFilterSnoozeUntil_=juce::jlimit<juce::int64>(0,
                    juce::Time::getCurrentTime().toMilliseconds()+adFilterSnoozeMs,
                    static_cast<juce::int64>(snooze));
            // V8 had no visible state. Apply the new 50:50 YouTube welcome
            // once on upgrade, preserving bookmarks; subsequent starts
            // restore the actual explicit user choice from this same file.
            const auto visible=p.getProperty("visible",{});
            if(int(p.getProperty("schema",0))==1&&visible.isBool()){
                restoreVisible_=bool(visible);
                model.side=p.getProperty("side","right").toString()=="left"?BrowserDock::left:BrowserDock::right;
                model.restoreRatio(int(p.getProperty("ratio",BrowserLayout::defaultRatio)));
                model.placement=p.getProperty("floating",false)==juce::var(true)?armix::browser::Placement::floating:armix::browser::Placement::docked;
                normalBounds_=juce::Rectangle<int>::fromString(p.getProperty("bounds","").toString());
                if(normalBounds_.getWidth()<480||normalBounds_.getHeight()<340||
                   normalBounds_.getWidth()>3840||normalBounds_.getHeight()>2160)normalBounds_={};
                panel_.restoreAddress(p.getProperty("url","").toString());
                seenWelcome_=p.getProperty("welcomeGeneration","").toString();
            }
            const auto savedRecent=p.getProperty("recent",{});
            if(const auto* list=savedRecent.getArray())
                for(int i=juce::jmax(0,list->size()-12);i<list->size();++i)
                    panel_.rememberAddress(list->getReference(i).toString());
            const auto savedBookmarks=p.getProperty("bookmarks",{});
            if(const auto* list=savedBookmarks.getArray())for(const auto& v:*list)
                if(panel_.bookmarks.size()<64&&BrowserPanel::validHistoryUrl(v.toString()))
                    panel_.bookmarks.addIfNotAlreadyThere(v.toString());
        }
        setupWelcome_=browserSetupGeneration();
        if(armix::browser::browserWelcomePending(setupWelcome_.toStdString(),seenWelcome_.toStdString())){
            // Show the welcome once, without resetting dock, size, or bookmarks.
            restoreVisible_=true;
            if(panel_.savedAddress()!=armix::browser::youtubeWelcome)
                panel_.rememberAddress(panel_.savedAddress());
            panel_.restoreAddress({});
        }
    }
    ~NativeBrowserWorkspace(){stopTimer();if(window_){window_->onSave={};window_->onClose={};window_->onHide={};window_->clearContentComponent();window_.reset();}}
    std::function<void()> onLayoutChanged,onAudioPrepare,onAudioRequested,onAudioCancelled;
    bool audioSessionActive()const noexcept{return panel_.session.running()||panel_.session.reopenPending();}
    void setMediaFeedback(std::function<void(const juce::String&)> fn){panel_.session.onMediaFeedback=std::move(fn);}
    juce::String toggleMediaPlayback(){
        return panel_.toggleMediaPlayback()?juce::String{}:panel_.session.status;
    }
    armix::browser::MediaTransportObservation mediaTransportState(){return panel_.session.mediaTransportState();}
    std::optional<armix::browser::MediaTransportObservation> startRemoteMediaToggle(std::uint64_t context,std::uint64_t revision){
        return panel_.session.startRemoteMediaToggle(context,revision);
    }
    void configure(armix::browser::BrowserEngineIngress& ingress,juce::File profile){panel_.configure(ingress,std::move(profile));}
    void setVerifiedRuntimeRoot(juce::File root){panel_.session.setVerifiedRuntimeRoot(std::move(root));}
    void showLocalLanding(const juce::String& status){
        panel_.showLocalLanding(status);
        if(!model.visible){model.visible=true;change();}
    }
    void setRuntimeSetupRetry(std::function<bool()> retry){panel_.retryRuntimeSetup=std::move(retry);}
    void showPreparedPage(bool requestAudio){
        startupApplied_=true;
        if(!model.visible){model.visible=true;change();}
        panel_.showSavedPage(requestAudio);
        if(!requestAudio&&audioSessionActive()&&onAudioPrepare)onAudioPrepare();
        save();
    }
    bool wantsStartupVisible() const noexcept {return !startupApplied_&&restoreVisible_;}
    void restoreStartup(){
        if(startupApplied_)return;
        startupApplied_=true;model.visible=restoreVisible_;
        change();
        if(model.visible){
            panel_.showSavedPage(false);
            // Project the input before playback. Restoring a visible browser
            // never grants permission to arm MAIN.
            if(audioSessionActive()&&onAudioPrepare)onAudioPrepare();
        }
        save();
    }
    void toggle(bool requestAudio=true){
        startupApplied_=true;
        if(model.visible){hide();return;}
        if(requestAudio){showCurrentPage();return;}
        const bool retained=hasRetainedPage();
        model.visible=true;change();
        if(!retained){
            panel_.showSavedPage(false);
            if(audioSessionActive()&&onAudioPrepare)onAudioPrepare();
        }
        save();
    }
    bool hasRetainedPage(){return panel_.session.running()||panel_.session.reopenPending();}
    void showCurrentPage(){
        startupApplied_=true;
        const bool wasVisible=model.visible;
        panel_.session.setPresentationMuted(false);
        if(!wasVisible){model.visible=true;change();}
        panel_.showSavedPage(true);
        if(!wasVisible)save();
    }
    void openYouTube(){
        startupApplied_=true;
        panel_.session.setPresentationMuted(false);
        if(!model.visible){model.visible=true;change();}
        panel_.openYouTube();save();
    }
    void openShortcut(const juce::String& url){
        startupApplied_=true;
        panel_.session.setPresentationMuted(false);
        if(!model.visible){model.visible=true;change();}
        panel_.openShortcut(url);save();
    }
    void hideAndMute(){
        panel_.mutePresentation(true);
        if(onAudioCancelled)onAudioCancelled();
        hide();
    }
    void stopForShutdown(){if(startupApplied_)save();panel_.session.stop();}
    void hide(){if(model.visible){scheduleSave();model.hide();change();save();}}
    void close(){
        // Never destroy a caption or panel from within its own click handler.
        // Detach audio now; runtime owns asynchronous process/worker retirement.
        if(onAudioCancelled)onAudioCancelled();
        startupApplied_=true;
        panel_.closeRuntime();panel_.session.setPresentationMuted(false);hide();save();
    }
    juce::String toggleLabel()const{
        if(visible())return "Hide Browser (keep audio)";
        if(panel_.session.closing())return "Open Browser (after closing)";
        if(panel_.session.hasRuntime())return "Show Browser (background)";
        return "Open Browser";
    }
    bool canClose()const noexcept{
        return visible()||panel_.session.reopenPending()||
            (panel_.session.hasRuntime()&&!panel_.session.closing());
    }
    juce::String closeLabel()const{
        if(panel_.session.reopenPending())return "Close Browser (cancel reopen)";
        if(panel_.session.closing())return "Closing Browser...";
        return "Close Browser (stop audio)";
    }
    bool visible()const noexcept{return model.visible;}
    using AdFilter=BrowserRuntimeSession::AdFilter;
    AdFilter adFilterStatus()noexcept{return panel_.session.adFilter();}
    enum class AdFilterAnswer { ignored, declined, nextOpen, waiting, couldNotSet };
    bool mayOfferAdFilter(bool installedFilterHint) noexcept {
        if(adFilterSnoozeUntil_>juce::Time::getCurrentTime().toMilliseconds())return false;
        // A stopped Browser has no runtime receipt. Its bundled-notice hint
        // only permits offering a preference, never a claim about live state.
        // A checked preference is not proof the running filter is active.
        return panel_.session.running()?adFilterStatus()==AdFilter::off:
            !requestedAdFilter()&&installedFilterHint;
    }
    bool requestedAdFilter()const noexcept{return panel_.session.adFilterPreference();}
    AdFilterAnswer respondToAdFilterOffer(bool accepted,bool installedFilterHint){
        if(!mayOfferAdFilter(installedFilterHint))return AdFilterAnswer::ignored;
        if(!accepted){
            adFilterSnoozeUntil_=juce::Time::getCurrentTime().toMilliseconds()+adFilterSnoozeMs;
            save();
            return AdFilterAnswer::declined;
        }
        const bool running=panel_.session.running();
        if(running&&!panel_.session.setAdFilter(true))return AdFilterAnswer::couldNotSet;
        if(!running)panel_.session.restoreAdFilterPreference(true); // no CEF launch
        adFilterSnoozeUntil_=0;
        save();
        return running?AdFilterAnswer::waiting:AdFilterAnswer::nextOpen;
    }
    void setForegroundOcclusion(bool occluded)noexcept{
        foregroundOccluded_=occluded;applyFloatingOcclusion();
    }
    void setTuningOcclusion(bool occluded)noexcept{
        if(tuningOccluded_==occluded)return;
        tuningOccluded_=occluded;applyFloatingOcclusion();
    }
    void suspendDockPresentation(){if(!floating_){preview_.setVisible(false);panel_.setVisible(false);divider_.setVisible(false);panel_.syncPresentation();}}
    void syncDockPresentation(){if(!floating_)panel_.syncPresentation();}
    armix::browser::WorkspaceGeometry geometry(juce::Rectangle<int> body)const noexcept{return model.geometry(body.getWidth(),body.getHeight());}
    void place(juce::Rectangle<int> body,const armix::browser::WorkspaceGeometry& g,juce::Component* dockPane=nullptr){
        body_=body;
        if(!model.visible){preview_.setVisible(false);panel_.setVisible(false);panel_.syncPresentation();divider_.setVisible(false);if(window_)window_->setVisible(false);floating_=false;return;}
        if(g.floating){
            divider_.setVisible(false);
            if(!window_){
                window_=std::make_unique<FloatWindow>(owner_,panel_);
                if(!normalBounds_.isEmpty())window_->setBounds(normalBounds_);
                window_->onClose=[this]{close();};window_->onHide=[this]{hide();};window_->onSave=[this]{scheduleSave();};
                window_->onDock=[this](auto side){model.dock(side);change();save();};
                window_->onPreview=[this](auto side){preview_.setVisible(side.has_value());if(side){auto r=body_;preview_.setBounds(*side==BrowserDock::left?r.removeFromLeft(48):r.removeFromRight(48));preview_.toFront(false);}};
            }else if(window_->getContentComponent()!=&panel_)window_->setContentNonOwned(&panel_,false);
            panel_.setPresentation(true,model.side);panel_.setVisible(true);
            floating_=true;applyFloatingOcclusion();
            if(!window_->isVisible()){
                armix::ui::placeFloatingEditor(*window_,owner_,false);window_->setVisible(true);
                armix::ui::attachOwnedFloatingWindow(*window_,owner_);
                if(!foregroundOccluded_)window_->toFront(true);
                applyFloatingOcclusion();
            }
            panel_.syncPresentation();return;
        }
        if(window_&&window_->getContentComponent()==&panel_){if(!window_->isFullScreen()&&!window_->isMinimised())normalBounds_=window_->getBounds();window_->clearContentComponent();window_->setVisible(false);}
        auto& target=dockPane?*dockPane:owner_;
        if(panel_.getParentComponent()!=&target)target.addChildComponent(panel_);
        if(divider_.getParentComponent()!=&target)target.addChildComponent(divider_);
        const auto dock=armix::browser::dockedBody(g);
        const auto origin=dockPane?juce::Point<int>{dock.x,dock.y}:-body.getPosition();
        const auto rect=[&](armix::browser::Bounds b){return juce::Rectangle<int>(b.x-origin.x,b.y-origin.y,b.w,b.h);};
        panel_.setPresentation(false,model.side);panel_.setBounds(rect(g.browser));panel_.setVisible(true);
        panel_.syncPresentation();divider_.setBounds(rect(g.splitter));divider_.setVisible(true);floating_=false;
    }
private:
    void applyFloatingOcclusion()noexcept{
#if defined(_WIN32)
        const auto* peer=window_?window_->getPeer():nullptr;
        auto hwnd=peer?static_cast<HWND>(peer->getNativeHandle()):nullptr;
        const bool occluded=floating_&&(foregroundOccluded_||tuningOccluded_);
        if(!hwnd||(floatOcclusionPeer_==hwnd&&floatPeerOccluded_==occluded))return;
        if(setBrowserPeerOccluded(hwnd,occluded)){floatOcclusionPeer_=hwnd;floatPeerOccluded_=occluded;}
#endif
    }
    void change(){if(onLayoutChanged)onLayoutChanged();}
    void scheduleSave(){if(window_&&window_->isVisible()&&!window_->isFullScreen()&&!window_->isMinimised())normalBounds_=window_->getBounds();
        // Only persist on a completed gesture or explicit presentation command.
    }
    void timerCallback() override{save();}
    void save(){
        stopTimer();scheduleSave();if(prefs_.getFullPathName().isEmpty())return;
        auto p=std::make_unique<juce::DynamicObject>();p->setProperty("schema",1);
        p->setProperty("visible",model.visible);p->setProperty("url",panel_.savedAddress());
        p->setProperty("blockAds",panel_.session.adFilterPreference());
        if(adFilterSnoozeUntil_>juce::Time::getCurrentTime().toMilliseconds())
            p->setProperty("adFilterSnoozeUntil",adFilterSnoozeUntil_);
        const auto& generation=startupApplied_&&setupWelcome_.isNotEmpty()?setupWelcome_:seenWelcome_;
        if(generation.isNotEmpty())p->setProperty("welcomeGeneration",generation);
        p->setProperty("side",model.side==BrowserDock::left?"left":"right");
        p->setProperty("ratio",model.browserRatio);p->setProperty("floating",model.placement==armix::browser::Placement::floating);
        p->setProperty("bounds",normalBounds_.toString());juce::Array<juce::var> urls;for(const auto& u:panel_.bookmarks)urls.add(u);p->setProperty("bookmarks",urls);
        juce::Array<juce::var> recent;for(const auto& u:panel_.recent)recent.add(u);p->setProperty("recent",recent);
        if(prefs_.getParentDirectory().createDirectory().wasOk())
            prefs_.replaceWithText(juce::JSON::toString(juce::var(p.release()),true));
    }
    juce::Component& owner_;juce::File prefs_;BrowserLayout model;BrowserPanel panel_;
    juce::String setupWelcome_,seenWelcome_;
    static constexpr juce::int64 adFilterManualOffSnoozeMs=90LL*1000;
    static constexpr juce::int64 adFilterSnoozeMs=7LL*24*60*60*1000;
    juce::int64 adFilterSnoozeUntil_=0;
    Divider divider_;Preview preview_;std::unique_ptr<FloatWindow> window_;
    juce::Rectangle<int> body_,normalBounds_;bool floating_{},startupApplied_{},restoreVisible_=true;
    bool foregroundOccluded_{},tuningOccluded_{};
#if defined(_WIN32)
    HWND floatOcclusionPeer_{};bool floatPeerOccluded_{};
#endif
};
}

