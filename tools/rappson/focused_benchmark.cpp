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
struct Result {
    std::uint64_t hash=0;std::size_t storage=0;unsigned latency=0,misses=0,allocs=0;
    double cpu=0,p50=0,p99=0,p999=0;
    std::vector<float> l,r;
};
static Snapshot initial(){
    PreviewPort p;p.write(Param::fxOn,0);p.write(Param::play,0);p.write(Param::scale,2);
    p.write(Param::input,3);p.write(Param::tune,1);p.write(Param::formant,1);
    p.write(Param::humanize,70);p.write(Param::retune,3);p.write(Param::mix,100);p.write(Param::output,0);
    return p.capture();
}
template<class E> static Result run(double rate,LatencyMode mode,QualityMode quality,int block,
        const std::vector<float>& sourceL,const std::vector<float>& sourceR){
    auto e=std::make_unique<E>();require(e->prepare(rate,mode,quality),"prepare");
    auto s=initial();require(e->trySetParameters(s),"accept tune-only state");
    Result out;out.l=sourceL;out.r=sourceR;out.latency=e->latencySamples();out.storage=e->preparedStorageBytes();
    const auto count=static_cast<unsigned>(out.l.size()),event=count/2;
    std::vector<double> timings;timings.reserve(count/static_cast<unsigned>(block)+8);
    audioAllocations=0;double sum=0;unsigned at=0;
    while(at<count){
        if(at==event){s[index(Param::formant)]=0;s[index(Param::retune)]=12;s[index(Param::humanize)]=24;
            require(e->trySetParameters(s),"accept tune automation");}
        const unsigned end=at<event?event:count,n=std::min(static_cast<unsigned>(block),end-at);
        const auto begin=std::chrono::steady_clock::now();
        trackAudioAllocations=true;
        e->processPrepared(out.l.data()+at,out.r.data()+at,static_cast<int>(n));
        trackAudioAllocations=false;
        const double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-begin).count();
        const double ratio=us*rate/(1.e6*n);timings.push_back(ratio);sum+=us;if(ratio>1.)++out.misses;
        at+=n;
    }
    out.allocs=audioAllocations;require(out.allocs==0,"ordinary C++ allocations on audio owner");
    out.hash=14695981039346656037ULL;
    for(unsigned i=0;i<count;++i){
        require(std::isfinite(out.l[i])&&std::isfinite(out.r[i])&&std::abs(out.l[i])<=8.f&&std::abs(out.r[i])<=8.f,"finite stereo");
        hashFloat(out.hash,out.l[i]==0.f?0.f:out.l[i]);hashFloat(out.hash,out.r[i]==0.f?0.f:out.r[i]);
    }
    std::sort(timings.begin(),timings.end());
    const auto pct=[&](double q){return timings[static_cast<std::size_t>(std::ceil(q*timings.size()))-1];};
    out.cpu=sum*rate/(1.e6*count);out.p50=pct(.50);out.p99=pct(.99);out.p999=pct(.999);return out;
}
static void source(double rate,std::vector<float>& l,std::vector<float>& r){
    const auto n=static_cast<unsigned>(rate);l.resize(n);r.resize(n);
    double phase=0.;std::uint32_t noise=17;
    for(unsigned i=0;i<n;++i){
        const double t=i/rate;
        const double hz=t<.18?110.:t<.34?220.:t<.55?330.:t<.73?440.:660.;
        phase+=2.*pi*hz*std::exp2((.38+.24*std::sin(2.*pi*5.1*t))/12.)/rate;
        noise=noise*1664525u+1013904223u;
        l[i]=t<.04||t>.96?0.f:t>.40&&t<.47?.025f*static_cast<float>(static_cast<int>(noise>>16)-32768)/32768.f:
            static_cast<float>(.18*std::sin(phase)+.10*std::sin(2.*phase+.2)+.04*std::sin(3.*phase+.5));
        r[i]=.83f*l[i];
    }
}
template<class E=FocusedEngine> static void exactBypass(double rate,LatencyMode mode,QualityMode quality){
    auto e=std::make_unique<E>();require(e->prepare(rate,mode,quality),"focused bypass prepare");
    auto s=initial();s[index(Param::bypass)]=1;require(e->trySetParameters(s),"focused bypass state");
    auto invalid=s;invalid[index(Param::fxOn)]=1;require(!e->trySetParameters(invalid),"reject active creative session");
    const unsigned latency=e->latencySamples(),n=latency+257;
    std::vector<float> l(n),r(n);
    l[0]=.75f;r[0]=-.25f;l[13]=-.125f;r[13]=.5f;
    for(unsigned at=0;at<n;at+=64){
        trackAudioAllocations=true;
        e->processPrepared(l.data()+at,r.data()+at,static_cast<int>(std::min(64u,n-at)));
        trackAudioAllocations=false;
    }
    for(unsigned i=0;i<n;++i){
        const float a=i==latency?.75f:i==latency+13?-.125f:0.f;
        const float b=i==latency?-.25f:i==latency+13?.5f:0.f;
        require(l[i]==a&&r[i]==b,"focused exact stereo delayed bypass");
    }
    require(audioAllocations==0,"bypass audio allocations");
}
template<class Reference=MusicalFocusedEngine,class Candidate=HighRegisterFocusedEngine> static int expressiveBenchmark(){
    std::cout<<std::setprecision(10)<<"rate,mode,quality,block,repeat,latency,compat_storage,m6b_storage,final_storage,compat_cpu,m6b_cpu,final_cpu,compat_p99,m6b_p99,final_p99,compat_p999,m6b_p999,final_p999,compat_misses,m6b_misses,final_misses,final_allocs,final_hash\n";
    for(double rate:{32000.,44100.,48000.,88200.,96000.,176400.,192000.}){
        std::vector<float> l,r;source(rate,l,r);
        for(auto mode:{LatencyMode::fast12,LatencyMode::live20,LatencyMode::balanced32,LatencyMode::creative48}){
            // Both preparation qualities must retain exact dry behavior.
            exactBypass<Candidate>(rate,mode,QualityMode::legacy);
            exactBypass<Candidate>(rate,mode,QualityMode::advanced);
            std::uint64_t previous=0;
            for(int block:{32,64,128,256,257}){
                const int repetitions=rate==48000.&&mode==LatencyMode::balanced32&&(block==64||block==128)?5:1;
                for(int repeat=0;repeat<repetitions;++repeat){
                    Result a,b,c;
                    constexpr auto quality=QualityMode::advanced;
                    if(repeat%2){
                        c=run<Candidate>(rate,mode,quality,block,l,r);
                        b=run<Reference>(rate,mode,quality,block,l,r);
                        a=run<Engine>(rate,mode,quality,block,l,r);
                    }else{
                        a=run<Engine>(rate,mode,quality,block,l,r);
                        b=run<Reference>(rate,mode,quality,block,l,r);
                        c=run<Candidate>(rate,mode,quality,block,l,r);
                    }
                    require(c.latency==a.latency&&c.latency==b.latency,"expressive latency unchanged");
                    require(!previous||previous==c.hash,"expressive partition exact");previous=c.hash;
                    require(c.storage<a.storage,"expressive retained storage smaller");
                    std::cout<<static_cast<int>(rate)<<','<<static_cast<int>(mode)<<','<<static_cast<int>(quality)<<','<<block<<','<<repeat<<','<<c.latency<<','<<a.storage<<','<<b.storage<<','<<c.storage<<','<<a.cpu<<','<<b.cpu<<','<<c.cpu<<','<<a.p99<<','<<b.p99<<','<<c.p99<<','<<a.p999<<','<<b.p999<<','<<c.p999<<','<<a.misses<<','<<b.misses<<','<<c.misses<<','<<c.allocs<<','<<std::hex<<c.hash<<std::dec<<std::endl;
                }
            }
        }
    }
    std::cerr<<"EXPRESSIVE_EXACT_BYPASS_PASS cases=56\n";
    return 0;
}
int main(int argc,char** argv){
    if(argc==2&&std::string_view(argv[1])=="--expressive")return expressiveBenchmark();
    if(argc==2&&std::string_view(argv[1])=="--m7a")return expressiveBenchmark<HighRegisterFocusedEngine,M7AFocusedEngine>();
    if(argc==2&&std::string_view(argv[1])=="--m7b")return expressiveBenchmark<M7AFocusedEngine,M7BFocusedEngine>();
    if(argc==2&&std::string_view(argv[1])=="--m7b9")return expressiveBenchmark<M7BFocusedEngine,AccuracyFocusedEngine>();
    const bool diagnostic=argc==2&&std::string_view(argv[1])=="--diagnostic";
    unsigned nonExact=0;
    auto s=initial();require(FocusedEngine::acceptsSnapshot(s),"focused snapshot");
    s[index(Param::fxOn)]=1;require(!FocusedEngine::acceptsSnapshot(s),"do not silently migrate FX sessions");
    s[index(Param::fxOn)]=0;s[index(Param::play)]=1;require(!FocusedEngine::acceptsSnapshot(s),"do not silently migrate motion sessions");
    std::cout<<std::setprecision(10)<<"rate,mode,quality,block,repeat,latency,legacy_hash,focus_hash,max_delta,null_rms,reference_rms,legacy_storage,focus_storage,legacy_cpu,focus_cpu,legacy_p50,focus_p50,legacy_p99,focus_p99,legacy_p999,focus_p999,legacy_misses,focus_misses,legacy_allocs,focus_allocs\n";
    for(double rate:{32000.,44100.,48000.,88200.,96000.,176400.,192000.}){
        std::vector<float> l,r;source(rate,l,r);
        for(auto mode:{LatencyMode::fast12,LatencyMode::live20,LatencyMode::balanced32,LatencyMode::creative48})
            for(auto quality:{QualityMode::legacy,QualityMode::advanced}){
                exactBypass(rate,mode,quality);
                std::uint64_t prior=0,priorLegacy=0;
                for(int block:{32,64,128,257}){
                    const int repetitions=rate==48000.&&mode==LatencyMode::balanced32&&(block==64||block==128)?3:1;
                    for(int repeat=0;repeat<repetitions;++repeat){
                        Result a,b;
                        // Alternate ordering on primary workload repetitions.
                        if(repeat%2){b=run<FocusedEngine>(rate,mode,quality,block,l,r);a=run<Engine>(rate,mode,quality,block,l,r);}
                        else {a=run<Engine>(rate,mode,quality,block,l,r);b=run<FocusedEngine>(rate,mode,quality,block,l,r);}
                        float delta=0;double residual=0,reference=0;
                        for(unsigned i=0;i<l.size();++i){
                            const double dl=static_cast<double>(a.l[i])-b.l[i],dr=static_cast<double>(a.r[i])-b.r[i];
                            delta=std::max({delta,static_cast<float>(std::abs(dl)),static_cast<float>(std::abs(dr))});
                            residual+=dl*dl+dr*dr;reference+=static_cast<double>(a.l[i])*a.l[i]+static_cast<double>(a.r[i])*a.r[i];
                        }
                        const double nullRms=std::sqrt(residual/(2.*l.size())),refRms=std::sqrt(reference/(2.*l.size()));
                        std::cout<<static_cast<int>(rate)<<','<<static_cast<int>(mode)<<','<<static_cast<int>(quality)<<','<<block<<','<<repeat<<','<<a.latency<<','<<std::hex<<a.hash<<','<<b.hash<<std::dec<<','<<delta<<','<<nullRms<<','<<refRms<<','<<a.storage<<','<<b.storage<<','<<a.cpu<<','<<b.cpu<<','<<a.p50<<','<<b.p50<<','<<a.p99<<','<<b.p99<<','<<a.p999<<','<<b.p999<<','<<a.misses<<','<<b.misses<<','<<a.allocs<<','<<b.allocs<<std::endl;
                        require(a.latency==b.latency&&a.latency>0,"same latency");
                        if(a.hash!=b.hash||delta!=0.f)++nonExact;
                        require(!prior||prior==b.hash,"focus partition parity");prior=b.hash;
                        require(!priorLegacy||priorLegacy==a.hash,"legacy partition parity");priorLegacy=a.hash;
                        require(b.storage<a.storage,"smaller retained engine storage");
                    }
                }
            }
    }
    std::cerr<<"FOCUSED_NONEXACT_PAIRS "<<nonExact<<'\n';
    std::cerr<<"FOCUSED_EXACT_BYPASS_PASS cases=56\n";
    // Diagnostics collect the full matrix; strict default is still bit-exact.
    return nonExact&&!diagnostic?1:0;
}
