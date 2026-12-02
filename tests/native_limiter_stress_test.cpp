// SPDX-License-Identifier: AGPL-3.0-only
#include "engine/builtin_fx/LimiterCore.h"
#include "engine/builtin_fx/FxSpsc.h"
#include "engine/dsp/NativeProgramLoudness.h"
#include <array>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <random>
#include <thread>
using namespace armix::builtin_fx;
using namespace armix::builtin_fx::limiter;
static void check(bool ok,const char* what){if(!ok){std::cerr<<"FAIL "<<what<<'\n';std::abort();}}
int main(){
    constexpr unsigned block=480, rate=48000, blocks=180000; // 30 min accelerated PCM
    Core core;auto p=Prepared::make({},rate);check(p&&core.prepare(*p),"prepare");
    armix::dsp::NativeProgramLoudness meter;check(meter.prepare(rate,2,1),"meter prepare");
    std::array<float,block> l{},r{},rawL{},rawR{};
    std::mt19937 rng(20261130);std::uniform_real_distribution<float> signal(-2,2);
    std::uint64_t gaps=0,frames=0;bool previouslyMeasured=false;
    auto start=std::chrono::steady_clock::now();
    for(unsigned b=0;b<blocks;++b){
        if(b%37==0){
            auto settings=presets[rng()%presets.size()].settings;
            settings.gainDb=static_cast<float>(int(rng()%31)-12);
            settings.ceilingDb=-static_cast<float>(rng()%25);
            p=Prepared::make(settings,rate);check(p&&core.apply(*p),"random edit");
        }
        for(unsigned i=0;i<block;++i){l[i]=signal(rng);r[i]=signal(rng);}
        if(b%997==0){l[5]=NAN;r[7]=INFINITY;}
        core.process(l.data(),r.data(),block);
        const double ceiling=core.effectiveCeiling();
        for(unsigned i=0;i<block;++i)check(std::isfinite(l[i])&&std::isfinite(r[i])&&std::abs(l[i])<=ceiling&&std::abs(r[i])<=ceiling,"long PCM bound");
        // Demand windows/gaps simulate worker subscription discontinuity,
        // never feed analysis back into the DSP. 10s every minute analyzed.
        const bool measured=b%6000<1000;
        if(measured){rawL=l;rawR=r;check(meter.process(l.data(),r.data(),block,frames),"analysis process");check(rawL==l&&rawR==r,"analysis PCM unchanged");
            if(!previouslyMeasured&&b!=0){++gaps;check(meter.read().gaps==gaps,"gap count");}}
        previouslyMeasured=measured;frames+=block;
    }
    // Existing transport, actual two-thread pressure with ordered full queue
    // rejection. No new production queue implementation.
    FxSpsc<std::uint64_t,32> q;
    for(unsigned i=0;i<32;++i)check(q.push(i),"fill");
    check(!q.push(32),"saturated rejection");
    for(unsigned i=0;i<32;++i){std::uint64_t v=99;check(q.pop(v)&&v==i,"FIFO");}
    std::uint64_t v=0;check(!q.pop(v),"empty");
    constexpr std::uint64_t count=1000000;
    std::thread producer([&]{for(std::uint64_t i=0;i<count;++i)while(!q.push(i))std::this_thread::yield();});
    for(std::uint64_t i=0;i<count;++i){while(!q.pop(v))std::this_thread::yield();check(v==i,"thread FIFO");}
    producer.join();check(q.empty(),"drained");
    const auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    std::cout<<"PASS frames="<<frames<<" audio_seconds="<<double(frames)/rate<<" measurement_gaps="<<gaps<<" SPSC_items="<<count<<" elapsed_seconds="<<seconds<<'\n';
}
