// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/harmony_v2/HarmonyLiveRenderer.h"
#include "../../engine/builtin_fx/HarmonyCausalEnvelope.h"
#include <iostream>
#include <fstream>
#include <vector>
#include <chrono>
#include <iomanip>
#include <cstdlib>
#include <cassert>
using namespace arsonmix::harmony_v2;
struct Result{std::vector<float> l,r;double peak=0,rms=0,side=0,elapsed=0,worst=0,voiced=0;};
static Result render(const std::vector<float>& in,double rate,Controls cfg,int block){
    HarmonyLiveRenderer engine;
    if(!engine.prepare(rate)||!engine.setControls(cfg))throw std::runtime_error("prepare");
    Result r;r.l=in;r.r=in;std::size_t tracked=0;
    const auto start=std::chrono::steady_clock::now();
    for(std::size_t i=0;i<in.size();i+=block){
        const auto n=std::min<std::size_t>(block,in.size()-i);
        const auto a=std::chrono::steady_clock::now();
        engine.process(r.l.data()+i,r.r.data()+i,int(n));
        const auto duration=std::chrono::duration<double>(std::chrono::steady_clock::now()-a).count();
        r.worst=std::max(r.worst,duration/(double(n)/rate));
        if(engine.trackedHz()>0)tracked+=n;
    }
    r.elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()/(in.size()/rate);
    r.voiced=double(tracked)/in.size();
    for(std::size_t i=0;i<in.size();++i){
        const float l=r.l[i],rr=r.r[i];if(!std::isfinite(l)||!std::isfinite(rr))throw std::runtime_error("nonfinite");
        r.peak=std::max({r.peak,double(std::abs(l)),double(std::abs(rr))});
        r.rms+=(double(l)*l+double(rr)*rr)*.5;
        r.side+=double(l-rr)*(l-rr)*.25;
    }
    r.rms=std::sqrt(r.rms/in.size());r.side=std::sqrt(r.side/in.size());
    return r;
}
static void oracle(){
    constexpr double pi=3.141592653589793,rate=48000.;
    // Known all-harmonic source and artificial resampled envelope. The oracle
    // uses analytic resonance curves, independent of the LPC estimator.
    const auto shape=[](double f,double scale){
        const auto peak=[&](double center,double width){const double x=(f-center*scale)/(width*scale);return 1./(1.+x*x);};
        return .08+.9*peak(700.,180.)+.65*peak(1900.,300.)+.3*peak(2800.,380.);
    };
    const auto tone=[&](double f0,double scale){
        std::vector<float> x(96000);
        for(int k=1;k*f0<4800.;++k){
            const double gain=.035*shape(k*f0,scale);
            for(std::size_t i=0;i<x.size();++i)x[i]+=float(gain*std::sin(2*pi*k*f0*i/rate));
        }
        return x;
    };
    const auto amplitude=[&](const auto& x,double hz){double re=0,im=0;for(std::size_t i=48000;i<x.size();++i){const auto phase=2*pi*hz*i/rate;re+=x[i]*std::cos(phase);im+=x[i]*std::sin(phase);}return std::max(1.e-9,2.*std::hypot(re,im)/48000.);};
    const auto error=[&](const auto& x,double f0,double warp){
        std::vector<double> delta;double mean=0,sum=0;
        for(int k=1;k*f0<4000.;++k)if(k*f0>=350.){
            const double z=20.*std::log10(amplitude(x,k*f0)/shape(k*f0,warp));delta.push_back(z);mean+=z;
        }
        mean/=delta.size();for(double z:delta)sum+=(z-mean)*(z-mean);return std::sqrt(sum/delta.size());
    };
    double beforeSum=0,afterSum=0,baselineSum=0,warpBefore=0,warpAfter=0,warpBaseline=0;
    int improved=0,warpImproved=0;
    for(double f0:{90.,120.,180.})for(double pitch:{.75,1.5}){
        const auto src=tone(f0,1.),wet=tone(f0*pitch,pitch);
        for(float warp:{1.f,.70710678f,1.41421356f}){
            armix::harmony::CausalEnvelope baseline;baseline.prepare(rate,true);
            HarmonicEnvelope env;env.prepare(rate);auto out=wet,old=wet;
            for(std::size_t i=0;i<out.size();++i){
                old[i]=baseline.process(src[i],wet[i],true,float(f0),float(f0*pitch),1.f,warp);
                out[i]=env.process(src[i],wet[i],true,float(f0),float(f0*pitch),1.f,warp);
            }
            const double before=error(wet,f0*pitch,warp),previous=error(old,f0*pitch,warp),after=error(out,f0*pitch,warp);
            if(!std::isfinite(after)||env.accepted()==0||env.maxDb()>3.201f)
                throw std::runtime_error("harmonic oracle validity");
            std::cout<<"m21,"<<f0<<","<<pitch<<","<<warp<<","<<before<<","<<previous<<","<<after<<"\n";
            if(warp==1.f){beforeSum+=before;baselineSum+=previous;afterSum+=after;improved+=after<before;}
            else {warpBefore+=before;warpBaseline+=previous;warpAfter+=after;warpImproved+=after<before;}
        }
    }
    std::cout<<"m21_neutral,"<<beforeSum/6<<","<<baselineSum/6<<","<<afterSum/6<<","<<improved<<"\n";
    std::cout<<"m21_warp,"<<warpBefore/12<<","<<warpBaseline/12<<","<<warpAfter/12<<","<<warpImproved<<"\n";
    if(improved!=6||afterSum>baselineSum||warpImproved!=12||warpAfter>=warpBaseline)
        throw std::runtime_error("M2.1 harmonic envelope objective gate");

}
static void lifecycle(){
    // Independent lifecycle and time-varying sample-rate checks. Use
    // harmonic-rich deterministic input and a known input/target F0.
    constexpr double pi=3.141592653589793;
    for(double rate:{32000.,44100.,48000.,96000.,192000.}){
        HarmonicEnvelope env;env.prepare(rate);
        const auto sig=[&](double hz,double time){
            double y=0;
            for(int k=1;k<=24;++k){
                const double f=k*hz,z=(f-1100.)/450.;
                y+=(.006+.014/(1+z*z))*std::sin(2*pi*f*time);
            }
            return float(y);
        };
        double change=0,peak=0;
        const int count=int(rate*.45);
        for(int i=0;i<count;++i){
            const float src=sig(120.,i/rate),wet=sig(180.,i/rate);
            const float output=env.process(src,wet,true,120,180,1.f,.8f);
            if(!std::isfinite(output))throw std::runtime_error("M2.1 finite");
            if(i>count/2)change+=std::abs(output-wet);
            peak=std::max(peak,double(std::abs(output)));
        }
        if(env.accepted()==0||change/count<1.e-6||peak>1.)
            throw std::runtime_error("M2.1 active fit across sample rates");
        const auto fits=env.accepted();
        for(int i=0;i<int(rate*.4);++i){
            const float wet=sig(180.,i/rate);
            const float out=env.process(0,wet,false,0,0,0.f,1.f);
            if(!std::isfinite(out)||(i>int(rate*.35)&&std::abs(out-wet)>1.e-5f))
                throw std::runtime_error("M2.1 correction release");
        }
        if(env.accepted()!=fits)throw std::runtime_error("stale correction publication");
        env.clearDormant();
        if(env.process(.2f,.25f,false,0,0)!=.25f)throw std::runtime_error("dormant identity");
        // Sparse spectral content must not generate a fictitious formant fit.
        env.prepare(rate);
        for(int i=0;i<count;++i){
            const float src=float(.2*std::sin(2*pi*120*i/rate)),wet=float(.2*std::sin(2*pi*180*i/rate));
            (void)env.process(src,wet,true,120,180,1.f,1.41421356f);
        }
        if(env.accepted()!=0)throw std::runtime_error("sparse content accepted");
        std::cout<<"m21_lifecycle,"<<rate<<","<<fits<<","<<change/count<<","<<peak<<"\n";
    }
}
static void sharedBank(){
    constexpr double pi=3.141592653589793;
    for(double rate:{32000.,44100.,48000.,96000.,192000.}){
        HarmonicEnvelopeBank<3> bank;bank.prepare(rate);
        const auto signal=[&](double f0,double time){
            double sum=0;for(int k=1;k*f0<4400.;++k){
                const double f=k*f0,z=(f-1000.)/350.;
                sum+=(.004+.018/(1.+z*z))*std::sin(2*pi*f*time);
            }return float(sum);
        };
        constexpr std::array<float,3> pitch{90,180,240};
        std::array<double,3> delta{};
        const int n=int(rate*.65);
        for(int i=0;i<n;++i){
            const double time=i/rate;
            bank.pushSource(signal(120,time),true,120);
            for(std::size_t r=0;r<3;++r){
                const float wet=signal(pitch[r],time);
                const float out=bank.processRole(r,wet,true,pitch[r],1.f,.8f);
                if(!std::isfinite(out))throw std::runtime_error("shared bank finite");
                if(i>n/2)delta[r]+=std::abs(out-wet);
            }
        }
        const auto stats=bank.workStats();
        for(std::size_t r=0;r<3;++r)
            if(bank.accepted(r)<20||delta[r]/n<1.e-6||bank.maxDb(r)>3.201f)
                throw std::runtime_error("shared bank role starvation or ineffective fit");
        if(stats.sourceFfts<30||stats.wetFfts<2*stats.sourceFfts||
           stats.wetFfts>3*stats.sourceFfts||stats.maxButterfliesPerTick>64)
            throw std::runtime_error("shared FFT / work ceiling");
        // Count only FFT butterflies (not total callback work).
        // A previous 512 point FFT uses 2304 butterflies, two per role.
        const auto oldEquivalent=stats.wetFfts*2*2304;
        if(stats.butterflies*2>=oldEquivalent)
            throw std::runtime_error("shared FFT workload reduction");
        const auto a0=bank.accepted(0),a1=bank.accepted(1),a2=bank.accepted(2);
        bank.clearRole(1);
        for(int i=0;i<int(rate*.3);++i){
            bank.pushSource(signal(120,i/rate),true,120);
            for(std::size_t r:{0u,2u}) (void)bank.processRole(r,signal(pitch[r],i/rate),true,pitch[r],1.f,.8f);
        }
        if(bank.accepted(1)!=a1||bank.accepted(0)<=a0||bank.accepted(2)<=a2)
            throw std::runtime_error("dormant role interfered with others");
        const auto b0=bank.accepted(0),b2=bank.accepted(2);
        for(int i=0;i<int(rate*.4);++i){
            bank.pushSource(0,false,0);
            for(std::size_t r:{0u,2u}){
                const float wet=signal(pitch[r],i/rate);
                const float out=bank.processRole(r,wet,false,0,0.f,1.f);
                if(i>int(rate*.35)&&std::abs(out-wet)>1.e-5f)
                    throw std::runtime_error("shared bank release");
            }
        }
        if(bank.accepted(0)!=b0||bank.accepted(2)!=b2)throw std::runtime_error("stale shared frame");
        std::cout<<"m22_bank,"<<rate<<","<<stats.sourceFfts<<","<<stats.wetFfts<<","<<stats.butterflies<<","<<oldEquivalent<<","<<stats.maxButterfliesPerTick<<","<<a0<<","<<a1<<","<<a2<<"\n";
    }
}
int main(int argc,char** argv){
    try{
        std::cout<<std::setprecision(9);
        if(argc==1){oracle();lifecycle();sharedBank();return 0;}
        if(argc!=3)return 2;
        const double rate=std::stod(argv[2]);
        std::ifstream f(argv[1],std::ios::binary|std::ios::ate);
        if(!f)return 2;
        const auto size=f.tellg();
        if(size<=0||size%std::streamoff(sizeof(float))!=0||size>std::streamoff(16*1024*1024))return 2;
        std::vector<float> input(std::size_t(size)/sizeof(float));f.seekg(0);f.read(reinterpret_cast<char*>(input.data()),size);if(!f)return 2;
        double inRms=0;for(float x:input){if(!std::isfinite(x))return 2;inRms+=double(x)*x;}inRms=std::sqrt(inRms/input.size());
        for(int mode=0;mode<4;++mode){
            Controls c;c.mode=mode==3?Mode::harmony:Mode::shift;c.voices=3;c.mix=mode==3?.5f:1.f;c.pitchSemitones=mode==0?-7.f:mode==1?7.f:0.f;
            c.formant=mode==2?.75f:0.f;c.lowCutHz=80;c.highCutHz=12000;c.widener=.6f;
            const auto a=render(input,rate,c,128),b=render(input,rate,c,257);
            if(a.l!=b.l||a.r!=b.r||a.peak>2.||a.rms<inRms*.05||a.voiced<.1)throw std::runtime_error("singer stability/partition");
            std::cout<<"singer,"<<mode<<","<<rate<<","<<inRms<<","<<a.rms<<","<<a.peak<<","<<a.side<<","<<a.voiced<<","<<a.elapsed<<","<<a.worst<<"\n";
        }
    }catch(const std::exception& e){std::cerr<<"M2 FAIL: "<<e.what()<<"\n";return 1;}
}
