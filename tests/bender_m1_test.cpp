// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/bender/Core.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <chrono>
#include <new>
using arsonmix::bender::Core;using arsonmix::bender::Parameters;
static bool rt=false;static unsigned allocs=0;
void* operator new(std::size_t n){if(rt)++allocs;if(void* p=std::malloc(n))return p;throw std::bad_alloc();}
void operator delete(void* p) noexcept {std::free(p);} void operator delete(void* p,std::size_t) noexcept {std::free(p);}
static constexpr double pi=3.141592653589793;
static double amplitude(const std::vector<float>& x,double hz,int start,int end,double rate){double a=0,b=0;for(int i=start;i<end;i++){double t=2*pi*hz*i/rate;a+=x[i]*std::cos(t);b+=x[i]*std::sin(t);}return 2*std::hypot(a,b)/(end-start);}
static double estimate(const std::vector<float>& x,double target,int start,int end,double rate){double best=0,hz=0;for(int i=-80;i<=80;i++){double f=target*std::exp2(i/1200.);double a=amplitude(x,f,start,end,rate);if(a>best){best=a;hz=f;}}return 1200*std::log2(hz/target);}
int main(int argc,char** argv){constexpr int rate=48000;int failures=0;Core core;
    for(int f:{80,110,220,440})for(int st:{-12,-7,3,12}){
        if(!core.prepare(rate)||!core.setParameters(Parameters{float(st),0,1,50,false}))return 2;
        std::vector<float> x(rate);for(int i=0;i<rate;i++){double t=2*pi*f*i/rate;x[i]=float(.15*std::sin(t)+.07*std::sin(2*t)+.03*std::sin(3*t));}
        std::vector<double> timing;timing.reserve(750);for(int i=0;i<rate;i+=64){auto a=std::chrono::steady_clock::now();rt=true;core.process(x.data()+i,64);rt=false;timing.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-a).count());}
        std::sort(timing.begin(),timing.end());double target=f*std::exp2(st/12.);double cents=estimate(x,target,24000,48000,rate);double amp=amplitude(x,target,24000,48000,rate);bool pass=std::abs(cents)<=15&&amp>.01;failures+=!pass;
        std::printf("pitch %d %+d: %.1f cents, amplitude %.4f, lock %.2f ms, p99 %.1f us, max %.1f us %s\n",f,st,cents,amp,core.firstLockSamples()/48.,timing[742],timing.back(),pass?"PASS":"FAIL");
    }
    // Spectral envelope proxy: vowel-like harmonic resonance centered at 800 Hz, fixed F0.
    for(int st:{-12,0,12}){core.prepare(rate);core.setParameters(Parameters{0,float(st),1,50,false});std::vector<float> x(rate);
        for(int i=0;i<rate;i++){double t=2*pi*100*i/rate;for(int k=1;k<=40;k++){double f=k*100.;x[i]+=float(.08*std::exp(-.5*std::pow((f-800)/240,2))*std::sin(k*t)+.004*std::sin(k*t)/k);}}
        for(int i=0;i<rate;i+=64)core.process(x.data()+i,64);
        double a=0,b=0;for(int k=1;k<=32;k++){double v=amplitude(x,k*100.,24000,48000,rate);a+=k*100*v*v;b+=v*v;}
        double center=a/b,target=800*std::exp2(st/12.);double cents=estimate(x,100,24000,48000,rate);
        bool pass=std::abs(center/target-1)<.12&&std::abs(cents)<=15;failures+=!pass;
        std::printf("formant %+d: spectral centroid %.1f Hz, F0 error %.1f cents %s\n",st,center,cents,pass?"PASS":"FAIL");
    }
    // Exact neutral, partition invariance, finite silence, no allocations.
    std::vector<float> input(48000),a,b;for(int i=0;i<48000;i++)input[i]=float(.12*std::sin(i*.023)+.02*std::sin(i*.241));a=b=input;core.prepare(rate);core.process(a.data(),int(a.size()));bool neutral=a==input;
    core.prepare(rate);core.setParameters(Parameters{7,-3,1,50,false});core.process(a.data(),int(a.size()));core.prepare(rate);core.setParameters(Parameters{7,-3,1,50,false});for(int i=0;i<48000;i+=127)core.process(b.data()+i,std::min(127,48000-i));bool partition=a==b;
    std::vector<float> z(48000);core.prepare(rate);core.setParameters(Parameters{12,12,1,50,false});core.process(z.data(),int(z.size()));bool silence=std::all_of(z.begin(),z.end(),[](float v){return v==0;});
    std::printf("neutral %d partition %d silence %d allocation %u storage %zu transport %d\n",neutral,partition,silence,allocs,core.storageBytes(),core.latencySamples());failures+=!neutral+!partition+!silence+(allocs!=0);
    for(int sr:{44100,48000,88200,96000}){
        core.prepare(sr);core.setParameters(Parameters{0,0,1,50,true});std::vector<float> x(sr);
        for(int i=0;i<sr;++i)x[i]=.15f*std::sin(float(2*pi*220*i/sr));
        for(int i=0;i<sr;i+=64){rt=true;core.process(x.data()+i,std::min(64,sr-i));rt=false;}
        double hz=440*std::exp2((50-69)/12.);double cents=estimate(x,hz,sr/2,sr,sr);
        bool pass=std::abs(cents)<=15&&amplitude(x,hz,sr/2,sr,sr)>.01;failures+=!pass;std::printf("flatten rate %d: %.1f cents %s\n",sr,cents,pass?"PASS":"FAIL");
    }
    core.prepare(rate);core.setParameters(Parameters{7,0,1,50,false});std::vector<float> burst(4800);unsigned rnd=1234;
    for(int i=480;i<1440;++i){rnd^=rnd<<13;rnd^=rnd>>17;rnd^=rnd<<5;burst[i]=.1f*(float(rnd>>8)/8388608.f-1);}
    core.process(burst.data(),int(burst.size()));int onset=-1;double tail=0;
    for(int i=0;i<int(burst.size());++i){if(onset<0&&std::abs(burst[i])>.001f)onset=i;if(i>=4320)tail+=burst[i]*burst[i];}
    bool burstPass=onset>=480&&onset<720&&std::sqrt(tail/480)<.002;failures+=!burstPass;
    std::printf("aperiodic onset %.3f ms after input, tail RMS %.6f %s\n",(onset-480)/48.,std::sqrt(tail/480),burstPass?"PASS":"FAIL");
    // An unpitched consonant is not a new random excitation. Use independent
    // deterministic high-frequency source bursts and compare source/output
    // waveforms in the settled part of each burst, not only their RMS envelope.
    for(int sr:{44100,48000,96000})for(int shift:{-12,7,12}){
        core.prepare(sr);core.setParameters(Parameters{float(shift),0,1,50,false});
        std::vector<float> source(sr/5),output;unsigned seed=0x9ae72db1u;float prev=0;
        for(int i=sr/50;i<sr*3/20;++i){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
            const float n=float(seed>>8)/8388608.f-1.f;source[i]=.08f*(n-prev);prev=n;}
        output=source;for(int i=0;i<int(output.size());i+=64){rt=true;core.process(output.data()+i,std::min(64,int(output.size())-i));rt=false;}
        double xx=0,yy=0,xy=0,tailEnergy=0;for(int i=sr/25;i<sr*7/50;++i){xx+=source[i]*source[i];yy+=output[i]*output[i];xy+=source[i]*output[i];}
        for(int i=sr*19/100;i<int(output.size());++i)tailEnergy+=output[i]*output[i];
        const double corr=xy/std::sqrt(xx*yy+1e-24),gain=std::sqrt(yy/xx),tailRms=std::sqrt(tailEnergy/(output.size()-sr*19/100));
        const bool pass=corr>.90&&gain>.65&&gain<1.15&&tailRms<.002;
        failures+=!pass;std::printf("aperiodic source fidelity %d %+d: corr %.5f gain %.5f tail %.6f %s\n",sr,shift,corr,gain,tailRms,pass?"PASS":"FAIL");
    }
    // Mixed voiced frication: compare the high-frequency *increment* with
    // the injected articulation instead of counting envelope energy alone.
    // Pitch-only processing must not turn a real consonant into unrelated noise.
    {
        Core reference;reference.prepare(rate);reference.setParameters(Parameters{7,0,1,50,false});
        core.prepare(rate);core.setParameters(Parameters{7,0,1,50,false});
        unsigned seed=0x47c9512bu;float last=0,sourceLP=0,differenceLP=0;
        const float alpha=float(-std::expm1(-2*pi*4000/rate));double xx=0,xy=0,yy=0;
        for(int i=0;i<rate/2;++i){
            const double phase=2*pi*200*i/rate;
            float clean=float(.12*std::sin(phase)+.04*std::sin(2*phase)+.02*std::sin(3*phase));
            seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;const float n=float(seed>>8)/8388608.f-1.f;
            const float injected=i>rate/5&&i<rate*2/5?.035f*(n-last):0.f;last=n;
            float mixed=clean+injected;
            rt=true;reference.process(&clean,1);core.process(&mixed,1);rt=false;
            const float diff=mixed-clean;sourceLP+=alpha*(injected-sourceLP);differenceLP+=alpha*(diff-differenceLP);
            if(i>rate/4&&i<rate*7/20){const double x=injected-sourceLP,y=diff-differenceLP;xx+=x*x;xy+=x*y;yy+=y*y;}
        }
        const double corr=xy/std::sqrt(xx*yy+1e-24),gain=std::sqrt(yy/xx);
        const bool pass=corr>.60&&gain>.45&&gain<1.6;failures+=!pass;
        std::printf("voiced articulation increment corr %.5f gain %.5f %s\n",corr,gain,pass?"PASS":"FAIL");
    }
    core.prepare(rate);core.setParameters(Parameters{7,0,1,50,false});std::vector<float> sine(rate);for(int i=0;i<rate;++i)sine[i]=.15f*std::sin(float(2*pi*200*i/rate));
    core.process(sine.data(),rate/2);const double shifted=amplitude(sine,200*std::exp2(7/12.),12000,24000,rate),original=amplitude(sine,200,12000,24000,rate);
    core.setParameters(Parameters{7,0,0,50,false});core.process(sine.data()+rate/2,rate/2);
    bool dry=true;for(int i=rate*3/4;i<rate;++i)dry&=sine[i]==.15f*std::sin(float(2*pi*200*i/rate));
    bool leak=shifted>.01&&original/shifted<.03;failures+=!dry+!leak+(allocs!=0);
    std::printf("original/target %.5f, settled dry exact %d, allocations %u %s\n",original/shifted,dry,allocs,leak&&dry?"PASS":"FAIL");
    // Onset acceptance across source phase and supported-rate boundaries.
    // A fast but wrong octave lock is NOT counted as low-latency success.
    int onsetCases=0,onsetFailures=0;double worstStartup=0,worstSteady=0;
    for(int sr:{44100,48000,96000})for(int f:{65,70,80,110,220,440,900})for(float start:{0.f,.8f,1.6f,2.4f}){
        core.prepare(sr);core.setParameters(Parameters{7,0,1,50,false});
        float firstError=0,steadyError=0;int hits=0;
        for(int i=0;i<sr/3;++i){const float t=float(2*pi)*f*i/sr+start;float x=.15f*std::sin(t)+.07f*std::sin(2*t)+.03f*std::sin(3*t);
            rt=true;core.process(&x,1);rt=false;
            const float hz=core.detectedHz();if(hz>0){const float e=std::abs(1200*std::log2(hz/f));if(i<sr/10)firstError=std::max(firstError,e);else{steadyError=std::max(steadyError,e);++hits;}}
        }
        const bool pass=core.firstLockSamples()>0&&core.firstCycleSamples()>=core.firstLockSamples()&&core.firstSettledVoicingSamples()>=core.firstCycleSamples()&&core.firstCycleSamples()<unsigned(sr*.035)&&firstError<100&&steadyError<50&&hits>=sr/5;
        ++onsetCases;onsetFailures+=!pass;worstStartup=std::max(worstStartup,double(firstError));worstSteady=std::max(worstSteady,double(steadyError));
        if(!pass)std::printf("onset FAIL %d Hz @%d phase %.2f: error %.2f / %.2f cents coverage %d\n",f,sr,start,firstError,steadyError,hits);
    }
    failures+=onsetFailures;
    std::printf("onset %d/%d cases, worst startup %.2f / steady %.2f cents\n",onsetCases-onsetFailures,onsetCases,worstStartup,worstSteady);
    // Ground-truth continuously moving F0; no offline pitch tracker is needed
    // for this readback regression. Independent output PCM oracle is optional.
    core.prepare(rate);core.setParameters(Parameters{7,0,1,50,false});
    std::vector<double> errors;errors.reserve(rate*3);double phase=0;int valid=0,total=0;
    for(int i=0;i<rate*3;++i){const double t=double(i)/rate,hz=105*std::exp2((6*std::sin(2*pi*.33*t)+.65*std::sin(2*pi*5.2*t))/12);phase+=2*pi*hz/rate;
        float x=float(.13*std::sin(phase)+.06*std::sin(2*phase)+.035*std::sin(3*phase));rt=true;core.process(&x,1);rt=false;
        if(i>rate/10){++total;const float h=core.detectedHz();if(h>0){++valid;errors.push_back(std::abs(1200*std::log2(h/hz)));}}
    }
    std::sort(errors.begin(),errors.end());const double median=errors.empty()?1e9:errors[errors.size()/2],p95=errors.empty()?1e9:errors[errors.size()*95/100];
    const bool glidePass=valid>=.99*total&&median<10&&p95<35;failures+=!glidePass+(allocs!=0);
    std::printf("glide tracker median %.2f / p95 %.2f cents coverage %.3f%% allocations %u %s\n",median,p95,100.*valid/total,allocs,glidePass?"PASS":"FAIL");
    // Connected vowel -> consonant/silence -> different vowel. A retained
    // prior pitch must not prevent real reacquisition. Hann-weight the PCM
    // oracle to avoid counting finite-window sidelobes as source leakage.
    int reentryCases=0,reentryFailures=0,reentryWrong=0;
    double reentrySum=0,reentryWorst=0;
    for(int sr:{44100,48000,96000})for(int f:{80,150,220,440})for(int gap:{20,60,180}){
        core.prepare(sr);core.setParameters(Parameters{7,0,1,50,false});
        unsigned random=12345;float last=0;
        auto render=[&](float x){rt=true;core.process(&x,1);rt=false;return x;};
        for(int i=0;i<sr/6;++i){const double t=2*pi*180*i/sr;render(float(.12*std::sin(t)+.04*std::sin(2*t)+.02*std::sin(3*t)));}
        for(int i=0;i<sr*gap/1000;++i){random^=random<<13;random^=random>>17;random^=random<<5;const float x=float(random>>8)/8388608.f-1;render(gap==180?0.f:.05f*(x-last));last=x;}
        int streak=0,first=-1,late=0,wrong=0,after=0;double shiftedRe=0,shiftedIm=0,dryRe=0,dryIm=0;
        const double target=f*std::exp2(7./12);
        for(int i=0;i<sr/6;++i){const double t=2*pi*f*i/sr;const float y=render(float(.12*std::sin(t)+.04*std::sin(2*t)+.02*std::sin(3*t)));
            const float hz=core.detectedHz();const double error=hz>0?std::abs(1200*std::log2(hz/f)):1e5;const bool ok=error<50;
            if(ok){if(++streak>=sr/250&&first<0)first=i-streak+1;}else streak=0;
            if(i>=sr*.035){++after;if(ok)++late;if(hz>0&&error>300)++wrong;}
            if(i>=sr*.07){const double w=.5-.5*std::cos(2*pi*(i-sr*.07)/(sr/6-sr*.07));shiftedRe+=w*y*std::cos(2*pi*target*i/sr);shiftedIm+=w*y*std::sin(2*pi*target*i/sr);dryRe+=w*y*std::cos(t);dryIm+=w*y*std::sin(t);}
        }
        const double transformed=std::hypot(shiftedRe,shiftedIm),raw=std::hypot(dryRe,dryIm);
        const bool pass=first>=0&&first<sr*.035&&late>.98*after&&wrong==0&&transformed>.01*(sr/6-sr*.07)&&raw<.05*transformed;
        const double ms=first<0?1000./6:1000.*first/sr;
        ++reentryCases;reentryFailures+=!pass;reentryWrong+=wrong;reentrySum+=ms;reentryWorst=std::max(reentryWorst,ms);
        if(!pass)std::printf("reentry FAIL %d Hz @%d gap %d: first %.2f ms coverage %.3f wrong %d\n",f,sr,gap,ms,1.*late/after,wrong);
    }
    failures+=reentryFailures+(allocs!=0);
    std::printf("reentry %d/%d cases, mean %.2f ms worst %.2f ms, late wrong samples %d, allocations %u\n",reentryCases-reentryFailures,reentryCases,reentrySum/reentryCases,reentryWorst,reentryWrong,allocs);
    if(argc==3||argc==5){std::FILE* in=std::fopen(argv[1],"rb"),*out=std::fopen(argv[2],"wb");if(!in||!out)return 3;core.prepare(rate);core.setParameters(Parameters{argc==5?float(std::atof(argv[3])):7.f,argc==5?float(std::atof(argv[4])):4.f,1,50,false});float buf[64];std::size_t n;while((n=std::fread(buf,sizeof(float),64,in))!=0){core.process(buf,int(n));std::fwrite(buf,sizeof(float),n,out);}std::fclose(in);std::fclose(out);}
    // Natural source dynamics: connected vowel with a 12 dB modulation
    // depth. Track both low and high level, not only a stationary pitch.
    for(int st:{-7,7}){
        constexpr int sr=48000;std::vector<float> dry(sr*2),wet;
        for(int i=0;i<int(dry.size());++i){
            const double sec=double(i)/sr,p=2*pi*180*sec;
            const double envelope=.125+.075*std::sin(2*pi*5*sec);
            dry[i]=float(envelope*(std::sin(p)+.3*std::sin(2*p)+.15*std::sin(3*p)));
        }
        wet=dry;core.prepare(sr);core.setParameters(Parameters{float(st),0,1,50,false});
        for(int i=0;i<int(wet.size());i+=64){rt=true;core.process(wet.data()+i,std::min(64,int(wet.size())-i));rt=false;}
        double xx=0,yy=0,xy=0,mx=0,my=0;int n=0;
        for(int i=sr/5;i+480<int(dry.size())-sr/10;i+=480){
            double a=0,b=0;
            for(int k=i;k<i+480;k++){a+=dry[k]*dry[k];b+=wet[k]*wet[k];}
            a=std::sqrt(a/480);b=std::sqrt(b/480);
            xx+=a*a;yy+=b*b;xy+=a*b;mx+=a;my+=b;++n;
        }
        const double corr=(xy-mx*my/n)/std::sqrt((xx-mx*mx/n)*(yy-my*my/n)+1e-20);
        const double gain=std::sqrt(yy/xx);
        const bool pass=corr>.90&&gain>.65&&gain<1.35&&allocs==0;
        failures+=!pass;
        std::printf("connected vowel dynamics %+d: corr %.5f gain %.5f allocations %u %s\n",st,corr,gain,allocs,pass?"PASS":"FAIL");
    }
    // Carrier integrity: source-frequency envelope ripple must not create
    // strong sidebands on a separately transposed stationary carrier.
    for(int hz:{110,220}){
        core.prepare(rate);core.setParameters(Parameters{7,0,1,50,false});
        std::vector<float> x(rate);
        for(int i=0;i<rate;++i)x[i]=float(.2*std::sin(2*pi*hz*i/rate));
        for(int i=0;i<rate;i+=64){rt=true;core.process(x.data()+i,64);rt=false;}
        const double target=hz*std::exp2(7/12.);
        const double fundamental=amplitude(x,target,rate/2,rate,rate);
        const double side=std::max(amplitude(x,std::abs(target-2*hz),rate/2,rate,rate),
                                   amplitude(x,target+2*hz,rate/2,rate,rate));
        const double ratio=side/std::max(fundamental,1e-12);
        const bool pass=fundamental>.01&&ratio<.12&&allocs==0;
        failures+=!pass;
        std::printf("carrier modulation %d Hz +7: side/target %.6f %s\n",hz,ratio,pass?"PASS":"FAIL");
    }
    // Continuous source with changing spectral envelope and amplitude.
    // No actual silence between vowels: do not confuse gain changes with
    // loss of periodicity. Measure attenuated frames independently of F0.
    for(int sr:{44100,48000,96000})for(int st:{-7,7}){
        core.prepare(sr);core.setParameters(Parameters{float(st),0,1,50,false});
        const int n=sr*2,frame=sr/100;double ph=0,xx=0,yy=0;int low=0,frames=0,locked=0,total=0;
        for(int i=0;i<n;++i){
            const double sec=double(i)/sr;
            const double hz=140+28*std::sin(2*pi*1.1*sec);
            ph+=2*pi*hz/sr;
            const double a=.115+.085*std::sin(2*pi*4.7*sec);
            const double colour=.5+.45*std::sin(2*pi*3.3*sec);
            const float x=float(a*(std::sin(ph)+colour*.65*std::sin(2*ph)+(.9-colour)*.5*std::sin(3*ph)));
            float y=x;rt=true;core.process(&y,1);rt=false;
            if(i>=sr/10){
                xx+=x*x;yy+=y*y;++total;const float f=core.detectedHz();
                if(f>0&&std::abs(1200*std::log2(f/hz))<100)++locked;
                if(total%frame==0){++frames;if(yy<.0625*xx)++low;xx=yy=0;}
            }
        }
        const bool pass=locked>.94*total&&low<=1&&allocs==0;
        failures+=!pass;
        std::printf("connected phoneme continuity %d %+d: correct lock %.3f%% low frames %d/%d %s\n",sr,st,100.*locked/total,low,frames,pass?"PASS":"FAIL");
    }
    // Actual Warm Vocal path, continuous changing vowel plus breath/noise.
    // Retain existing +/-12 centroid gate above; don't change its threshold.
    for(int sr:{44100,48000,88200,96000})for(float st:{-7.f,-1.5f,1.5f,7.f}){
        const int n=sr*2,frame=sr/100;
        std::vector<float> dry(n),out;double ph=0;
        unsigned noise=12345;
        for(int i=0;i<n;++i){
            const double sec=double(i)/sr,hz=160+30*std::sin(2*pi*1.3*sec);
            ph+=2*pi*hz/sr;noise=1664525u*noise+1013904223u;
            const float breath=float((noise>>8)/16777216.0-.5)*.016f;
            dry[i]=float((.12+.06*std::sin(2*pi*4*sec))*(std::sin(ph)+.35*std::sin(2*ph)+.2*std::sin(3*ph)))+breath;
        }
        out=dry;core.prepare(sr);core.setParameters(Parameters{0,st,1,50,false});
        for(int i=0;i<n;i+=127){rt=true;core.process(out.data()+i,std::min(127,n-i));rt=false;}
        int lost=0;double dryPower=0,wetPower=0;
        for(int i=0;i+frame<=n;i+=frame){
            double a=0,b=0;for(int k=i;k<i+frame;++k){a+=dry[k]*dry[k];b+=out[k]*out[k];}
            dryPower+=a;wetPower+=b;lost+=b<.0625*a;
        }
        const double gain=std::sqrt(wetPower/dryPower);
        const bool pass=lost==0&&gain>.4&&gain<2.5&&out!=dry&&allocs==0&&std::all_of(out.begin(),out.end(),[](float v){return std::isfinite(v);});
        failures+=!pass;std::printf("source formant continuity %d %+.1f: low frames %d gain %.5f %s\n",sr,st,lost,gain,pass?"PASS":"FAIL");
    }
    std::printf("pitch/contract failures %d\n",failures);return failures?1:0;
}
