// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/browser/BrowserPcmSource.h"
#include "../../engine/browser/BrowserPcmTimeline.h"
#include "../../engine/browser/BrowserAudioFirstPolicy.h"
#include "stereo_probe.h"
#if defined(_WIN32)
#include "../../engine/browser/BrowserPcmMailboxWin.h"
#include "../../engine/browser/BrowserEngineIngress.h"
#include "../../engine/browser/BrowserPcmCaptureSchedulingWin.h"
#include <string>
#endif
#include <array>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <cstdio>
#include <string_view>
using armix::browser::BrowserPcmSource;
using armix::browser_probe::StereoProbe;
static bool run(int rate){
    BrowserPcmSource source;
    const int period=rate/100;
    if(!source.prepare(rate,period))return false;
    source.start(2,48000);
    std::array<float,480> l{},r{};
    std::array<float,960> outL{},outR{};
    const float* pcm[]={l.data(),r.data()};
    const float* output[]={outL.data(),outR.data()};
    StereoProbe meter(rate);meter.start(2,rate);
    for(int block=0;block<130;++block){
        for(int i=0;i<480;++i){
            const auto t=double(block*480+i)/48000.;
            l[i]=float(.2*std::sin(2*std::numbers::pi*440*t));
            r[i]=float(.2*std::sin(2*std::numbers::pi*660*t));
        }
        if(source.push(pcm,480)!=480)return false;
        source.pull(outL.data(),outR.data(),period);
        meter.packet(output,period);
    }
    if(!meter.pass()||std::abs(meter.frequency(0)-440)>5||
       std::abs(meter.frequency(1)-660)>5||source.status().overflowFrames)return false;
    const auto silent=[&]{
        source.pull(outL.data(),outR.data(),period);
        return std::all_of(outL.begin(),outL.begin()+period,[](float v){return v==0;})&&
               std::all_of(outR.begin(),outR.begin()+period,[](float v){return v==0;});
    };
    source.stop();
    if(source.push(pcm,480)!=0||!silent())return false;
    source.start(2,48000);
    if(source.push(pcm,480)!=480)return false;
    source.stop();source.start(2,48000);
    if(!silent())return false;
    source.start(1,48000);
    if(source.push(pcm,480)!=0||!silent())return false;
    source.start(2,44100);
    return source.push(pcm,480)==0&&silent();
}
// The producer may publish a burst before render observes the new stream.
// Keep current-generation PCM; discard only the previous generation.
static bool generationBoundaryKeepsFreshPcm(){
    BrowserPcmSource s;
    if(!s.prepare(48000,480))return false;
    std::array<float,480> l{},r{},ol{},orr{};
    const float* pcm[]={l.data(),r.data()};
    const auto burst=[&](float level){
        l.fill(level);r.fill(-level);
        for(int i=0;i<11;++i)if(!s.tryPushPacket(pcm,480))return false;
        return true;
    };
    const auto audible=[&](float level){
        s.pull(ol.data(),orr.data(),480);
        return std::abs(ol.back()-level)<.002f&&std::abs(orr.back()+level)<.002f;
    };
    s.start(2,48000);
    const bool first=burst(.25f)&&audible(.25f);
    s.stop();s.start(2,48000);
    // Two epoch changes without intervening render; no stale PCM may leak.
    const bool restarted=burst(.4f)&&audible(.4f);
    s.stop();
    s.pull(ol.data(),orr.data(),480);
    const bool quiet=std::all_of(ol.begin(),ol.end(),[](float v){return v==0.f;})&&
                     std::all_of(orr.begin(),orr.end(),[](float v){return v==0.f;});
    std::printf("Browser generation fence: first=%d restarted=%d quiet=%d\n",first,restarted,quiet);
    return first&&restarted&&quiet&&s.status().overflowFrames==0;
}
// Simulate an old callback which took its write receipt just before the
// producer published a new generation. It must not render or retire it.
static bool generationWriteCeilingFencesRender(){
    armix::device::AdaptiveClockBridge bridge;
    if(!bridge.prepare(48000,48000,2,16384,100.))return false;
    std::array<float,480> l{},r{},ol{},orr{};
    const float* in[]={l.data(),r.data()};
    float* out[]={ol.data(),orr.data()};
    l.fill(.25f);r.fill(-.25f);
    if(bridge.push(in,2,480)!=480)return false;
    const auto boundary=bridge.publishedWriteFrames();
    l.fill(.4f);r.fill(-.4f);
    for(int i=0;i<11;++i)if(bridge.push(in,2,480)!=480)return false;
    std::uint64_t receipt=0;
    if(bridge.pullWithReceipt(out,2,480,&receipt,boundary)||receipt!=boundary||
       ol.back()!=0.f||orr.back()!=0.f)return false;
    bridge.discardConsumerBefore(boundary);
    bridge.pull(out,2,480);
    return std::abs(ol.back()-.4f)<.002f&&std::abs(orr.back()+.4f)<.002f&&
           bridge.status().overflowFrames==0;
}
// Consecutive 10 ms packets are delayed twice during producer scheduling stalls.
// The render clock and all other sources continue. Distinguish priming
// before playback from a real loss after the reserve is already full.
static bool recoverJitter(int rate,int period,int gapMs=60){
    BrowserPcmSource source;
    if(!source.prepare(rate,period))return false;
    source.start(2,48000);
    std::array<float,480> l{},r{};
    std::array<float,512> outL{},outR{};
    l.fill(.25f);r.fill(-.25f);
    const float* pcm[]={l.data(),r.data()};
    int due=0;
    std::uint64_t lowDuringGap=0,overAtStart=0,underAtStart=0;
    for(int frame=0;frame<rate*2;frame+=period){
        const auto ms=frame*1000/rate;
        const bool delayed=(ms>=250&&ms<250+gapMs)||(ms>=1250&&ms<1250+gapMs);
        if(!delayed){
            while(due<=ms){
                if(source.push(pcm,480)!=480)return false;
                due+=10;
            }
        }
        if(ms<250){overAtStart=source.status().overflowFrames;underAtStart=source.status().underflowFrames;}
        source.pull(outL.data(),outR.data(),period);
        if(delayed)for(int j=0;j<period;++j)
            if(!std::isfinite(outL[j])||!std::isfinite(outR[j])||outL[j]<.23f||outR[j]>-.23f)++lowDuringGap;
    }
    const auto after=source.status();
    std::printf("Browser %d Hz / %d frames, two %d ms packet gaps: low=%llu starvation=%llu overflow=%llu\n",
        rate,period,gapMs,static_cast<unsigned long long>(lowDuringGap),
        static_cast<unsigned long long>(after.underflowFrames-underAtStart),
        static_cast<unsigned long long>(after.overflowFrames-overAtStart));
    return lowDuringGap==0&&after.underflowFrames==underAtStart&&after.overflowFrames==overAtStart;
}
// A confirmed burst after a larger-than-initial scheduling gap raises
// only Browser's reservoir. Repeating that gap must not break PCM again.
static bool recoverBeyondInitialReserve(){
    BrowserPcmSource s;
    if(!s.prepare(48000,480))return false;
    s.start(2,48000);
    std::array<float,480> l{},r{},ol{},orr{};
    l.fill(.25f);r.fill(-.25f);const float* pcm[]={l.data(),r.data()};
    int due=0;std::uint64_t beforeSecond=0,secondLow=0;
    for(int ms=0;ms<2000;ms+=10){
        const bool held=(ms>=250&&ms<350)||(ms>=1250&&ms<1350);
        if(!held)while(due<=ms){
            if(!s.tryPushPacket(pcm,480))return false;
            due+=10;
        }
        if(ms==1250)beforeSecond=s.status().underflowFrames;
        s.pull(ol.data(),orr.data(),480);
        if(ms>=1250&&ms<1350)for(int i=0;i<480;++i)
            if(ol[i]<.23f||orr[i]>-.23f)++secondLow;
    }
    const auto st=s.status();
    std::printf("Adaptive reserve: first starvation=%llu, total=%llu, second low=%llu, overflow=%llu, target=%.1f ms\n",
       (unsigned long long)beforeSecond,(unsigned long long)st.underflowFrames,
       (unsigned long long)secondLow,(unsigned long long)st.overflowFrames,s.targetMs());
    return beforeSecond==1&&st.underflowFrames==beforeSecond&&secondLow==0&&st.overflowFrames==0&&s.targetMs()==120.;
}
// A loaded receiver may drain its backlog over several render quanta,
// not in a single large wake. After the PI loop settles between three
// 120ms scheduling stalls, the old one-wake detector repeatedly starved.
// No source packets are lost in the fixture; only arrival time changes.
static bool recoverGradualCatchupOverTime(int rate){
    BrowserPcmSource s;const int period=rate/100;
    if(!s.prepare(rate,period))return false;
    s.start(2,48000);
    std::array<float,480> l{},r{};std::array<float,960> ol{},orr{};
    l.fill(.25f);r.fill(-.25f);const float* pcm[]={l.data(),r.data()};
    s.pull(ol.data(),orr.data(),period);
    int queued=0;std::uint64_t first=0,low=0;
    for(int ms=0;ms<65000;ms+=10){
        ++queued;
        const bool held=(ms>=500&&ms<620)||(ms>=30000&&ms<30120)||(ms>=60000&&ms<60120);
        if(!held){
            int quota=2;
            while(queued&&quota--){if(!s.tryPushPacket(pcm,480))return false;--queued;}
        }
        s.pull(ol.data(),orr.data(),period);
        if(ms==2000)first=s.status().underflowFrames;
        if(ms>=30000)for(int i=0;i<period;++i)
            if(ol[i]<.23f||orr[i]>-.23f)++low;
    }
    const auto st=s.status();
    std::printf("Gradual catch-up %d Hz: first=%llu final=%llu later low=%llu reserve=%.0f ms\n",
        rate,(unsigned long long)first,(unsigned long long)st.underflowFrames,
        (unsigned long long)low,s.targetMs());
    return first>0&&st.underflowFrames==first&&low==0&&st.overflowFrames==0&&queued==0&&s.targetMs()==140.;
}
static bool packetAdmissionIsAtomic(){
    BrowserPcmSource s;if(!s.prepare(48000,480))return false;s.start(2,48000);
    std::array<float,480> l{},r{},ol{},orr{};const float* pcm[]={l.data(),r.data()};
    s.pull(ol.data(),orr.data(),480);
    for(int i=0;i<34;++i)if(!s.tryPushPacket(pcm,480))return false;
    const auto before=s.status();
    if(s.admitPacket(pcm,480)!=BrowserPcmSource::PacketAdmission::Backpressure)return false;
    const auto after=s.status();
    if(before.pushedFrames!=after.pushedFrames||after.overflowFrames!=0)return false;
    s.pull(ol.data(),orr.data(),480);
    if(!s.tryPushPacket(pcm,480)||s.status().pushedFrames!=before.pushedFrames+480||s.status().overflowFrames!=0)return false;
    s.stop();
    return s.admitPacket(pcm,480)==BrowserPcmSource::PacketAdmission::Inactive;
}
static bool idlePauseDoesNotLearn(){
    BrowserPcmSource s;if(!s.prepare(48000,480))return false;s.start(2,48000);
    std::array<float,480> l{},r{},ol{},orr{};l.fill(.25f);r.fill(-.25f);
    const float* pcm[]={l.data(),r.data()};
    for(int ms=0;ms<1200;ms+=10){
        if(ms<250||ms>=550)if(!s.tryPushPacket(pcm,480))return false;
        s.pull(ol.data(),orr.data(),480);
    }
    return s.status().underflowFrames>0&&s.status().overflowFrames==0&&s.targetMs()==100.
        &&ol[0]>.23f&&orr[0]<-.23f;
}
// CEF capture-time PTS (not worker interarrival); a missing callback and
// an actual mailbox drop both mark the following accepted packet. Small
// integer-ms jitter and epoch changes do not invent missing audio.
static bool timelineDetectsLoss(){
    using armix::browser::BrowserPcmTimeline;
    BrowserPcmTimeline t;
    t.capture(3,480,1000);t.capture(3,480,1008);t.capture(3,480,1020);
    if(t.pendingFrames)return false;
    t.capture(3,480,1040);
    if(t.pendingFrames!=480)return false;
    t.lost(480);if(t.pendingFrames!=960)return false;
    t.published();t.capture(3,480,1050);
    if(t.pendingFrames)return false;
    t.capture(3,480,4);t.capture(3,480,14);
    if(t.pendingFrames)return false;
    t.capture(5,480,5000);
    return t.pendingFrames==0;
}
// Reproduce the precise previously silent failure: a real 10ms packet is
// absent, neither FIFO underflows nor clips, yet the waveform seam clicks.
// Corrected packet carries its exact gap; no new latency on normal packets.
static bool lossSeamIsConcealed(){
    const auto run=[](int rate,bool drop,bool repair){
        BrowserPcmSource src;
        const int period=rate/100;
        if(!src.prepare(rate,period))return -1.;
        src.start(2,48000);
        std::array<float,480> l{},r{};
        std::array<float,960> ol{},orr{};
        const float* pcm[]={l.data(),r.data()};
        double largest=0.;float prevL=0.f,prevR=0.f;
        for(int b=0;b<400;++b){
            for(int i=0;i<480;++i){
                const double t=double(b*480+i)/48000.;
                l[i]=float(.3*std::cos(2*std::numbers::pi*150*t));
                r[i]=float(.2*std::cos(2*std::numbers::pi*250*t));
            }
            if(!(drop&&b==180)){
                if(src.admitPacket(pcm,480,drop&&repair&&b==181?480u:0u)!=
                   BrowserPcmSource::PacketAdmission::Accepted)return -1.;
            }
            src.pull(ol.data(),orr.data(),period);
            for(int i=0;i<period;++i){
                if(!std::isfinite(ol[i])||!std::isfinite(orr[i])||
                   std::abs(ol[i])>=1.f||std::abs(orr[i])>=1.f)return -1.;
                if(b>30)largest=std::max({largest,double(std::abs(ol[i]-prevL)),
                    double(std::abs(orr[i]-prevR))});
                prevL=ol[i];prevR=orr[i];
            }
        }
        const auto st=src.status();const auto ct=src.continuityStatus();
        if(st.overflowFrames||st.underflowFrames||src.targetMs()!=100.)return -1.;
        if(drop&&repair){
            if(ct.gaps!=1||ct.missingFrames!=480||ct.concealedFrames!=480)return -1.;
        }else if(ct.gaps||ct.concealedFrames)return -1.;
        return largest;
    };
    for(int rate:{44100,48000,96000}){
        const auto baseline=run(rate,false,false),broken=run(rate,true,false),fixed=run(rate,true,true);
        std::printf("Browser %d Hz lost 10 ms, max adjacent stereo sample step: steady=%.6f old=%.6f new=%.6f\n",rate,baseline,broken,fixed);
        if(!(baseline>0&&baseline<.02&&broken>.2&&fixed>=0&&fixed<.03&&fixed<broken*.1))return false;
    }
    return true;
}
static bool gapAdmissionRemainsAtomic(){
    BrowserPcmSource s;if(!s.prepare(48000,480))return false;s.start(2,48000);
    std::array<float,480> l{},r{},ol{},orr{};l.fill(.3f);r.fill(-.2f);
    const float* pcm[]={l.data(),r.data()};
    s.pull(ol.data(),orr.data(),480);
    for(int i=0;i<33;++i)if(!s.tryPushPacket(pcm,480))return false;
    const auto before=s.status();
    if(s.admitPacket(pcm,480,480)!=BrowserPcmSource::PacketAdmission::Backpressure)return false;
    if(s.continuityStatus().gaps||s.status().pushedFrames!=before.pushedFrames)return false;
    s.pull(ol.data(),orr.data(),480);
    if(s.admitPacket(pcm,480,480)!=BrowserPcmSource::PacketAdmission::Accepted)return false;
    if(s.continuityStatus().concealedFrames!=480)return false;
    // Oversized gap must remain bounded; old queue is not extended by seconds.
    s.stop();s.start(2,48000);s.pull(ol.data(),orr.data(),480);
    if(!s.tryPushPacket(pcm,480))return false;
    if(s.admitPacket(pcm,480,48000)!=BrowserPcmSource::PacketAdmission::Accepted)return false;
    return s.continuityStatus().concealedFrames==480+BrowserPcmSource::maxConcealFrames;
}
// Capture callback PTS and mailbox backpressure can remain normal while
// a receiver scheduling stall starves the render path. The existing CEF
// governor must see that evidence without falsely triggering on priming.
static bool renderStarvationSignalsPressure(){
    BrowserPcmSource source;
    if(!source.prepare(48000,480))return false;
    source.start(2,48000);
    armix::browser::BrowserRenderPressure feedback;
    armix::browser::BrowserAudioFirstPolicy policy;
    std::array<float,480> l{},r{},ol{},orr{};
    l.fill(.1f);r.fill(-.1f);
    const float* pcm[]={l.data(),r.data()};
    bool pressure=false;
    for(int block=0;block<40;++block){
        if(!source.tryPushPacket(pcm,480))return false;
        source.pull(ol.data(),orr.data(),480);
        pressure|=feedback.observe(1,source.status().underflowFrames,true);
    }
    if(pressure||source.status().primingFrames==0||source.status().underflowFrames!=0)return false;
    // Withhold receiver transfers, not capture packets; no PTS/backlog hint.
    for(int block=0;block<20;++block)source.pull(ol.data(),orr.data(),480);
    const auto missing=source.status().underflowFrames;
    if(missing==0||!feedback.observe(1,missing,true))return false;
    if(policy.update(1000,1000,true)!=15||feedback.observe(1,missing,true))return false;
    if(policy.update(6000,1000,true)!=30)return false;
    // Stop/mute/restart/counter reset: never reuse stale underflow evidence.
    if(feedback.observe(1,missing+1,false)||feedback.observe(3,missing+1,true)||
       feedback.observe(3,0,true)||!feedback.observe(3,1,true))return false;
    feedback.reset();
    return !feedback.observe(3,5,true);
}
static bool pressureOnlyReducesPaint(){
    armix::browser::BrowserAudioFirstPolicy policy;
    if(policy.update(1000,0,true)!=0||policy.fps()!=30)return false;
    if(policy.update(1100,1100,true)!=15||policy.update(1120,1100,true)!=0)return false;
    if(policy.update(5999,4000,true)!=0||policy.fps()!=15)return false;
    if(policy.update(9000,4000,true)!=30||policy.update(9010,10000,true)!=0)return false;
    if(policy.update(10001,10000,true)!=15||policy.update(10002,10000,false)!=30)return false;
    return policy.fps()==30;
}
#if defined(_WIN32)
// Actual mailbox consumer path: do not retire the head on backpressure.
static bool mailboxRetainsStereoPacket(){
    using Mail=armix::browser::BrowserPcmMailbox;
    Mail mailbox;mailbox.initialize();
    BrowserPcmSource s;if(!s.prepare(48000,480))return false;
    LONG64 observed=0;mailbox.transition(true);mailbox.pump(s,observed);
    std::array<float,480> l{},r{},ol{},orr{};l.fill(.25f);r.fill(-.25f);
    const float* pcm[]={l.data(),r.data()};
    s.pull(ol.data(),orr.data(),480);
    for(int i=0;i<34;++i)if(!s.tryPushPacket(pcm,480))return false;
    if(mailbox.push(pcm,480)!=480)return false;
    const auto head=Mail::load(mailbox.read);
    if(mailbox.pump(s,observed)!=0||Mail::load(mailbox.read)!=head||
       s.status().overflowFrames!=0)return false;
    s.pull(ol.data(),orr.data(),480);
    if(mailbox.pump(s,observed)!=480||Mail::load(mailbox.read)!=head+1||
       s.status().overflowFrames!=0)return false;
    if(mailbox.push(pcm,480)!=480)return false;
    mailbox.transition(false);
    return mailbox.pump(s,observed)==0&&Mail::load(mailbox.read)==Mail::load(mailbox.write);
}
static bool mailboxTimelineAndLegacy(){
    using Mail=armix::browser::BrowserPcmMailbox;
    Mail mailbox;mailbox.initialize();mailbox.transition(true);
    std::array<float,480> l{},r{},ol{},orr{};l.fill(.3f);r.fill(-.2f);
    const float* pcm[]={l.data(),r.data()};
    BrowserPcmSource s;if(!s.prepare(48000,480))return false;
    LONG64 observed=0;mailbox.pump(s,observed);s.pull(ol.data(),orr.data(),480);
    // Legacy mapping never advertises the capability. Even nonzero old
    // packet padding must not be interpreted as a gap.
    auto& legacy=mailbox.packets[0];legacy.generation=Mail::load(mailbox.stream);legacy.frames=480;
    legacy.gapBeforeFrames=0xffffffffu;
    InterlockedExchange64(&mailbox.write,1);
    if(mailbox.pump(s,observed)!=480||s.continuityStatus().gaps)return false;
    if(mailbox.push(pcm,480,1000)!=480||mailbox.pump(s,observed)!=480)return false;
    if(mailbox.push(pcm,480,1020)!=480||mailbox.pump(s,observed)!=480)return false;
    if(s.continuityStatus().missingFrames!=480)return false;
    // A saturated mailbox retires no payload; next admitted packet carries
    // the exact discarded tail, even for a producer with no PTS.
    Mail full;full.initialize();full.transition(true);
    for(unsigned i=0;i<Mail::slots;++i)if(full.push(pcm,480)!=480)return false;
    if(full.push(pcm,480)!=0||Mail::load(full.dropped)!=480)return false;
    InterlockedExchange64(&full.read,1);
    if(full.push(pcm,480)!=480||full.packets[0].gapBeforeFrames!=480)return false;
    return true;
}
// Actual Windows named auto-reset event and the production receiver.
// New peers signal after publication; suppressing the signal deliberately
// proves the watchdog still services the packet. No CEF or device required.
static bool notificationAndWatchdog(){
    using Mail=armix::browser::BrowserPcmMailbox;
    using Mapping=armix::browser::BrowserPcmMapping;
    const std::wstring name=L"Local\\ArSonMix.PCM.test."+std::to_wstring(GetCurrentProcessId())+
        L"."+std::to_wstring(GetTickCount64());
    Mapping owner,producer;
    if(!owner.create(name.c_str())||!producer.open(name.c_str())||
       !owner.readyEvent()||!producer.readyEvent())return false;
    if(Mail::load(owner.get()->notificationMagic)!=Mail::notificationHostSignature)return false;
    if(!SetEvent(producer.readyEvent())||WaitForSingleObject(owner.readyEvent(),50)!=WAIT_OBJECT_0||
       WaitForSingleObject(owner.readyEvent(),0)!=WAIT_TIMEOUT)return false;

    armix::browser::BrowserEngineIngress ingress;
    if(!ingress.prepareDevice(48000,480)||!ingress.attach(name.c_str(),GetCurrentProcess()))return false;
    auto* box=producer.get();
    InterlockedExchange64(&box->notificationMagic,Mail::notificationSignature);
    box->transition(true);SetEvent(producer.readyEvent());
    const auto until=[&](auto pred){
        for(int i=0;i<200;++i){if(pred())return true;Sleep(5);}
        return false;
    };
    if(!until([&]{return ingress.diagnostic().notificationActive;}))return false;
    std::array<float,480> l{},r{};l.fill(.25f);r.fill(-.25f);const float* pcm[]={l.data(),r.data()};
    // One coalesced wake carries a short producer burst without drops.
    for(int i=0;i<8;++i)if(box->push(pcm,480)!=480)return false;
    if(!SetEvent(producer.readyEvent())||
       !until([&]{return ingress.transferredFrames()==3840;}))return false;
    if(box->push(pcm,480)!=480||!until([&]{return ingress.transferredFrames()==4320;}))return false;
    // Legacy mode: event exists but producer does not advertise signalling.
    InterlockedExchange64(&box->notificationMagic,Mail::notificationHostSignature);
    if(box->push(pcm,480)!=480||!until([&]{return ingress.transferredFrames()==4800;}))return false;
    const auto diag=ingress.diagnostic();
    if(diag.ipcDropped||diag.fifo.overflowFrames||diag.notificationActive)return false;
    ingress.detach();
    return true;
}
static bool capturePriorityIsThreadLocal(){
    const auto processPriority=GetPriorityClass(GetCurrentProcess());
    LONG64 reported=0;int observed=0;
    std::thread test([&]{
        reported=armix::browser::raiseBrowserCaptureThreadPriority();
        observed=GetThreadPriority(GetCurrentThread());
    });test.join();
    std::printf("Capture priority attempt: result=%lld observed=%d\n",
        static_cast<long long>(reported),observed);
    return processPriority==GetPriorityClass(GetCurrentProcess())&&
        (reported==-1||(reported==1&&observed!=THREAD_PRIORITY_ERROR_RETURN&&observed>=THREAD_PRIORITY_ABOVE_NORMAL));
}
#endif
// Virtual-time soak reproduces prolonged receiver jitter and clock drift
// without accessing YouTube or adding a mandatory long CI job.
static bool longReceiverClockSoak(){
    constexpr int durationSeconds=1200;
    for(int rate:{44100,48000,96000}){
        BrowserPcmSource source;
        const int quantum=rate==96000?256:128;
        if(!source.prepare(rate,quantum))return false;
        source.start(2,48000);
        std::array<float,480> l{},r{};
        l.fill(.25f);r.fill(-.25f);
        std::array<float,256> ol{},orr{};
        const float* pcm[]={l.data(),r.data()};
        double next=0.;
        std::uint64_t low=0,packets=0,baseline=0,overflow=0;
        for(std::int64_t frame=0;frame<std::int64_t(rate)*durationSeconds;frame+=quantum){
            const double ms=1000.*frame/rate;
            const auto interval=static_cast<std::int64_t>(ms)%17000;
            // Alternate +/-150 ppm each minute; suspend receiver delivery
            // for 60 ms every 17 seconds, then admit the backlog in order.
            const bool stall=interval>=8000&&interval<8060;
            if(!stall)while(next<=ms){
                if(source.admitPacket(pcm,480)!=BrowserPcmSource::PacketAdmission::Accepted)return false;
                next+=10.*(1.+(static_cast<std::int64_t>(ms)/60000%2?-.00015:.00015));++packets;
            }
            source.pull(ol.data(),orr.data(),quantum);
            if(ms<250){baseline=source.status().underflowFrames;overflow=source.status().overflowFrames;}
            else for(int i=0;i<quantum;++i)
                if(!std::isfinite(ol[i])||!std::isfinite(orr[i])||
                    std::abs(ol[i]-.25f)>.02f||std::abs(orr[i]+.25f)>.02f)++low;
        }
        const auto s=source.status();
        std::printf("%d Hz: 20 min virtual, packets=%llu low samples=%llu underflow=%llu overflow=%llu fill=%llu\n",
            rate,static_cast<unsigned long long>(packets),static_cast<unsigned long long>(low),
            static_cast<unsigned long long>(s.underflowFrames-baseline),
            static_cast<unsigned long long>(s.overflowFrames-overflow),
            static_cast<unsigned long long>(s.fillFrames));
        if(low||s.underflowFrames!=baseline||s.overflowFrames!=overflow)return false;
    }
    return true;
}
int main(int argc,char** argv){
    if(argc==2&&std::string_view(argv[1])=="--long-soak")return longReceiverClockSoak()?0:1;
    const bool generation=generationBoundaryKeepsFreshPcm()&&generationWriteCeilingFencesRender();
    const bool steady=run(44100)&&run(48000)&&run(96000);
    const bool a=recoverJitter(44100,128),b=recoverJitter(48000,128),c=recoverJitter(96000,256);
    // The field report uses Windows Audio at a 10 ms / 480-frame quantum.
    const bool field=recoverJitter(48000,480);
    // Eight withheld packets give a 90 ms between-pump interval, above the
    // reported 81.02 ms stall. Check the actual stereo PCM, not just counters.
    const bool fieldLong=recoverJitter(48000,480,80);
    const bool adaptive=recoverBeyondInitialReserve(),packet=packetAdmissionIsAtomic(),pause=idlePauseDoesNotLearn();
    const bool gradual=recoverGradualCatchupOverTime(44100)&&recoverGradualCatchupOverTime(48000)&&recoverGradualCatchupOverTime(96000);
    std::printf("adaptive=%d atomic_packet=%d pause=%d\n", adaptive, packet, pause);
    #if defined(_WIN32)
    armix::browser::BrowserEngineIngress ingress;
    const auto diag=ingress.diagnostic();
    const bool mailbox=mailboxRetainsStereoPacket()&&mailboxTimelineAndLegacy()&&!diag.continuityMetadata&&
        notificationAndWatchdog()&&capturePriorityIsThreadLocal();
#else
    const bool mailbox=true; // actual Win32 mailbox exercised in companion lane
#endif
    const bool timeline=timelineDetectsLoss(),seam=lossSeamIsConcealed(),gapAtomic=gapAdmissionRemainsAtomic();
    std::printf("timeline=%d seam=%d gap_atomic=%d\n",timeline,seam,gapAtomic);
    const bool visual=pressureOnlyReducesPaint()&&renderStarvationSignalsPressure();
    std::printf("audio-first visual governor=%d\n",visual);
    return generation&&steady&&a&&b&&c&&field&&fieldLong&&adaptive&&gradual&&packet&&pause&&mailbox&&timeline&&seam&&gapAtomic&&visual?0:1;
}



