// SPDX-License-Identifier: AGPL-3.0-only
#include "dsp/Engine.h"
#include <chrono>
#include <bit>
#include <iomanip>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>
#include <numeric>
#include <new>

// Instrument ordinary C++ heap allocation on the audio-owner thread.
// The DSP source also contains no direct malloc or over-aligned allocation.
static thread_local bool trackAudioAllocations=false;
static thread_local unsigned audioAllocations=0;
#if defined(__GNUC__) || defined(__clang__)
#define RAPPSON_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define RAPPSON_NOINLINE __declspec(noinline)
#else
#define RAPPSON_NOINLINE
#endif
RAPPSON_NOINLINE void* operator new(std::size_t n){
    if(trackAudioAllocations)++audioAllocations;
    if(auto* p=std::malloc(n?n:1))return p;
    throw std::bad_alloc();
}
RAPPSON_NOINLINE void* operator new[](std::size_t n){return ::operator new(n);}
RAPPSON_NOINLINE void operator delete(void* p)noexcept{std::free(p);}
RAPPSON_NOINLINE void operator delete[](void* p)noexcept{std::free(p);}
RAPPSON_NOINLINE void operator delete(void* p,std::size_t)noexcept{std::free(p);}
RAPPSON_NOINLINE void operator delete[](void* p,std::size_t)noexcept{std::free(p);}

using namespace rappson;
using namespace rappson::dsp;
static void require(bool ok,const char* reason){
    if(!ok){std::cerr<<"PERF_FAIL "<<reason<<std::endl;std::exit(1);}
}
static void hashFloat(std::uint64_t& hash,float x){
    hash^=std::bit_cast<std::uint32_t>(x);hash*=1099511628211ULL;
}
static void run(double rate,Engine::LatencyMode mode,Engine::QualityMode quality,int block){
    auto e=std::make_unique<Engine>();require(e->prepare(rate,mode,quality),"prepare");
    EnginePort port;auto s=port.capture();
    auto put=[&](Param p,float x){s[index(p)]=sanitize(p,x);};
    put(Param::scale,2);put(Param::input,3);put(Param::tune,1);put(Param::fxOn,1);
    put(Param::humanize,70);put(Param::retune,0);put(Param::play,0);
    for(unsigned i=0;i<7;++i)put(offset(Param::fx0,i),1);
    for(unsigned i=0;i<4;++i)put(offset(Param::mix0,i),70);
    put(Param::fxX0,7);put(Param::fxY0,75);put(Param::fxX2,30);
    put(Param::fxX3,55);put(Param::fxX4,65);put(Param::fxX5,80);put(Param::fxX6,11);
    port.restore(s);e->setParameters(s);
    const auto count=static_cast<unsigned>(rate);
    std::vector<float> l(count),r(count);
    double phase=0;std::uint32_t noise=17;
    for(unsigned i=0;i<count;++i){
        const double t=i/rate;
        const double hz=t<.2?220.:t<.4?82.:t<.7?330.:440.;
        phase+=2.*pi*hz*std::exp2(.3*std::sin(2.*pi*5.*t)/12.)/rate;
        noise=noise*1664525u+1013904223u;
        l[i]=t<.04||t>.96?0.f:t>.4&&t<.48?.05f*static_cast<float>(static_cast<int>(noise>>16)-32768)/32768.f:
            .13f*std::sin(phase)+.18f*std::sin(2.*phase)+.04f*std::sin(3.*phase);
        r[i]=.83f*l[i];
    }
    std::vector<double> timings;timings.reserve(count/static_cast<unsigned>(block)+8);
    audioAllocations=0;double sum=0,worst=0;unsigned misses=0;
    // Sample-indexed automation: identical input and parameter events for each partition.
    unsigned at=0;const unsigned event=count/2;
    while(at<count){
        if(at==event){put(Param::fxY0,150);put(Param::formant,0);put(Param::fxX0,-5);port.restore(s);}
        const unsigned end=at<event?event:count;
        const unsigned n=std::min(static_cast<unsigned>(block),end-at);
        const auto begin=std::chrono::steady_clock::now();
        trackAudioAllocations=true;
        e->process(l.data()+at,r.data()+at,static_cast<int>(n),port.mailbox());
        trackAudioAllocations=false;
        const double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-begin).count();
        const double ratio=us*rate/(1.e6*n);
        timings.push_back(ratio);sum+=us;worst=std::max(worst,us);if(ratio>1.)++misses;
        at+=n;
    }
    require(audioAllocations==0,"ordinary C++ allocations on audio owner");
    std::uint64_t hash=14695981039346656037ULL;
    for(unsigned i=0;i<count;++i){
        require(std::isfinite(l[i])&&std::isfinite(r[i])&&std::abs(l[i])<=8.f&&std::abs(r[i])<=8.f,"finite bounded stereo");
        hashFloat(hash,l[i]);hashFloat(hash,r[i]);
    }
    std::sort(timings.begin(),timings.end());
    auto percentile=[&](double q){return timings[static_cast<std::size_t>(std::ceil(q*timings.size()))-1];};
    std::cout<<static_cast<int>(rate)<<','<<static_cast<int>(mode)<<','<<static_cast<int>(quality)<<','<<block<<','
             <<e->latencySamples()<<','<<std::hex<<hash<<std::dec<<','<<audioAllocations<<','<<e->preparedStorageBytes()<<','
             <<sum/1.e6<<','<<percentile(.95)<<','<<percentile(.99)<<','<<percentile(.999)<<','<<timings.back()<<','<<worst<<','<<misses<<','<<timings.size()<<'\n';
}
int main(){
    std::cout<<std::setprecision(10)<<"rate,mode,quality,block,latency,pcm_hash,allocations,storage_bytes,realtime_fraction,p95_budget,p99_budget,p999_budget,max_budget,max_us,deadline_misses,callbacks\n";
    for(double rate:{32000.,44100.,48000.,88200.,96000.,176400.,192000.})
        for(auto mode:{Engine::LatencyMode::fast12,Engine::LatencyMode::live20,Engine::LatencyMode::balanced32,Engine::LatencyMode::creative48})
            for(auto quality:{Engine::QualityMode::legacy,Engine::QualityMode::advanced})
                for(int block:{32,64,257})run(rate,mode,quality,block);
}
