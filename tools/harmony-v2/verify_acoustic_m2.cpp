// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/harmony_v2/HarmonyLiveRenderer.h"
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
    double beforeSum=0,afterSum=0;
    for(double f0:{90.,120.,180.})for(double pitch:{.75,1.5}){
        const auto src=tone(f0,1.),wet=tone(f0*pitch,pitch);
        armix::harmony::CausalEnvelope env;env.prepare(rate,true);
        auto out=wet;
        for(std::size_t i=0;i<out.size();++i)out[i]=env.process(src[i],wet[i],true,float(f0),float(f0*pitch),1.f,1.f);
        const double before=error(wet,f0*pitch,1.),after=error(out,f0*pitch,1.);
        if(!std::isfinite(after)||env.accepted()==0||env.maxDb()>3.201f)throw std::runtime_error("oracle validity");
        beforeSum+=before;afterSum+=after;
        std::cout<<"oracle,"<<f0<<","<<pitch<<","<<before<<","<<after<<"\n";
        for(float warp:{.70710678f,1.41421356f}){
            env.prepare(rate,true);auto shifted=wet;
            for(std::size_t i=0;i<shifted.size();++i)shifted[i]=env.process(src[i],wet[i],true,float(f0),float(f0*pitch),1.f,warp);
            const double targetError=error(shifted,f0*pitch,warp),rawError=error(wet,f0*pitch,warp);
            if(!std::isfinite(targetError)||shifted==out)throw std::runtime_error("formant control inactive");
            std::cout<<"warp,"<<f0<<","<<pitch<<","<<warp<<","<<rawError<<","<<targetError<<"\n";
        }
    }
    std::cout<<"oracle_aggregate,"<<beforeSum/6<<","<<afterSum/6<<"\n";
    // A failed objective criterion is evidence, not a passing acoustic gate.
    if(!(afterSum<beforeSum))throw std::runtime_error("neutral envelope did not improve aggregate spectral error");
}
int main(int argc,char** argv){
    try{
        std::cout<<std::setprecision(9);
        if(argc==1){oracle();return 0;}
        if(argc!=3)return 2;
        const double rate=std::stod(argv[2]);
        std::ifstream f(argv[1],std::ios::binary|std::ios::ate);
        if(!f)return 2;const auto size=f.tellg();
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
