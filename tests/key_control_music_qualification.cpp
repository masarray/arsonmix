// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/key_control/KeyControlCore.h"
#include "../engine/builtin_fx/key_control/PrecisionStreamCandidate.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cmath>
#include <fstream>
#include <numbers>
#include <string>
#include <vector>
#include <chrono>
#include <algorithm>
using namespace armix::builtin_fx::key_control;
constexpr int rate=48000, n=rate*8;
constexpr double pi=std::numbers::pi;
struct Stereo { std::vector<float> l,r; Stereo():l(n),r(n){} };
static Stereo music(){
    Stereo x;
    // Deterministic original synthetic backing: independent stereo voices,
    // bass, chord harmonics, kick, noise hi-hat, decay, silence and restart.
    uint32_t seed=123456;
    for(int i=0;i<n;++i){
        const double t=double(i)/rate, beat=std::fmod(t,.5);
        seed=1664525u*seed+1013904223u;
        const double noise=double(seed>>8)/8388608.-1.;
        const double kick=.15*std::exp(-beat*24)*std::sin(2*pi*(48*beat+2*(1-std::exp(-beat*45))));
        const double hat=.035*noise*std::exp(-beat*65);
        const double bass=.12*std::sin(2*pi*110*t)*(.6+.4*std::exp(-beat*5));
        double a=0,b=0;
        for(double f:{220.,277.1826,329.6276}){
            for(int h=1;h<=5;++h){
                a+=.035/h*std::sin(2*pi*f*h*t)*std::exp(-beat*1.8);
                b+=.028/h*std::sin(2*pi*f*h*t+.45*h)*std::exp(-beat*2.2);
            }
        }
        const double voice=.035*std::sin(2*pi*440*t+.8*std::sin(2*pi*5*t));
        if(t<3.0||t>=4.0){x.l[i]=float(kick+hat+bass+a+voice);x.r[i]=float(kick-hat*.7+bass+b+voice);}
    }
    return x;
}
static Stereo drumHits(){
    Stereo x;
    for(int start=rate;start<7*rate;start+=rate/2){
        for(int i=0;i<rate*9/100;++i){
            const double t=double(i)/rate;
            const double kick=.45*std::exp(-t*55)*std::sin(2*pi*(57*t+1.8*(1-std::exp(-t*100))));
            const double attack=.25*std::exp(-t*430)*std::sin(2*pi*1400*t);
            x.l[start+i]=float(kick+attack);
            x.r[start+i]=float(kick-.6*attack);
        }
    }
    return x;
}
struct MixEnergy {
    double total=0,mid=0,side=0;
};
static MixEnergy mixEnergy(const Stereo& x){
    MixEnergy energy;
    // Exclude startup and silence. Cancellation in mono or magnified stereo
    // differences can hide behind a passing dominant-frequency measurement.
    for(int i=rate/10;i<rate*29/10;++i){
        const double l=x.l[i],r=x.r[i];
        energy.total+=l*l+r*r;
        energy.mid+=(l+r)*(l+r);
        energy.side+=(l-r)*(l-r);
    }
    return energy;
}
static double preOnsetFraction(const Stereo& x){
    double early=0,total=0;
    for(int start=rate;start<7*rate;start+=rate/2){
        for(int i=-rate/20;i<rate/10;++i){
            const double l=x.l[start+i],r=x.r[start+i];
            const double energy=l*l+r*r;
            total+=energy;
            if(i<-rate/200)early+=energy;
        }
    }
    assert(total>100);
    return early/total;
}
static void wav(const std::string& path,const Stereo& x){
    std::ofstream f(path,std::ios::binary);
    auto u16=[&](uint16_t v){char b[]={char(v),char(v>>8)};f.write(b,2);};
    auto u32=[&](uint32_t v){u16(uint16_t(v));u16(uint16_t(v>>16));};
    f.write("RIFF",4);u32(36+4*n);f.write("WAVEfmt ",8);u32(16);u16(1);u16(2);u32(rate);u32(rate*4);u16(4);u16(16);
    f.write("data",4);u32(4*n);
    for(int i=0;i<n;++i)for(float v:{x.l[i],x.r[i]})u16(uint16_t(int16_t(std::lround(std::clamp(v,-1.f,1.f)*32767))));
    assert(f.good());
}
template<class DSP>
static Stereo render(const Stereo& src,int key,int block,const char* label,bool musicGates=true){
    DSP dsp;assert(dsp.prepare(rate,block,key));const int d=dsp.latency();
    Stereo x=src;
    std::vector<float> l(block),r(block);
    // Flush latency, so all files have exactly the same timeline and length.
    double maxUs=0,elapsed=0;
    for(int at=0;at<n+d;at+=block){
        int k=std::min(block,n+d-at);
        for(int i=0;i<k;++i){l[i]=at+i<n?src.l[at+i]:0;r[i]=at+i<n?src.r[at+i]:0;}
        auto start=std::chrono::steady_clock::now();
        assert(dsp.process(l.data(),r.data(),k));
        double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
        elapsed+=us;maxUs=std::max(maxUs,us);
        for(int i=0;i<k;++i)if(at+i>=d){
            x.l[at+i-d]=l[i];x.r[at+i-d]=r[i];
        }
    }
    double energy=0,peak=0,quiet=0,wake=0,side=0;
    for(int i=0;i<n;++i){
        double l=x.l[i],r=x.r[i];assert(std::isfinite(l)&&std::isfinite(r));
        energy+=l*l+r*r;peak=std::max({peak,std::abs(l),std::abs(r)});side+=(l-r)*(l-r);
        if(i>int(3.4*rate)&&i<int(3.8*rate))quiet+=l*l+r*r;
        if(i>int(4.3*rate)&&i<int(4.8*rate))wake+=l*l+r*r;
    }
    assert(energy>100&&peak<1.0&&side>1);
    if(musicGates)assert(quiet<.01&&wake>10);
    std::printf("%s %+d block %d latency %.1fms rms %.5f peak %.5f side %.5f quiet %.8f wake %.2f avg budget %.2f%% max %.1fus\n",label,key,block,d*1000./rate,std::sqrt(energy/(2*n)),peak,std::sqrt(side/n),quiet,wake,elapsed/(1e6*(n+d)/rate)*100,maxUs);
    return x;
}
int main(int argc,char** argv){
    auto src=music();
    const auto inputEnergy=mixEnergy(src);
    const auto drums=drumHits();
    if(argc>1)wav(std::string(argv[1])+"/original.wav",src);
    for(int key:{-6,-3,-2,2,3,6}){
        auto a=render<DirectMappingCore>(src,key,128,"100ms");
        auto b=render<BasicCore<120,30>>(src,key,128,"150ms");
        auto c=render<DirectMappingCore>(src,key,32,"100ms");
        auto precise=render<Core>(src,key,128,"selected full-mix");
        const auto outputEnergy=mixEnergy(precise);
        const double rms=std::sqrt(outputEnergy.total/inputEnergy.total);
        const double mono=std::sqrt(outputEnergy.mid/inputEnergy.mid);
        const double width=std::sqrt(outputEnergy.side*inputEnergy.mid/(inputEnergy.side*outputEnergy.mid));
        std::printf("selected %+d mix RMS %.3f mono RMS %.3f stereo width %.3f\n",key,rms,mono,width);
        assert(rms>.90&&rms<1.10&&mono>.90&&mono<1.10&&width>.75&&width<1.25);
        const auto hits=render<Core>(drums,key,128,"selected drum attacks",false);
        const double early=preOnsetFraction(hits);
        std::printf("selected %+d energy >5ms before drum onset %.3f%%\n",key,early*100);
        assert(early<.003);
        double err=0,power=0;
        for(int i=0;i<n;++i){err+=std::pow(double(a.l[i])-c.l[i],2)+std::pow(double(a.r[i])-c.r[i],2);power+=double(a.l[i])*a.l[i]+double(a.r[i])*a.r[i];}
        std::printf("block partition normalized rms delta %.8f\n",std::sqrt(err/power));
        assert(std::sqrt(err/power)<.005);
        if(argc>1){wav(std::string(argv[1])+"/A_"+std::to_string(key)+".wav",a);wav(std::string(argv[1])+"/B_"+std::to_string(key)+".wav",b);wav(std::string(argv[1])+"/C_"+std::to_string(key)+".wav",precise);}
    }
    std::puts("Synthetic music qualification PASS; A/B=direct mapping references, C=selected full-mix profile.");
}
