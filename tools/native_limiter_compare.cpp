// SPDX-License-Identifier: AGPL-3.0-only
// Direct same-runner comparison with existing Compressor. Performance only;
// these different algorithms are not interchangeable sonic or ceiling oracles.
#include "engine/builtin_fx/LimiterCore.h"
#include "engine/builtin_fx/ChannelCompressor.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <vector>
#include <time.h>
using namespace armix::builtin_fx;
using Clock=std::chrono::steady_clock;
static double cpuUs(){timespec t{};if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)!=0)std::abort();return t.tv_sec*1e6+t.tv_nsec/1e3;}
static double q(std::vector<double> x,double v){std::sort(x.begin(),x.end());return x[static_cast<size_t>(std::ceil(v*x.size()))-1];}
struct Result{std::vector<double> wall,cpu;};
static void print(const char* type,int n,int count,int scenario,const Result& r){
    const char* modes[]{"silence","low","heavy","automation"};
    std::cout<<type<<','<<n<<','<<count<<','<<modes[scenario]<<','<<q(r.wall,.5)<<','<<q(r.wall,.95)<<','<<q(r.wall,.99)<<','<<q(r.wall,1)<<','<<q(r.cpu,.5)<<','<<q(r.cpu,.99)<<','<<q(r.cpu,1)<<','<<q(r.wall,.99)*4.8/n<<'\n';
}
int main(){
    std::cout<<"processor,frames,instances,scenario,wall_p50_us,wall_p95_us,wall_p99_us,wall_max_us,cpu_p50_us,cpu_p99_us,cpu_max_us,p99_callback_pct\n";
    volatile double sink=0;
    for(int n:{128,480})for(int count:{1,32,64})for(int mode=0;mode<4;++mode){
        std::vector<limiter::Core> lim(count),fixed(count);std::vector<ChannelCompressor> comp(count);
        limiter::Settings ls,fs;fs.autoRelease=false;
        const auto lp=limiter::Prepared::make(ls,48000),fp=limiter::Prepared::make(fs,48000);
        ls.gainDb=6;fs.gainDb=6;const auto le=limiter::Prepared::make(ls,48000),fe=limiter::Prepared::make(fs,48000);
        CompressorSettings cs,ce;ce.makeupDb=6;
        ChannelCompressor::PreparedEdit cp,cep;
        if(!ChannelCompressor::prepareEdit(cs,48000,cp)||!ChannelCompressor::prepareEdit(ce,48000,cep))std::abort();
        for(int j=0;j<count;++j)if(!lim[j].prepare(*lp)||!fixed[j].prepare(*fp)||!comp[j].prepare(48000))std::abort();
        std::vector<float> input(n),l(n*count),r(n*count);
        for(int i=0;i<n;++i)input[i]=mode==0?0:mode==1?.02f:static_cast<float>(2*std::sin(i*.17));
        std::array<Result,3> data;
        for(int trial=0;trial<650;++trial){
            // Rotate order to reduce systematic cache/frequency bias.
            for(int turn=0;turn<3;++turn){
                const int kind=(trial+turn)%3;
                for(int j=0;j<count;++j){std::copy(input.begin(),input.end(),l.begin()+j*n);std::copy(input.begin(),input.end(),r.begin()+j*n);}
                const auto c0=cpuUs();const auto t0=Clock::now();double peak=0;
                for(int j=0;j<count;++j){
                    if(kind==2){
                        if(mode==3)comp[j].applyPrepared(trial%2?cp:cep);
                        comp[j].processStereo(l.data()+j*n,r.data()+j*n,n);peak+=comp[j].outputPeak();
                    }else{
                        auto& core=kind==0?lim[j]:fixed[j];
                        if(mode==3)core.apply(kind==0?(trial%2?*lp:*le):(trial%2?*fp:*fe));
                        peak+=core.process(l.data()+j*n,r.data()+j*n,n).outputPeak;
                    }
                }
                const auto t1=Clock::now();const auto c1=cpuUs();sink=peak;
                if(trial>=50){data[kind].wall.push_back(std::chrono::duration<double,std::micro>(t1-t0).count());data[kind].cpu.push_back(c1-c0);}
            }
        }
        print("limiter_adaptive",n,count,mode,data[0]);print("limiter_fixed180",n,count,mode,data[1]);print("compressor_default",n,count,mode,data[2]);
    }
    (void)sink;
}
