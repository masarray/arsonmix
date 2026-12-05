// SPDX-License-Identifier: AGPL-3.0-only
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../engine/builtin_fx/ImerSipP92Scene.h"
#include "../engine/builtin_fx/immersib_audition/ImmerSIBNaturalBalance.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <complex>
#include <memory>
#include <vector>

namespace {
using namespace armix::sonku;
using Stereo=std::array<std::vector<float>,2>;
using Clock=std::chrono::steady_clock;
constexpr double tau=6.283185307179586;
constexpr std::array tones{50,80,100,150,193,250,310,500,1120,3240,4460,5000,6300,7400,10000,12000,16000};
static Stereo stimulus(int rate,int frames,bool stress=false){
    Stereo x{std::vector<float>(frames),std::vector<float>(frames)};
    for(int i=0;i<frames;++i){
        const double t=double(i)/rate;
        const double common=.125*std::sin(tau*53*t)+.095*std::sin(tau*227*t)+.053*std::sin(tau*271*t)
            +.049*std::sin(tau*1109*t)+.032*std::sin(tau*1769*t)+.045*std::sin(tau*4451*t)
            +.027*std::sin(tau*6217*t)+.022*std::sin(tau*10243*t);
        const double side=.051*std::sin(tau*337*t)+.043*std::sin(tau*1783*t)
            +.029*std::sin(tau*5011*t)+.017*std::sin(tau*8101*t);
        const double envelope=.75+.22*std::sin(tau*1.77*t);
        x[0][i]=float((common+side)*envelope*(stress?2.7:.52));
        x[1][i]=float((common-side)*envelope*(stress?2.7:.52));
    }
    return x;
}
static Stereo fullRender(int rate,int scene,int renderBlock,const Stereo& input,bool approved,
                         bool dry=false,bool roomOff=false){
    auto core=std::make_unique<SonKuSpatialCore>();
    core->optInImmerSIBStageMonitor();
    if(approved)core->optInImmerSIBMusicalEq();
    assert(core->prepare(rate,SonKuReflectionProfile::SixSurfaceKemarResearch));
    auto settings=armix::builtin_fx::imersipP92Factory(scene);
    if(dry)settings.spatialMix=0;
    if(roomOff){settings.spacePreset=0;settings.roomAmount=0;settings.ambience=0;}
    assert(core->setSettings(settings));
    auto x=input;
    const int samples=int(x[0].size());
    for(int i=0;i<samples;i+=renderBlock)
        core->process(x[0].data()+i,x[1].data()+i,std::min(renderBlock,samples-i));
    return x;
}
template<class Eq> static Stereo apply(int rate,const Stereo& x,int block=128){
    auto result=x;
    Eq eq;assert(eq.prepare(rate));
    const int n=int(x[0].size());
    for(int i=0;i<n;i+=block)for(int k=i;k<std::min(n,i+block);++k)
        eq.process(result[0][k],result[1][k],1.f);
    return result;
}
static std::complex<double> phasor(const std::vector<float>& x,int rate,int freq,int start){
    double c=0.,s=0.;
    for(int i=start;i<int(x.size());++i){
        const auto a=tau*freq*i/rate;
        c+=x[i]*std::cos(a);s+=x[i]*std::sin(a);
    }
    return 2.*std::complex<double>{c,-s}/double(x.size()-size_t(start));
}
static void assertFiniteAndLimited(const Stereo& x){
    for(const auto& ch:x)for(float s:ch)assert(std::isfinite(s)&&std::abs(s)<=.981f);
}
static void toneResponse(int rate){
    for(auto hz:tones){
        Stereo tone{std::vector<float>(rate),std::vector<float>(rate)};
        for(int i=0;i<rate;++i){
            tone[0][i]=.04f*float(std::sin(tau*hz*i/rate));
            tone[1][i]=-tone[0][i];
        }
        auto normal=apply<p102::FixedPaMusicalEq>(rate,tone);
        auto candidate=apply<p102::ImmerSIBNaturalBalance>(rate,tone);
        for(int i=0;i<rate;++i)assert(candidate[0][i]==-candidate[1][i]);
        const auto orig=std::abs(phasor(normal[0],rate,hz,rate/2)),next=std::abs(phasor(candidate[0],rate,hz,rate/2));
        const double delta=20*std::log10(next/orig);
        if(hz<=150)assert(std::abs(delta)<.11);
        if(hz==193||hz==250||hz==310)assert(std::abs(delta)<.18);
        const double absolute=20*std::log10(next/.04);
        if(hz>=3240&&hz<=7400)assert(delta< -2.&&delta> -6.);
        if(hz>=10000)assert(delta< -2.&&delta> -5.&&absolute> -.55&&absolute< .85);
        if(hz==4460||hz==5000||hz==6300)assert(absolute< -1.45&&absolute> -2.35);
        std::printf("EQ_DELTA,%d,%d,%+.3f,absolute=%+.3f\n",rate,hz,delta,absolute);
    }
}
static void writeRaw(const char* path,const Stereo& x){
    auto* file=std::fopen(path,"wb");assert(file);
    for(size_t i=0;i<x[0].size();++i){
        assert(std::fwrite(&x[0][i],sizeof(float),1,file)==1);
        assert(std::fwrite(&x[1][i],sizeof(float),1,file)==1);
    }
    assert(std::fclose(file)==0);
}
static void actualRender(int rate,int scene,const char* baseline,const char* candidatePath){
    const auto in=stimulus(rate,rate*(baseline?5:1),false);
    const auto spatial=fullRender(rate,scene,128,in,false);
    const auto accepted=apply<p102::FixedPaMusicalEq>(rate,spatial);
    const auto next=apply<p102::ImmerSIBNaturalBalance>(rate,spatial);
    // The default and the actual force-included candidate builds must each
    // compose exactly at the live renderer's real post-output seam.
#if defined(ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD) && ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD
    assert(next==fullRender(rate,scene,128,in,true));
#else
    assert(accepted==fullRender(rate,scene,128,in,true));
#endif
    assert(next==apply<p102::ImmerSIBNaturalBalance>(rate,fullRender(rate,scene,256,in,false),256));
    assertFiniteAndLimited(next);
    // Strongest center/side invariant: identical relative amplitude and
    // phase per ear on an actual linear full-render stereo stationary tone.
    // Validation with different audio levels is separate peak stress below.
    for(int hz:{53,227,4451,6217,10243}){
        const auto tone=[&](const Stereo& s,unsigned ear){return phasor(s[ear],rate,hz,rate/2);};
        const auto aL=tone(accepted,0),aR=tone(accepted,1),nL=tone(next,0),nR=tone(next,1);
        const auto mid=20*std::log10((std::abs(nL)+std::abs(nR))/(std::abs(aL)+std::abs(aR)));
        const auto earRatio=(nL/nR)/(aL/aR);
        const auto balance=20*std::log10(std::abs(earRatio));
        const auto relativePhase=std::abs(std::arg(earRatio));
        assert(std::abs(balance)<.06&&relativePhase<.004);
        // Normalized mono summation measures cancellation independently of
        // the deliberate tonal cut. The L/R transfer must not add a null.
        const auto monoFactor=[](auto l,auto r){return std::abs(l+r)/(std::abs(l)+std::abs(r));};
        const auto monoDelta=monoFactor(nL,nR)-monoFactor(aL,aR);
        assert(std::abs(monoDelta)<.004);
        if(hz<300)assert(std::abs(mid)<.2);
        else assert(mid< -2.&&mid> -6.);
        if(scene==2)std::printf("FULL_PCM,%d,%d,%+.3f,balance=%+.4f,phase=%.6f,mono_delta=%+.6f\n",
                                rate,hz,mid,balance,relativePhase,monoDelta);
    }
    assert(fullRender(rate,scene,128,in,false,true)==fullRender(rate,scene,128,in,true,true));
    assert(fullRender(rate,scene,128,in,false,false,true)==fullRender(rate,scene,128,in,true,false,true));
    if(baseline){writeRaw(baseline,accepted);writeRaw(candidatePath,next);}
}
template<class Eq> static double benchEq(const Stereo& in,int rate){
    Eq eq;assert(eq.prepare(rate));
    double sum=0.;unsigned n=unsigned(in[0].size());
    for(unsigned i=0;i<n;++i){float a=in[0][i],b=in[1][i];eq.process(a,b,1.f);sum+=a+b;}
    const auto start=Clock::now();
    for(unsigned rep=0;rep<32;++rep)for(unsigned i=0;i<n;++i){
        float a=in[0][i],b=in[1][i];eq.process(a,b,1.f);sum+=a+b;
    }
    const auto elapsed=std::chrono::duration<double,std::nano>(Clock::now()-start).count();
    // Retain the same output observation outside the timed section.
    std::printf("EQ_BENCH_CHECKSUM,%+.8f\n",sum);
    return elapsed/(32*n);
}
static void peakAndReset(int rate){
    p102::ImmerSIBNaturalBalance eq;assert(!eq.prepare(32000));assert(eq.prepare(rate));
    const auto x=stimulus(rate,rate,true);
    assertFiniteAndLimited(apply<p102::ImmerSIBNaturalBalance>(rate,x));
    for(int i=0;i<rate;++i){
        float l=x[0][i],r=.5f*l;eq.process(l,r,1.f);
        assert(std::isfinite(l)&&std::abs(l)<=.981f&&std::abs(r-.5f*l)<1.e-7f);
    }
    eq.reset();
    // A mono center remains exactly centered including ramp and peak guard.
    for(int i=0;i<rate;++i){
        float l=x[0][i],r=l;eq.process(l,r,(i%2048)<1024?.35f:1.f);
        assert(l==r&&std::isfinite(l));
    }
    eq.reset();for(int i=0;i<128;++i)eq.reset();
    float l=.37f,r=-.11f;
    eq.process(l,r,0.f);assert(l==.37f&&r==-.11f);
    p102::ImmerSIBNaturalBalance fresh;assert(fresh.prepare(rate));
    for(int i=0;i<128;++i){
        float a=x[0][i],b=x[1][i],c=a,d=b;
        eq.process(a,b,1.f);fresh.process(c,d,1.f);
        assert(a==c&&b==d);
    }
}
}
int main(int argc,char** argv){
    if(argc!=1&&argc!=3)return 2;
    static_assert(p102::ImmerSIBNaturalBalance::sectionsPerEar==4);
    for(int rate:{44100,48000}){
        toneResponse(rate);peakAndReset(rate);
        for(int scene:{2,3,4,5,6,7,8}){
            const bool exportPCM=argc==3&&rate==48000&&scene==2;
            actualRender(rate,scene,exportPCM?argv[1]:nullptr,exportPCM?argv[2]:nullptr);
        }
    }
    const auto x=stimulus(48000,48000);
    for(int i=0;i<7;++i){
        double old=0.,next=0.;
        if(i%2){next=benchEq<p102::ImmerSIBNaturalBalance>(x,48000);old=benchEq<p102::FixedPaMusicalEq>(x,48000);}
        else{old=benchEq<p102::FixedPaMusicalEq>(x,48000);next=benchEq<p102::ImmerSIBNaturalBalance>(x,48000);}
        std::printf("EQ_PAIR_NS,%.3f,%.3f,%.4f\n",old,next,next/old);
    }
    std::puts("IMMERSIB_NATURAL_BALANCE_PASS: 7 scenes, 2 rates; audition only.");
}
