// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyLiveRenderer.h"
#include <cstdio>
#include <memory>
#include <vector>
#include <cstdint>
using namespace arsonmix::harmony_v2;
constexpr double pi=3.14159265358979323846;
static double rms(const std::vector<float>& a,int start,int end){
    double s=0;for(int i=start;i<end;++i)s+=double(a[i])*a[i];return std::sqrt(s/(end-start));
}
static double amp(const std::vector<float>& a,double rate,double f,int start,int end){
    double re=0,im=0;for(int i=start;i<end;++i){double p=2*pi*f*i/rate;re+=a[i]*std::cos(p);im+=a[i]*std::sin(p);}return 2*std::hypot(re,im)/(end-start);
}
static bool onset(double rate,double hz,int profile){
    LivePitch p;p.prepare(rate);p.setExpressive(true);
    const int n=int(rate*.32),window=int(rate*.008);
    std::vector<float> src(n),l,r;
    int first=-1;float firstHz=0;int wrong=0;
    for(int i=0;i<n;++i){
        const double phase=2*pi*hz*i/rate;
        src[i]=float((profile==0?.16:.035)*std::sin(phase)+.08*std::sin(2*phase)+.045*std::sin(3*phase));
        p.push(src[i]);
        if(p.hz()>0){if(first<0){first=i;firstHz=p.hz();}if(i>int(rate*.10)&&std::abs(1200*std::log2(p.hz()/hz))>40)++wrong;}
    }
    if(first<0||wrong>int(rate*.01))return false;
    auto a=std::make_unique<HarmonyLiveRenderer>();
    Controls c;c.mode=Mode::harmony;c.key=0;c.scale=Scale::major;c.voices=1;c.mix=1;c.widener=0;c.lowCutHz=0;c.highCutHz=12000;
    if(!a->prepare(rate)||!a->setControls(c)||a->latencySamples()!=0)return false;
    l=src;r=src;a->process(l.data(),r.data(),n);
    for(int i=0;i<n;++i){if(!std::isfinite(l[i])||l[i]!=r[i])return false;l[i]-=src[i];}
    const double steady=rms(l,int(rate*.22),n);if(steady<.001)return false;
    int wet=-1;for(int i=0;i+2*window<n;i+=std::max(1,int(rate*.0005))){if(rms(l,i,i+window)>=.25*steady&&rms(l,i+window,i+2*window)>=.25*steady){wet=i+window/2;break;}}
    if(wet<0)return false;
    const double error=std::abs(1200*std::log2(firstHz/hz));
    std::printf("m35_onset,%.0f,%.3f,%d,%.6f,%.6f,%.6f,%.9g\n",rate,hz,profile,1000.*first/rate,1000.*wet/rate,error,steady);
    return true;
}
static bool noise(double rate){
    LivePitch p;p.prepare(rate);p.setExpressive(true);std::uint32_t s=317;
    int voiced=0;for(int i=0;i<int(rate*.5);++i){s=s*1664525u+1013904223u;p.push(float(double(s>>8)/16777216.-.5)*.15f);if(p.hz()>0)++voiced;}
    std::printf("m35_noise,%.0f,%d\n",rate,voiced);return voiced==0;
}
static double shape(double f,double warp){
    auto peak=[&](double center,double width){const double v=(f-center*warp)/(width*warp);return 1./(1.+v*v);};
    return .08+.9*peak(700,180)+.65*peak(1900,300)+.3*peak(2800,380);
}
static bool formant(double rate){
    const int n=int(rate*1.15),a=int(rate*.70),b=int(rate*1.10);const double f0=146.8324,target=174.6141;
    std::vector<float> src(n);
    for(int i=0;i<n;++i){double v=0;for(int k=1;k*f0<4300.;++k)v+=.045*shape(k*f0,1.)*std::sin(2*pi*k*f0*i/rate);src[i]=float(v);}
    for(int j=0;j<3;++j){
        auto engine=std::make_unique<HarmonyLiveRenderer>();
        Controls c;c.mode=Mode::harmony;c.key=2;c.scale=Scale::naturalMinor;c.voices=1;c.mix=1;c.widener=0;c.lowCutHz=0;c.highCutHz=12000;c.formant=float(j-1)*.8f;
        if(!engine->prepare(rate)||!engine->setControls(c))return false;
        auto l=src,r=src;engine->process(l.data(),r.data(),n);
        for(int i=0;i<n;++i){if(!std::isfinite(l[i])||l[i]!=r[i])return false;l[i]-=src[i];}
        double centroid=0,energy=0,mean=0;std::vector<double> residual;
        for(int k=3;k*target<=3800.;++k){const double f=k*target,v=amp(l,rate,f,a,b);centroid+=f*v*v;energy+=v*v;const double e=20*std::log10(std::max(1.e-9,v)/shape(f,std::exp2(.5*c.formant)));mean+=e;residual.push_back(e);}
        if(energy<1.e-8)return false;
        mean/=residual.size();double err=0;for(double e:residual)err+=(e-mean)*(e-mean);
        const auto stats=engine->acousticWorkStats();
#ifdef M35_BASELINE
        const auto fits=0ull;
#else
        const auto fits=static_cast<unsigned long long>(engine->acceptedEnvelopeFits(0));
#endif
        std::printf("m35_formant,%.0f,%d,%.9g,%.9g,%llu,%llu,%.6f\n",rate,j,centroid/energy,std::sqrt(err/residual.size()),fits,static_cast<unsigned long long>(stats.sourceFrames),engine->trackedHz());
    }
    return true;
}
int main(){
    for(double rate:{32000.,44100.,48000.,96000.,192000.}){
        if(!noise(rate)||!formant(rate))return 1;
        for(double hz:{82.4069,146.8324,261.6256,440.})for(int profile=0;profile<2;++profile)if(!onset(rate,hz,profile)){std::fprintf(stderr,"M35 onset failure %.0f %.3f %d\n",rate,hz,profile);return 1;}
    }return 0;
}
