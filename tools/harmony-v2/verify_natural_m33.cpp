// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyLiveRenderer.h"
#include <vector>
#include <cstdio>
#include <memory>
#include <cstdint>
using namespace arsonmix::harmony_v2;
constexpr double pi=3.14159265358979323846;
static double rms(const std::vector<float>& x,int a,int b){
    double p=0;for(int i=a;i<b;++i)p+=double(x[i])*x[i];return std::sqrt(p/(b-a));
}
static double diffRms(const std::vector<float>& x,int a,int b){
    double p=0;for(int i=a+1;i<b;++i){const double d=x[i]-x[i-1];p+=d*d;}return std::sqrt(p/(b-a-1));
}
static double amplitude(const std::vector<float>& x,double rate,double f,int a,int b){
    double re=0,im=0;for(int i=a;i<b;++i){const double angle=2*pi*f*i/rate;re+=x[i]*std::cos(angle);im+=x[i]*std::sin(angle);}
    return 2*std::hypot(re,im)/(b-a);
}
static bool render(const std::vector<float>& src,std::vector<float>& wet,double rate,Controls c,int block){
    auto engine=std::make_unique<HarmonyLiveRenderer>();
    if(!engine->prepare(rate)||!engine->setControls(c)||engine->latencySamples()!=0)return false;
    wet=src;auto right=src;
    for(int i=0;i<int(src.size());i+=block)engine->process(wet.data()+i,right.data()+i,std::min(block,int(src.size())-i));
    if(wet!=right)return false;
    for(std::size_t i=0;i<src.size();++i){if(!std::isfinite(wet[i]))return false;wet[i]-=src[i];}
    return true;
}
static double shape(double f,double warp){
    auto peak=[&](double center,double width){const double v=(f-center*warp)/(width*warp);return 1./(1.+v*v);};
    return .08+.9*peak(700,180)+.65*peak(1900,300)+.3*peak(2800,380);
}
static float vowel(double phase,double f0,double form){
    double v=0;for(int k=1;k*f0<4300.;++k)v+=.045*shape(k*f0,form)*std::sin(k*phase);return float(v);
}
static bool qualify(double rate){
    const int n=int(rate*1.75);std::vector<float> src(n),wet,split;double phase=0;std::uint32_t noise=137u;
    const auto at=[&](double t){return int(rate*t);};
    for(int i=0;i<n;++i){
        const double t=i/rate,f=t<.73?146.8324:196.;phase+=2*pi*f/rate;
        if(t<.55||(t>=.73&&t<1.30))src[i]=vowel(phase,f,t<.73?1.:.85);
        else if(t<.73){noise=noise*1664525u+1013904223u;src[i]=float(double(noise>>8)/16777216.-.5)*.12f;}
    }
    Controls c;c.mode=Mode::harmony;c.key=2;c.scale=Scale::naturalMinor;c.voices=3;c.mix=1;c.widener=0;c.lowCutHz=0;c.highCutHz=12000;
    if(!render(src,wet,rate,c,127)||!render(src,split,rate,c,73)||wet!=split)return false;
    const double voiced=rms(wet,at(.30),at(.50)),leak=rms(wet,at(.595),at(.72)),reentry=rms(wet,at(1.05),at(1.25)),tail=rms(wet,at(1.55),n);
    const double seam=diffRms(wet,at(.54),at(.65))/std::max(1.e-9,diffRms(wet,at(.30),at(.50)));
    std::printf("m33_transition,%.0f,%.9g,%.9g,%.9g,%.9g,%.9g\n",rate,voiced,leak,reentry,tail,seam);
    if(voiced<.003||reentry<.003||tail>1.e-5||!std::isfinite(seam))return false;
#ifndef M33_BASELINE
    if(leak>voiced*.35||seam>4.0)return false;
#endif
    const double f0=146.8324,target=174.6141;
    phase=0;src.resize(at(1.1));for(auto& x:src){phase+=2*pi*f0/rate;x=vowel(phase,f0,1.);}
    c.voices=1;
    for(int j=0;j<3;++j){
        c.formant=float(j-1)*.8f;
        if(!render(src,wet,rate,c,127))return false;
        const double warp=std::exp2(.5*c.formant);
        double a=0,b=0,offset=0,err=0;int harmonics=0;std::vector<double> residual;
        for(int k=3;k*target<=3800.;++k){
            const double f=k*target,amp=amplitude(wet,rate,f,at(.65),at(1.05));
            if(amp<1.e-7)continue;
            a+=f*amp*amp;b+=amp*amp;
            const double e=20*std::log10(amp/shape(f,warp));residual.push_back(e);offset+=e;++harmonics;
        }
        if(harmonics<10||b<1.e-8)return false;
        offset/=harmonics;for(double e:residual)err+=(e-offset)*(e-offset);
        std::printf("m33_formant,%.0f,%d,%.9g,%.9g\n",rate,j,a/b,std::sqrt(err/harmonics));
    }
    return true;
}
int main(){
    for(double rate:{32000.,44100.,48000.,96000.,192000.})if(!qualify(rate)){std::fprintf(stderr,"M3.3 FAIL at %.0f Hz\n",rate);return 1;}
    return 0;
}
