// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/key_control/KeyControlCore.h"
#include "../engine/builtin_fx/key_control/PrecisionStreamCandidate.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <numbers>
#include <limits>
#include <numeric>
#include <vector>
#include <string_view>

// Allocation counter on the actual processing thread; all preparation,
// vectors and measurement storage are outside the guarded region.
static thread_local bool onAudio=false;
static thread_local std::size_t allocations=0;
void* operator new(std::size_t n) {
    if(onAudio)++allocations;
    if(auto* p=std::malloc(n?n:1))return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}
void operator delete[](void* p,std::size_t) noexcept{std::free(p);}

using Core=armix::builtin_fx::key_control::Core;
constexpr double pi=std::numbers::pi;
template<class DSP>
static bool process(DSP& core,float* l,float* r,int n){
    onAudio=true;const bool ok=core.process(l,r,n);onAudio=false;
    return ok;
}
static void neutral(int rate,int block){
    Core core;assert(core.prepare(rate,block));
    const int delay=core.latency(),n=delay+rate/3;
    assert(delay>=int(rate*.115)&&delay<=int(rate*.125));
    std::vector<float> l(n),r(n),original(n),other(n);
    for(int i=0;i<n;++i){l[i]=original[i]=float(.3*std::sin(.017*i));r[i]=other[i]=float(.2*std::cos(.03*i));}
    for(int pos=0;pos<n;){const int count=std::min(block,n-pos);assert(process(core,l.data()+pos,r.data()+pos,count));pos+=count;}
    for(int i=0;i<n;++i){
        assert(l[i]==(i<delay?0.f:original[i-delay]));
        assert(r[i]==(i<delay?0.f:other[i-delay]));
    }
    assert(!core.setKey(-7)&&!core.setKey(7)&&!core.setInitialKey(2));
    std::printf("neutral %d/%d: bit exact, fixed delay=%d (%.2f ms)\n",rate,block,delay,1000.*delay/rate);
}
// Hann-windowed sinusoidal projection, independent of zero-crossing count.
static double dominantFrequency(const std::vector<float>& x,int rate,double expected){
    const int start=rate,end=rate*2;
    std::vector<double> window(rate);
    for(int i=0;i<rate;++i)window[i]=x[start+i]*(.5-.5*std::cos(2*pi*i/(rate-1)));
    auto power=[&](double hz){
        const double omega=2*pi*hz/rate,coeff=2*std::cos(omega);
        double a=0,b=0;
        for(int i=start;i<end;++i){double v=window[i-start]+coeff*a-b;b=a;a=v;}
        return a*a+b*b-coeff*a*b;
    };
    double best=expected,peak=-1;
    // Search +/- 30 cents first, then refine the strongest local peak.
    for(int c=-30;c<=30;++c){
        const double f=expected*std::pow(2.,c/1200.);
        const double p=power(f);if(p>peak){peak=p;best=f;}
    }
    const double delta=best*(std::pow(2.,1./1200.)-1);
    double lo=best-delta,hi=best+delta;
    for(int i=0;i<22;++i){const double a=(2*lo+hi)/3,b=(lo+2*hi)/3;if(power(a)<power(b))lo=a;else hi=b;}
    return (lo+hi)*.5;
}
template<class DSP=Core>
static bool pitch(int rate,int block,int key,double sourceHz=440.){
    DSP core;assert(core.prepare(rate,block,key));
    const int n=rate*2;std::vector<float> l(n),r(n);
    for(int i=0;i<n;++i){l[i]=float(.35*std::sin(2*pi*sourceHz*i/rate));r[i]=-l[i];}
    std::vector<double> times;times.reserve(n/block+2);
    for(int pos=0;pos<n;){
        const int count=std::min(block,n-pos);
        const auto begin=std::chrono::steady_clock::now();
        assert(process(core,l.data()+pos,r.data()+pos,count));
        times.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-begin).count());
        pos+=count;
    }
    int crossings=0;double first=0,last=0,energy=0,xy=0,x2=0,y2=0;
    for(int i=rate;i<n;++i){
        assert(std::isfinite(l[i])&&std::isfinite(r[i]));
        if(l[i]>0&&l[i-1]<=0){
            const double crossing=i-1-double(l[i-1])/(double(l[i])-l[i-1]);
            if(crossings++==0)first=crossing;
            last=crossing;
        }
        energy+=l[i]*l[i];xy+=l[i]*r[i];x2+=l[i]*l[i];y2+=r[i]*r[i];
    }
    const double expected=sourceHz*std::pow(2.,key/12.);
    assert(crossings>2&&last>first);
    const double hz=rate*(crossings-1)/(last-first);
    const double cents=1200*std::log2(dominantFrequency(l,rate,expected)/expected);
    const double crossingCents=1200*std::log2(hz/expected);
    const double correlation=xy/std::sqrt(x2*y2);
    assert(energy>10&&correlation<-.9);
    std::sort(times.begin(),times.end());
    std::printf("pitch %d/%d %+d: %.2f cents, stereo %.5f, p99 %.1fus max %.1fus, deadline %.1fus (reference, not FAT)\n",
        rate,block,key,cents,correlation,times[times.size()*99/100],times.back(),1e6*block/rate);
    std::printf("crossing estimator %.3f cents; spectral accuracy %s\n",crossingCents,std::abs(cents)<2?"PASS":"FAIL");
    return std::abs(cents)<2;
}
static void gestures(int rate,int block){
    Core core;assert(core.prepare(rate,block));
    const int latency=core.latency(),n=rate*5;
    std::vector<float> l(block),r(block);
    float prev=0;double maxJump=0;int silent=0,maxSilent=0;
    int position=0;
    while(position<n){
        const int k=position<rate?0:position<2*rate?6:position<3*rate?-6:position<4*rate?0:3;
        assert(core.setKey(k)&&core.latency()==latency);
        const int count=std::min(block,n-position);
        for(int i=0;i<count;++i){
            const double t=double(position+i)/rate;
            l[i]=float(.3*std::sin(2*pi*220*t)+.12*std::sin(2*pi*660*t));
            r[i]=-l[i];
        }
        assert(process(core,l.data(),r.data(),count));
        for(int i=0;i<count;++i){
            assert(std::isfinite(l[i])&&std::isfinite(r[i]));
            if(position+i>latency+rate/4){
                maxJump=std::max(maxJump,double(std::abs(l[i]-prev)));
                if(std::abs(l[i])<1e-5)maxSilent=std::max(maxSilent,++silent);else silent=0;
            }
            prev=l[i];
        }
        position+=count;
    }
    assert(maxSilent<rate/20); // reject a cold-window dropout on a hot key gesture
    assert(maxJump<.6); // coarse gross-discontinuity guard; not a listening metric
    std::printf("gesture %d/%d: max sample jump %.4f, longest near-zero %d frames\n",rate,block,maxJump,maxSilent);
    // Silence / wake after upstream's silence shortcut, invalid input,
    // nonstandard/oversized blocks and release/reprepare.
    assert(core.setKey(0));
    for(int i=0;i<rate*2/block;++i){
        std::fill(l.begin(),l.end(),0.f);std::fill(r.begin(),r.end(),0.f);
        assert(process(core,l.data(),r.data(),block));
    }
    assert(core.setKey(-3));
    double energy=0;
    for(int pos=0;pos<rate;pos+=block){
        for(int i=0;i<block;++i){l[i]=float(.3*std::sin(2*pi*440*(pos+i)/rate));r[i]=-l[i];}
        if(pos==0)l[0]=std::numeric_limits<float>::quiet_NaN();
        assert(process(core,l.data(),r.data(),block));
        for(int i=0;i<block;++i){assert(std::isfinite(l[i])&&std::isfinite(r[i]));if(pos>rate/2)energy+=l[i]*l[i];}
    }
    assert(energy>10);
    std::vector<float> oversizedL(block*3+7),oversizedR(block*3+7);
    assert(process(core,oversizedL.data(),oversizedR.data(),int(oversizedL.size())));
    core.release();assert(!core.ready()&&!process(core,l.data(),r.data(),block));
    assert(core.prepare(rate,block,-2));
}
template<class DSP=Core>
static std::vector<float> automation(int block){
    constexpr int rate=48000, length=rate*6;
    DSP core;assert(core.prepare(rate,block));
    std::vector<float> l(length),r(length);
    const int events[]={0,48000,96000,144000,192000,240000,length};
    const int keys[]={0,4,-5,0,2,0};
    for(int e=0;e<6;++e){
        assert(core.setKey(keys[e]));
        for(int at=events[e];at<events[e+1];){
            const int n=std::min(block,events[e+1]-at);
            for(int i=at;i<at+n;++i){
                l[i]=float(.18*std::sin(2*pi*113*i/rate)+.1*std::sin(2*pi*391*i/rate));
                r[i]=float(.13*std::cos(2*pi*196*i/rate)+.08*std::sin(2*pi*677*i/rate));
            }
            assert(process(core,l.data()+at,r.data()+at,n));at+=n;
        }
    }
    l.insert(l.end(),r.begin(),r.end());return l;
}
template<class DSP=Core>
static void automationPartition(){
    const auto reference=automation<DSP>(32);
    for(int block:{128,511,2048}){
        auto actual=automation<DSP>(block);
        double err=0,power=0;
        for(size_t i=0;i<actual.size();++i){err+=std::pow(double(actual[i])-reference[i],2);power+=double(reference[i])*reference[i];}
        const double rms=std::sqrt(err/power);
        std::printf("automated pitch/reset partition %d vs 32: %.9f normalized RMS delta\n",block,rms);
        assert(rms<.0001);
    }
}
// Offline algorithm reference, deliberately NOT a live insert backend.
// Bandlimited sample-rate conversion gives an exact pitch ratio; the
// independent 1:1 frequency-map time stretch restores original duration.
// Measure feasibility before designing a variable-ratio live timeline.
static bool resamplingReference(int rate,int key,double sourceHz){
    const double ratio=std::pow(2.,key/12.);
    const int length=rate*2,shortLength=int(std::round(length/ratio));
    std::vector<float> input(length),resampled(shortLength),other(shortLength),l(length),r(length);
    for(int i=0;i<length;++i)input[i]=float(.25*std::sin(2*pi*sourceHz*i/rate));
    constexpr int radius=32;
    const double cutoff=.94*std::min(1.,1./ratio);
    for(int i=0;i<shortLength;++i){
        const double pos=i*ratio;
        const int center=int(std::floor(pos));
        double sum=0,weight=0;
        for(int j=center-radius+1;j<=center+radius;++j){
            const double d=j-pos;
            if(std::abs(d)>=radius)continue;
            const double sinc=std::abs(d)<1e-12?cutoff:std::sin(pi*cutoff*d)/(pi*d);
            const double w=sinc*(.42+.5*std::cos(pi*d/radius)+.08*std::cos(2*pi*d/radius));
            if(j>=0&&j<length)sum+=w*input[j];
            weight+=w;
        }
        resampled[i]=float(sum/weight);other[i]=-resampled[i];
    }
    signalsmith::stretch::SignalsmithStretch<float> stretch{23};
    stretch.presetDefault(2,float(rate),false);
    stretch.setTransposeFactor(1.f);
    stretch.setFormantFactor(1.f/float(ratio),false);
    const float* in[]={resampled.data(),other.data()};
    float* out[]={l.data(),r.data()};
    assert(stretch.exact(in,shortLength,out,length));
    const double expected=sourceHz*ratio;
    const double cents=1200*std::log2(dominantFrequency(l,rate,expected)/expected);
    double energy=0,stereoError=0;
    for(int i=rate;i<length;++i){
        assert(std::isfinite(l[i])&&std::isfinite(r[i]));
        energy+=l[i]*l[i];stereoError+=std::pow(double(l[i])+r[i],2);
    }
    const bool ok=std::abs(cents)<2&&energy>1&&stereoError/(energy+1e-30)<.001;
    std::printf("offline SRC + stretch %d Hz key %+d input %.1f Hz: %.3f cents energy %.3f stereo error %.9f %s\n",rate,key,sourceHz,cents,energy,stereoError/(energy+1e-30),ok?"PASS":"FAIL");
    return ok;
}
int main(int argc,char** argv){
    std::setvbuf(stdout,nullptr,_IONBF,0);
    // Candidate comparison, never used to hide the production profile gate.
    if(argc>1&&std::string_view(argv[1])=="stream"){
        using DSP=armix::builtin_fx::key_control::PrecisionStreamCandidate;
        bool pass=true;
        for(int rate:{44100,48000,88200,96000}){
            DSP neutral;assert(neutral.prepare(rate,32,0));
            const int d=neutral.latency(),length=rate/2+d;
            std::vector<float> l(length),r(length),original(length),other(length);
            for(int i=0;i<length;++i){l[i]=original[i]=float(.1*std::sin(.017*i));r[i]=other[i]=float(.07*std::cos(.022*i));}
            for(int at=0;at<length;){int count=std::min(511,length-at);assert(process(neutral,l.data()+at,r.data()+at,count));at+=count;}
            for(int i=0;i<length;++i){assert(l[i]==(i<d?0.f:original[i-d]));assert(r[i]==(i<d?0.f:other[i-d]));}
            std::printf("precision stream neutral %d: %.2fms bit-exact delay\n",rate,1000.*d/rate);
            for(int key:{-6,-3,1,3,6}){std::printf("precision stream ");pass=pitch<DSP>(rate,128,key)&&pass;}
        }
        for(double hz:{110.,880.})for(int key:{-6,-3,3,6}){
            std::printf("precision stream %.0fHz ",hz);pass=pitch<DSP>(48000,128,key,hz)&&pass;
        }
        automationPartition<DSP>();
        assert(allocations==0);
        std::printf("precision stream accuracy and allocation gate: %s\\n",pass?"PASS":"FAIL");
        return pass?0:1;
    }
    if(argc>1&&std::string_view(argv[1])=="reference"){
        bool pass=true;
        for(int rate:{44100,48000})for(int key:{-6,-3,1,3,6})for(double hz:{110.,440.,880.})
            pass=resamplingReference(rate,key,hz)&&pass;
        std::printf("offline SRC/time stretch reference: %s\\n",pass?"PASS":"FAIL");
        return pass?0:1;
    }
    if(argc>1){
        bool pass=true;
        for(int rate:{44100,48000,88200,96000})for(int key:{-6,-3,1,3,6}){
            std::printf("150ms profile: ");
            pass=pitch<armix::builtin_fx::key_control::BasicCore<120,30>>(rate,128,key)&&pass;
        }
        assert(allocations==0);
        std::printf("150ms candidate accuracy: %s\\n",pass?"PASS":"FAIL");
        return pass?0:1;
    }
    bool pitchPassed=true;
    Core invalid;assert(!invalid.prepare(0,128)&&!invalid.prepare(48000,0)&&!invalid.prepare(48000,128,7));
    for(int rate:{44100,48000,88200,96000}){
        for(int block:{32,128,512,2048})neutral(rate,block);
        for(int key:{-6,-3,1,3,6})pitchPassed=pitch(rate,128,key)&&pitchPassed;
        gestures(rate,128);
    }
    // Additional bass/high tones and every remaining semitone at common rate.
    for(double hz:{110.,880.})for(int key:{-6,-3,3,6})pitchPassed=pitch(48000,128,key,hz)&&pitchPassed;
    for(int key:{-5,-4,-2,-1,2,4,5})pitchPassed=pitch(48000,128,key)&&pitchPassed;
    assert(allocations==0);
    automationPartition();
    assert(allocations==0);
    assert(pitchPassed);
    // Restore before first PCM, then reject unpublished mutation on a live timeline.
    Core restored;assert(restored.prepare(48000,128)&&restored.setInitialKey(3));
    assert(restored.targetKey()==3);float l[32]{},r[32]{};
    assert(process(restored,l,r,32)&&!restored.setInitialKey(2));
    std::printf("KeyControl candidate real PCM PASS; ordinary C++ heap allocations in processing: %zu\n",allocations);
}
