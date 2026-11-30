// SPDX-License-Identifier: AGPL-3.0-only
#include "engine/dsp/NativeMasterAnalysisTap.h"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace armix::dsp;
using Clock=std::chrono::steady_clock;
static void check(bool ok,const char* s){if(!ok){std::cerr<<"FAIL "<<s<<'\n';std::abort();}}
int main(){
    NativeMasterAnalysisTap tap;tap.prepare(48000);
    auto slot=tap.insertAnalysis();check(bool(slot),"allocated");
    int a=0,b=0;
    auto deadline=Clock::now()+std::chrono::seconds(10);
    while(!slot->claim(&a)&&Clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    check(slot->claim(&a),"worker available");
    std::atomic<bool> stop{false};
    std::atomic<unsigned> callbacks{0};
    std::thread producer([&]{
        std::array<float,128> x{};x.fill(.125f);
        while(!stop.load(std::memory_order_acquire)){
            slot->publish(&a,x.data(),x.data(),128);
            slot->publish(&b,x.data(),x.data(),128);
            callbacks.fetch_add(1,std::memory_order_relaxed);
            std::this_thread::sleep_for(std::chrono::microseconds(500));
        }
    });
    for(int i=0;i<200;++i){
        slot->release(&a);check(slot->claim(&b),"b claim");
        slot->reset(&b);(void)slot->read(&b);
        std::this_thread::sleep_for(std::chrono::microseconds(200));
        slot->release(&b);check(slot->claim(&a),"a claim");
        (void)slot->read(&a);
    }
    stop.store(true,std::memory_order_release);producer.join();
    check(callbacks.load()>0,"concurrent callbacks");
    // Saturation is deliberately tested separately in normal/ASan/UBSan
    // regression. Here wait OUTSIDE audio publication for worker capacity:
    // TSan makes the accelerated 8-block bursts much slower to consume.
    slot->release(&a);check(slot->claim(&b),"fresh scope");
    deadline=Clock::now()+std::chrono::seconds(10);
    while(slot->read(&b).pendingBlocks&&Clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    check(slot->read(&b).pendingBlocks==0,"drained old epochs");
    const auto initialDrops=slot->read(&b).droppedFrames;
    NativeProgramLoudness reference;reference.prepare(48000,2,1);
    std::array<float,480> l{},r{};const float* pcm[]{l.data(),r.data()};
    std::uint64_t frame=0;
    for(int block=0;block<320;++block){
        deadline=Clock::now()+std::chrono::seconds(10);
        while((slot->read(&b).pendingBlocks>8||tap.read().pendingBlocks>8)&&Clock::now()<deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        check(slot->read(&b).pendingBlocks<=8&&tap.read().pendingBlocks<=8,"instrumented worker progress");
        for(unsigned i=0;i<l.size();++i){l[i]=static_cast<float>(.1*std::sin((frame+i)*.13));r[i]=l[i]*.5f;}
        reference.process(l.data(),r.data(),480,frame);
        slot->publish(&b,l.data(),r.data(),480);tap.publish(pcm,2,480);frame+=480;
    }
    deadline=Clock::now()+std::chrono::seconds(10);
    auto v=slot->read(&b);auto main=tap.read();
    while((v.frames!=frame||main.processedFrames!=frame)&&Clock::now()<deadline){
        std::this_thread::sleep_for(std::chrono::milliseconds(1));v=slot->read(&b);main=tap.read();
    }
    const auto ref=reference.read();
    std::cout<<"frames="<<v.frames<<" expected="<<frame<<" main_frames="<<main.processedFrames<<" insert_drops_delta="<<v.droppedFrames-initialDrops<<" main_drops="<<main.droppedFramesLifetime<<" concurrent_callbacks="<<callbacks.load()<<'\n';
    check(v.frames==frame&&main.processedFrames==frame&&v.droppedFrames==initialDrops&&main.droppedFramesLifetime==0,"continuous segment coverage");
    check(v.integratedValid&&v.truePeakValid&&v.integrated==ref.integrated&&v.truePeak==ref.truePeak,"PCM parity");
    std::cout<<"PASS instrumented shared worker and 200 concurrent admission transitions\n";
}
