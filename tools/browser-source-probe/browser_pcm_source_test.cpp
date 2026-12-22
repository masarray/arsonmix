// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/browser/BrowserPcmSource.h"
#include "stereo_probe.h"
#if defined(_WIN32)
#include "../../engine/browser/BrowserPcmMailboxWin.h"
#endif
#include <array>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <cstdio>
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
#endif
int main(){
    const bool steady=run(44100)&&run(48000)&&run(96000);
    const bool a=recoverJitter(44100,128),b=recoverJitter(48000,128),c=recoverJitter(96000,256);
    // The field report uses Windows Audio at a 10 ms / 480-frame quantum.
    const bool field=recoverJitter(48000,480);
    // Eight withheld packets give a 90 ms between-pump interval, above the
    // reported 81.02 ms stall. Check the actual stereo PCM, not just counters.
    const bool fieldLong=recoverJitter(48000,480,80);
    const bool adaptive=recoverBeyondInitialReserve(),packet=packetAdmissionIsAtomic(),pause=idlePauseDoesNotLearn();
    std::printf("adaptive=%d atomic_packet=%d pause=%d\n", adaptive, packet, pause);
    #if defined(_WIN32)
    const bool mailbox=mailboxRetainsStereoPacket();
#else
    const bool mailbox=true; // actual Win32 mailbox exercised in companion lane
#endif
    return steady&&a&&b&&c&&field&&fieldLong&&adaptive&&packet&&pause&&mailbox?0:1;
}


