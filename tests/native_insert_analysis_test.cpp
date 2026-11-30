// SPDX-License-Identifier: AGPL-3.0-only
#include "engine/dsp/NativeMasterAnalysisTap.h"
#include <cstdlib>
#include <iostream>
#include <vector>
using namespace armix::dsp;
static void check(bool ok,const char* msg){if(!ok){std::cerr<<"FAIL "<<msg<<'\n';std::abort();}}
int main(){
    using Slot=NativeInsertAnalysisSlot;
    auto slot=std::make_unique<Slot>();
    int a=0,b=0;
    check(!slot->claim(&a),"worker unavailable");
    slot->setWorkerAvailable(true);slot->prepare(48000);
    check(slot->claim(&a)&&slot->claim(&a)&&!slot->claim(&b),"one admitted source, idempotent claim");
    const auto now=Slot::Clock::now();
    std::vector<float> pcm(Slot::capacity*256+128,.2f);
    slot->publish(&b,pcm.data(),pcm.data(),480);check(slot->read(&a).pendingBlocks==0,"wrong owner ignored");
    slot->publish(&a,pcm.data(),pcm.data(),static_cast<int>(pcm.size()));
    check(slot->read(&a).state==Slot::State::gap&&slot->read(&a).droppedFrames==128,"queue gap visible immediately");
    while(slot->service(now)){}
    slot->service(now+std::chrono::milliseconds(30));
    check(slot->read(&a).state==Slot::State::gap,"old PCM cannot clear dropped span");
    slot->publish(&a,pcm.data(),pcm.data(),480);
    slot->service(now+std::chrono::milliseconds(60));
    auto read=slot->read(&a);
    check(read.state==Slot::State::measured&&read.frames==480&&!read.integratedValid&&read.gaps==1,"new segment after gap");
    slot->discontinuity(&a);check(slot->read(&a).state==Slot::State::gap,"bypass invalidates");
    slot->publish(&a,pcm.data(),pcm.data(),480);slot->service(now+std::chrono::milliseconds(90));
    check(slot->read(&a).frames==480,"bypass gap restarted");
    check(slot->reset(&a),"reset");check(slot->read(&a).state!=Slot::State::measured,"no stale epoch");
    slot->release(&a);check(slot->claim(&b),"released admission");
    slot->publish(&a,pcm.data(),pcm.data(),480);slot->service(now+std::chrono::milliseconds(120));
    check(slot->read(&a).state==Slot::State::unavailable&&slot->read(&b).state==Slot::State::warming,"stale owner isolation");
    slot->prepare(44100);slot->publish(&b,pcm.data(),pcm.data(),480);slot->service(now+std::chrono::milliseconds(150));
    check(slot->read(&b).supported&&slot->read(&b).frames==480,"rate epoch restart");
    slot->prepare(32000);check(slot->read(&b).state==Slot::State::unavailable,"unsupported rate");
    // Actual existing shared worker: main and insert simultaneously; verify
    // same post-insert PCM as independent canonical analyzer.
    NativeMasterAnalysisTap tap;tap.prepare(48000);
    auto shared=tap.insertAnalysis();check(bool(shared),"shared service allocation");
    const auto until=Slot::Clock::now()+std::chrono::seconds(2);
    while(!shared->claim(&a)&&Slot::Clock::now()<until)std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(shared->claim(&a),"shared worker claim");
    NativeProgramLoudness reference;reference.prepare(48000,2,1);
    std::array<float,480> l{},r{};const float* channels[]{l.data(),r.data()};
    std::uint64_t frames=0;
    for(unsigned block=0;block<320;++block){
        for(unsigned i=0;i<480;++i){l[i]=static_cast<float>(.1*std::sin(2*3.141592653589793*997*(frames+i)/48000.));r[i]=l[i]*.5f;}
        reference.process(l.data(),r.data(),480,frames);
        {NativeInsertAnalysisScope scope(shared.get());NativeInsertAnalysisScope::publish(&a,l.data(),r.data(),480);}
        tap.publish(channels,2,480);frames+=480;
        if(block%8==0)std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
    auto deadline=Slot::Clock::now()+std::chrono::seconds(3);read=shared->read(&a);
    auto main=tap.read();
    while((read.frames!=frames||main.processedFrames!=frames)&&Slot::Clock::now()<deadline){std::this_thread::sleep_for(std::chrono::milliseconds(2));read=shared->read(&a);main=tap.read();}
    const auto expected=reference.read();
    check(read.frames==frames&&read.droppedFrames==0&&read.integratedValid&&read.truePeakValid,"shared worker coverage");
    check(read.integrated==expected.integrated&&read.truePeak==expected.truePeak,"canonical insert PCM parity");
    check(main.integratedValid&&main.processedFrames==frames&&main.droppedFramesLifetime==0,"MAIN preserved concurrently");
    std::cout<<"PASS admission/overflow/reset/bypass/rate/identity + shared worker PCM parity; slot_bytes="<<sizeof(Slot)<<" frames="<<frames<<" drops="<<read.droppedFrames<<'\n';
}
