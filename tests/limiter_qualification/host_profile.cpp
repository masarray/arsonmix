// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/LimiterProcessor.h"
#include "../../engine/core/LiveChannelFxGraph.h"
#include "../../engine/dsp/NativeMasterAnalysisTap.h"
#include <iostream>
#include <numeric>
#include <thread>
#include <stdexcept>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif
using P=armix::builtin_fx::LimiterProcessor;
using Fx=armix::mixer::LiveChannelFxGraph::FxInstance;
using Clock=std::chrono::steady_clock;
using Tap=armix::dsp::NativeMasterAnalysisTap;
using Scope=armix::dsp::NativeInsertAnalysisScope;
static void check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
static std::unique_ptr<Fx> make(int n,double rate=48000){
    auto p=std::make_unique<P>();p->setRateAndBufferSizeDetails(rate,n);p->prepareToPlay(rate,n);
    check(p->isReady()&&p->getLatencySamples()==0,"ready/zero latency");
    return std::make_unique<Fx>(std::move(p),P::catalogIdentity,"Limiter",n);
}
static P& processor(Fx& f){return static_cast<P&>(*f.processor);}
static double us(Clock::duration d){return std::chrono::duration<double,std::micro>(d).count();}
static double q(std::vector<double> v,double p){std::sort(v.begin(),v.end());return v[static_cast<std::size_t>(std::ceil(p*v.size()))-1];}
#ifdef _WIN32
static double cycles(){ULONG64 c=0;check(QueryThreadCycleTime(GetCurrentThread(),&c)!=0,"thread clock");return static_cast<double>(c);}
static void resources(const char* phase){
    PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof(m);DWORD handles=0;
    check(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m))!=0,"memory");
    check(GetProcessHandleCount(GetCurrentProcess(),&handles)!=0,"handles");
    std::cout<<"resource,"<<phase<<','<<m.PrivateUsage<<','<<m.WorkingSetSize<<','<<handles<<'\n';
}
#else
static double cycles(){return 0;}
static void resources(const char*){}
#endif
static void profile(int n,int count,bool analysis){
    std::vector<std::unique_ptr<Fx>> fx;
    for(int i=0;i<count;++i)fx.push_back(make(n));
    Tap tap;tap.prepare(48000);auto slot=tap.insertAnalysis();
    check(bool(slot),"slot allocation");
    auto& selected=processor(*fx[0]);selected.bindAnalysis(slot);
    if(analysis){
        const auto until=Clock::now()+std::chrono::seconds(2);
        while(!selected.openAnalysis()&&Clock::now()<until)std::this_thread::sleep_for(std::chrono::milliseconds(2));
        check(selected.openAnalysis(),"analysis claim");selected.beginMeterHistory();
    }
    std::vector<std::array<float,480>> l(count),r(count);
    std::array<float,480> refL{},refR{};
    auto reference=make(n);
    std::vector<double> wall,cpu;wall.reserve(600);cpu.reserve(600);
    unsigned highWater=0;std::uint64_t frames=0;
    const auto period=std::chrono::duration<double>(n/48000.);
    for(int trial=0;trial<650;++trial){
        for(int i=0;i<n;++i){
            refL[i]=static_cast<float>(1.6*std::sin((frames+i)*.13));
            refR[i]=static_cast<float>(.8*std::sin((frames+i)*.17));
        }
        for(int j=0;j<count;++j){l[j]=refL;r[j]=refR;}
        reference->render(refL.data(),refR.data(),n);
        const auto c0=cycles();const auto t0=Clock::now();
        {
            Scope scope(analysis?slot.get():nullptr);
            for(int j=0;j<count;++j)fx[j]->render(l[j].data(),r[j].data(),n);
            if(analysis){const float* pcm[]{l[0].data(),r[0].data()};tap.publish(pcm,2,n);}
        }
        const auto t1=Clock::now();const auto c1=cycles();
        check(refL==l[0]&&refR==r[0],"analysis PCM equivalence");
        if(trial>=50){wall.push_back(us(t1-t0));cpu.push_back(c1-c0);}
        frames+=n;
        if(analysis){
            auto read=selected.analysisReading();highWater=std::max(highWater,read.pendingBlocks);
            P::Meter m;for(int i=0;i<8&&selected.popMeter(m);++i){}
            // Realistic stream pacing OUTSIDE measured callback; do not
            // treat accelerated producer overflow as normal audio load.
            std::this_thread::sleep_until(t0+std::chrono::duration_cast<Clock::duration>(period));
        }
    }
    std::uint64_t drops=0,mainDrops=0;
    if(analysis){auto until=Clock::now()+std::chrono::milliseconds(200);
        auto v=selected.analysisReading();auto main=tap.read();
        while((v.pendingBlocks||main.pendingBlocks)&&Clock::now()<until){
            std::this_thread::sleep_for(std::chrono::milliseconds(2));v=selected.analysisReading();main=tap.read();}
        drops=v.droppedFrames;mainDrops=main.droppedFramesLifetime;
        selected.endMeterHistory();selected.closeAnalysis();
    }
    std::cout<<"profile,"<<n<<','<<count<<','<<analysis<<','<<q(wall,.5)<<','<<q(wall,.95)<<','<<q(wall,.99)<<','<<q(wall,1)<<','<<q(wall,.99)*4.8/n<<','<<q(cpu,.5)<<','<<q(cpu,.99)<<','<<q(cpu,1)<<','<<highWater<<','<<drops<<','<<mainDrops<<'\n';
}
int main(){try{
    juce::ScopedJuceInitialiser_GUI init;
    std::cout<<"resource,phase,private_bytes,working_set_bytes,handles\n";
    // Warm the actual telemetry/control path; browser paint is qualified
    // separately in the real assembled WebGUI, not an obsolete JUCE editor.
    auto slot=std::make_shared<P::Analysis>();slot->setWorkerAvailable(true);slot->prepare(48000);
    auto measure=[&](Fx& fx,P& p,std::array<float,128>& l,std::array<float,128>& r){
        p.bindAnalysis(slot);check(p.openAnalysis(),"admission");
        p.beginMeterHistory();for(int i=0;i<8;++i){l.fill(1.4f);r.fill(-.5f);fx.render(l.data(),r.data(),128);}
        P::Meter m;check(p.popMeter(m)&&m.frames>0,"actual telemetry");
        p.endMeterHistory();p.closeAnalysis();check(!slot->active(),"released analysis admission");
    };
    {auto fx=make(128);std::array<float,128> l{},r{};measure(*fx,processor(*fx),l,r);}
    resources("warm");
    std::vector<double> admission;admission.reserve(200);
    for(int i=0;i<1000;++i){
        auto fx=make(128,i%2?44100:48000);auto& p=processor(*fx);
        std::array<float,128> l{},r{};l.fill(1.4f);r.fill(-.5f);fx->render(l.data(),r.data(),128);
        if(i%5==0){const auto start=Clock::now();measure(*fx,p,l,r);admission.push_back(us(Clock::now()-start));}
        if((i+1)%200==0)resources(("after_"+std::to_string(i+1)).c_str());
    }
    std::cout<<"native_telemetry_admission_and_8_callbacks_us,p50="<<q(admission,.5)<<",p95="<<q(admission,.95)<<",p99="<<q(admission,.99)<<",max="<<q(admission,1)<<'\n';
    std::cout<<"profile,frames,instances,selected_analysis,p50_us,p95_us,p99_us,max_us,p99_callback_pct,thread_cycles_p50,thread_cycles_p99,thread_cycles_max,queue_high_water_observed,insert_drops,main_drops\n";
    for(int n:{128,480})for(int count:{1,32,64})for(bool analysis:{false,true})profile(n,count,analysis);
    std::cout<<"PASS 1000 actual FX lease cycles, 200 native telemetry admission cycles, PCM parity; timing and resource data are observations not physical FAT\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
