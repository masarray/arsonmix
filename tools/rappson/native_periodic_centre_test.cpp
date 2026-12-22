// SPDX-License-Identifier: AGPL-3.0-only
// Development-only rendered A/B: g++ -std=c++20 -O2 tools/rappson/native_periodic_centre_test.cpp -o /tmp/rappson-centre
#include "dsp/Engine.h"
#include "SmartState.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstddef>
#include <memory>
#include <vector>
using namespace rappson;
constexpr double pi=3.14159265358979323846;
struct Render {std::vector<float> pcm,command;std::vector<int> target;int latency=0;};
static Render render(const std::vector<float>& input,double rate,unsigned preset,bool tune,bool candidate){
    auto e=std::make_unique<dsp::M7BFocusedEngine>();
    if(!e->prepare(rate,dsp::LatencyMode::balanced32,dsp::QualityMode::advanced))std::abort();
    e->setNaturalTransitionSmoothing(true);
    e->setNaturalPeriodicCentreCorrection(candidate);
    auto s=smartFactoryPreset(preset);
    s[index(Param::tune)]=tune?1.f:0.f;
    s[index(Param::mix)]=100.f;s[index(Param::formant)]=1.f;s[index(Param::bypass)]=0.f;
    for(unsigned i=0;i<12;++i)s[index(Param::note0)+i]=1.f;
    if(!e->trySetParameters(s))std::abort();
    Render r{input,{},{},static_cast<int>(e->latencySamples())};
    const auto tick=static_cast<size_t>(std::max(1l,std::lround(rate*.001)));
    for(size_t n=0;n<input.size();n+=tick){
        e->processPrepared(r.pcm.data()+n,nullptr,static_cast<int>(std::min(tick,input.size()-n)));
        r.command.push_back(e->telemetry().correctionCents);
        r.target.push_back(e->telemetry().targetNote);
    }
    return r;
}
static bool exact(const Render& a,const Render& b){
    return a.latency==b.latency&&a.target==b.target&&a.pcm.size()==b.pcm.size()
        &&std::memcmp(a.pcm.data(),b.pcm.data(),a.pcm.size()*sizeof(float))==0;
}
static bool finite(const Render& r){
    return std::all_of(r.pcm.begin(),r.pcm.end(),[](float x){return std::isfinite(x);})
        &&std::all_of(r.command.begin(),r.command.end(),[](float x){return std::isfinite(x);});
}
template<class Pitch> static std::vector<float> phrase(double rate,Pitch pitch){
    std::vector<float> x(static_cast<size_t>(std::lround(rate*3.2)));double phase=0;
    for(size_t n=0;n<x.size();++n){
        const double t=n/rate,f=440.*std::exp2((pitch(t)-69.)/12.);
        phase+=2*pi*f/rate;
        x[n]=static_cast<float>(.24*std::sin(phase)+.06*std::sin(2*phase+.2)+.025*std::sin(3*phase+.4));
    }
    return x;
}
struct Metrics {double contour=0,dc=0,commandSD=0,p99Second=0;int cycles=0,invalid=0,dips=0;};
static Metrics measure(const Render& r,const std::vector<float>& dry,double rate,double center,double depth,double vib){
    Metrics m;
    const size_t start=static_cast<size_t>(r.latency+rate),end=std::min(r.pcm.size(),static_cast<size_t>(r.latency+2.9*rate));
    const double hz0=440.*std::exp2((center-69.)/12.);
    double prev=-1,sum=0,square=0;
    std::vector<float> diff;
    for(size_t i=start;i<end;++i){
        const double a=r.pcm[i-1],b=r.pcm[i];
        diff.push_back(std::abs(r.pcm[i]-2*r.pcm[i-1]+r.pcm[i-2]));
        if(a<=0.&&b>0.){
            const double crossing=i-1-a/(b-a);
            if(prev>=0.){
                const double hz=rate/(crossing-prev), t=((crossing+prev)*.5-r.latency)/rate;
                if(hz>=hz0*.67&&hz<=hz0*1.5){
                    const double error=100.*(69.+12.*std::log2(hz/440.)-center-depth*std::sin(2*pi*vib*t));
                    sum+=error;square+=error*error;++m.cycles;
                }else ++m.invalid;
            }
            prev=crossing;
        }
    }
    if(m.cycles){m.dc=sum/m.cycles;m.contour=std::sqrt(square/m.cycles);}
    if(!diff.empty()){auto q=diff.begin()+static_cast<ptrdiff_t>(diff.size()*99/100);std::nth_element(diff.begin(),q,diff.end());m.p99Second=*q;}
    const size_t tick=static_cast<size_t>(std::max(1l,std::lround(rate*.001)));
    double s=0,ss=0;size_t count=0;
    for(size_t i=start/tick;i<end/tick&&i<r.command.size();++i){s+=r.command[i];ss+=r.command[i]*r.command[i];++count;}
    if(count)m.commandSD=std::sqrt(std::max(0.,ss/count-(s/count)*(s/count)));
    const size_t win=static_cast<size_t>(std::lround(rate*.008));
    for(size_t i=start;i+win<=end;i+=win){
        double a=0,b=0;for(size_t j=i;j<i+win;++j){a+=dry[j-r.latency]*dry[j-r.latency];b+=r.pcm[j]*r.pcm[j];}
        if(b<.5*a)++m.dips;
    }
    return m;
}
int main(){
    bool ok=true;
    for(double rate:{44100.,48000.,96000.}){
        auto run=[&](double centre,double bias,double depth,double vib){
            auto x=phrase(rate,[&](double t){return centre+bias+depth*std::sin(2*pi*vib*t);});
            auto a=render(x,rate,2,true,false),b=render(x,rate,2,true,true);
            auto ma=measure(a,x,rate,centre,depth,vib),mb=measure(b,x,rate,centre,depth,vib);
            bool same=a.target==b.target;
            ok&=finite(a)&&finite(b)&&a.latency==b.latency&&same&&ma.cycles>50&&mb.cycles>50;
            std::printf("rate=%.0f centre=%.0f bias=%+.2f depth=%.2f vib=%.0f latency=%d targetSame=%d contour_cents=%.3f/%.3f dc=%+.3f/%+.3f cmdSD=%.3f/%.3f cycles=%d/%d invalid=%d/%d dip8ms=%d/%d p99diff=%.7f/%.7f\n",rate,centre,bias,depth,vib,a.latency,same,ma.contour,mb.contour,ma.dc,mb.dc,ma.commandSD,mb.commandSD,ma.cycles,mb.cycles,ma.invalid,mb.invalid,ma.dips,mb.dips,ma.p99Second,mb.p99Second);
        };
        for(double bias:{-.2,.2})for(double depth:{.40,.65})for(double vib:{4.,5.,7.})run(60.,bias,depth,vib);
        for(double centre:{45.,55.,67.})run(centre,.2,.4,5.);
        auto x=phrase(rate,[](double t){return 60.2+.65*std::sin(2*pi*5*t);});
        bool hard=exact(render(x,rate,1,true,false),render(x,rate,1,true,true));
        bool off=exact(render(x,rate,2,false,false),render(x,rate,2,false,true));
        auto nonPeriodic=phrase(rate,[](double t){return t<.45?60.2:t<.52?62.2:t<.60?64.2:t<1.25?61.2:t<1.55?61.2+10*(t-1.25):64.2;});
        bool phraseSame=exact(render(nonPeriodic,rate,2,true,false),render(nonPeriodic,rate,2,true,true));
        auto slide=phrase(rate,[](double t){return t<1.4?60.2+.65*std::sin(2*pi*5*t):t<1.45?60.2+40*(t-1.4):62.2;});
        auto a=render(slide,rate,2,true,false),b=render(slide,rate,2,true,true);
        bool slideOk=finite(a)&&finite(b)&&a.target==b.target&&b.target.back()==62
            &&std::abs(a.command.back()-b.command.back())<.1f;
        std::printf("rate=%.0f HardBitExact=%d TuneOffBitExact=%d nonPeriodicBitExact=%d slideOk=%d\n",rate,hard,off,phraseSame,slideOk);
        ok&=hard&&off&&phraseSame&&slideOk;
    }
    return ok?0:1;
}
