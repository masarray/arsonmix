// SPDX-License-Identifier: AGPL-3.0-only
#include "dsp/Engine.h"
#include "SmartState.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>
using namespace rappson;using namespace rappson::dsp;
static void req(bool b,const char* m){if(!b){std::cerr<<"M7B_FAIL "<<m<<'\n';std::exit(1);}}
static void guardModel(){
    constexpr unsigned N=32768;std::array<float,N> x{};
    unsigned protectedFrames=0,periodicFrames=0;
    for(double rate:{32000.,48000.,96000.,192000.}){
        ArticulationGuard g;g.prepare(rate);const unsigned delay=static_cast<unsigned>(rate*.032),now=static_cast<unsigned>(rate*.06);
        for(float hz:{82.f,110.f,220.f,440.f,880.f}){
            for(unsigned i=0;i<N;++i){const double p=2.*pi*hz*i/rate;x[i]=static_cast<float>(.08*std::sin(p)+.12*std::sin(3*p+.3)+.07*std::sin(4*p));}
            g.observe(x,now,delay,static_cast<float>(rate/hz),true);req(g.target()>.98f&&g.stablePeriodic(),"bright periodic vowel passes");++periodicFrames;
        }
        std::uint32_t seed=971;for(auto& y:x){seed=seed*1664525u+1013904223u;y=.12f*(static_cast<float>(seed>>16)/32768.f-1.f);}
        g.observe(x,now,delay,static_cast<float>(rate/220),true);
        req(g.target()<.45f&&!g.stablePeriodic(),"aperiodic consonant protected");++protectedFrames;
        g.observe(x,1,delay,static_cast<float>(rate/220),true);req(g.target()==1.f,"no invalid history access");
    }
    std::cout<<"M7B_GUARD periodic="<<periodicFrames<<" noise="<<protectedFrames<<'\n';
}
static void formantNeutral(){
    FormantEnvelope a;LazyFormantEnvelope b;
    a.prepare(48000);b.prepare(48000);double error=0,reference=0;unsigned exact=0;
    for(int i=0;i<96000;++i){
        const float x=.2f*std::sin(2*pi*220*i/48000.f)+.07f*std::sin(2*pi*660*i/48000.f);
        const float ratio=i<24000||i>72000?1.f:1.15f;
        a.analyse(x,true,ratio);b.analyse(x,true,ratio);const float u=a.process(x,true),v=b.process(x,true);
        req(std::isfinite(v),"finite formant");if(i<24000){req(u==v,"neutral exact");++exact;}
        else if(i>26000){error+=(u-v)*(u-v);reference+=u*u;}
    }
    req(error/reference<1.e-5,"formant automation parity");
    std::cout<<"M7B_FORMANT neutral_exact="<<exact<<" automation_relative_rms="<<std::sqrt(error/reference)<<'\n';
}
struct Result{std::vector<float> y;double noiseError=0,noisePower=0,vowelError=0,vowelPower=0,centre=0,hz=0;unsigned stable=0,voiced=0,dips=0,longDips=0,limited=0;};
static double midiAt(const std::vector<float>& x,double rate,int center){
    const int stride=std::max(1,static_cast<int>(rate/12000.)),lo=static_cast<int>(rate/stride/1400.),hi=static_cast<int>(rate/stride/55.),width=static_cast<int>(rate*.045);
    std::vector<double> q(hi+2);double peak=-1.;
    for(int lag=lo-1;lag<=hi+1;++lag){double xy=0,xx=0,yy=0;for(int i=center-width;i<center+width;i+=stride){const double a=x[i],b=x[i-lag*stride];xy+=a*b;xx+=a*a;yy+=b*b;}q[lag]=xy/std::sqrt(xx*yy+1.e-20);if(lag>=lo&&lag<=hi)peak=std::max(peak,q[lag]);}
    int best=lo;for(int i=lo;i<=hi;++i)if(q[i]>=std::max(.7,peak*.92)&&q[i]>=q[i-1]&&q[i]>=q[i+1]){best=i;break;}
    const double a=q[best-1],b=q[best],c=q[best+1],den=a-2*b+c,lag=best+(std::abs(den)>1.e-9?std::clamp(.5*(a-c)/den,-.5,.5):0.);
    return 69.+12.*std::log2(rate/(stride*lag)/440.);
}
static double formantAmp(double hz,unsigned h,int vowel){
    constexpr double f[3][3]={{750,1150,2500},{300,2250,3000},{420,850,2400}};
    const double fr=h*hz;double p=0;for(unsigned k=0;k<3;++k){const double d=(fr-f[vowel][k])/(k==0?130.:220.);p+=(k==0?1.:.65)/(1+d*d);}
    return p/std::sqrt(h);
}
// Compare measured harmonic spectral shape at independently measured F0
// against a fixed physical formant model, normalized for overall gain.
static double envelopeError(const std::vector<float>& x,double rate,double hz,int vowel){
    const int first=static_cast<int>(rate*.22),n=static_cast<int>(rate*.13);
    std::array<double,24> measured{},expected{};double mp=0,ep=0;
    for(unsigned h=1;h<=24;++h){
        const double omega=2.*pi*h*hz/rate,cs=std::cos(omega),sn=std::sin(omega);
        double c=1,s=0,xc=0,xs=0;
        for(int i=0;i<n;++i){const double w=.5-.5*std::cos(2.*pi*i/(n-1));const double y=x[first+i]*w;xc+=y*c;xs+=y*s;const double nc=c*cs-s*sn;s=s*cs+c*sn;c=nc;}
        measured[h-1]=xc*xc+xs*xs;const double a=formantAmp(hz,h,vowel);expected[h-1]=a*a;mp+=measured[h-1];ep+=expected[h-1];
    }
    double e=0;
    for(unsigned i=0;i<24;++i){const double a=expected[i]/ep,b=measured[i]/std::max(mp,1.e-20);const double db=10.*std::log10(std::max(b,1.e-8)/std::max(a,1.e-8));e+=a*db*db;}
    return std::sqrt(e);
}
static std::vector<float> source(double rate,int note,int vowel){
    const unsigned n=static_cast<unsigned>(rate*1.4);std::vector<float> x(n);
    const double hz=440.*std::exp2((note+.40-69.)/12.);
    // Source-filter vowel model with fixed physical resonances, not a
    // human recording. Distinct formant envelopes and noise consonants.
    std::array<double,24> amp{};double sum=0;
    for(unsigned h=1;h<=amp.size();++h){amp[h-1]=formantAmp(hz,h,vowel);sum+=amp[h-1];}
    double phase=0;std::uint32_t seed=13;float prev=0;
    for(unsigned i=0;i<n;++i){
        const double t=i/rate;const double pitch=t>.64&&t<.9?hz*std::exp2(2./12.):hz;
        phase+=2*pi*pitch/rate;double y=0;for(unsigned h=1;h<=amp.size();++h)y+=amp[h-1]*std::sin(h*phase+.13*h);
        const float a=static_cast<float>(.45*y/sum);
        seed=seed*1664525u+1013904223u;const float noise=static_cast<float>(seed>>16)/32768.f-1.f,high=.07f*(noise-prev);prev=noise;
        // Short consonant between sustained vowels, then longer unvoiced
        // /s/-like interval. Boundaries are known independently of tracker.
        x[i]=(t>.40&&t<.412)||(t>.91&&t<.935)||(t>1.10&&t<1.15)?high:a;
    }
    return x;
}
template<class E> Result render(const std::vector<float>& x,double rate,LatencyMode mode,int note,unsigned input,int block){
    auto e=std::make_unique<E>();req(e->prepare(rate,mode,QualityMode::advanced),"prepare");
    auto s=smartDefaults();s[index(Param::input)]=static_cast<float>(input);s[index(Param::key)]=0;s[index(Param::scale)]=2;s[index(Param::humanize)]=70;s[index(Param::retune)]=3;
    for(unsigned i=0;i<12;++i)s[index(offset(Param::note0,i))]=1.f;
    req(e->trySetParameters(s),"snapshot");Result r;const unsigned lat=e->latencySamples(),hop=static_cast<unsigned>(std::lround(rate*.001));
    r.y=x;r.y.resize(x.size()+lat,0.f);
    for(unsigned at=0;at<r.y.size();){const unsigned n=std::min({static_cast<unsigned>(block),static_cast<unsigned>(r.y.size()-at),hop-at%hop});e->processPrepared(r.y.data()+at,nullptr,n);at+=n;
        if(at%hop==0&&at>=lat){const double t=(at-lat)/rate;const auto m=e->telemetry();if(t>.22&&t<.38){++r.stable;r.voiced+=m.voiced&&m.targetNote==note;r.limited+=m.limited;}}}
    for(unsigned i=0;i<x.size();++i){const float y=r.y[i+lat];req(std::isfinite(y),"finite PCM");const double t=i/rate,d=y-x[i];
        if((t>.402&&t<.410)||(t>.912&&t<.933)||(t>1.102&&t<1.148)){r.noiseError+=d*d;r.noisePower+=x[i]*x[i];}
        if(t>.22&&t<.36){r.vowelError+=d*d;r.vowelPower+=x[i]*x[i];}}
    const double midi=midiAt(r.y,rate,static_cast<int>(rate*.30)+lat);
    r.centre=100*std::abs(midi-note);r.hz=440.*std::exp2((midi-69.)/12.);
    const unsigned w=static_cast<unsigned>(rate*.010);for(unsigned i=lat+w;i+w<r.y.size();i+=w/2){double a=0,b=0;for(unsigned j=0;j<w;++j){a+=x[i+j-lat]*x[i+j-lat];b+=r.y[i+j]*r.y[i+j];}if(a/w>.0001&&b<a*.25)++r.dips;}
    const unsigned longW=std::max(static_cast<unsigned>(rate*.025),static_cast<unsigned>(std::ceil(3.*rate/(440.*std::exp2((note-69.)/12.)))));
    for(unsigned i=lat+longW;i+longW<r.y.size();i+=w/2){double a=0,b=0;for(unsigned j=0;j<longW;++j){a+=x[i+j-lat]*x[i+j-lat];b+=r.y[i+j]*r.y[i+j];}if(a/longW>.0001&&b<a*.25)++r.longDips;}
    r.y.erase(r.y.begin(),r.y.begin()+lat);return r;
}
#ifdef RAPPSON_M7B9_REGRESSION
[[maybe_unused]] static void overlapModel(){
    using S=armix::harmony::PitchSynchronousVoice<32768,1>;
    constexpr unsigned N=32768;std::array<float,N> history{};
    double worst=0.;unsigned tested=0;
    for(double rate:{32000.,48000.,96000.})for(double hz:{110.3,220.7,329.4})for(float ratio:{.97f,1.03f}){
        S shifter;history.fill(0.f);
        const float period=static_cast<float>(rate/hz),delay=static_cast<float>(rate*.032);
        const unsigned n=static_cast<unsigned>(rate*.40);
        std::vector<float> pcm(n);
        unsigned covered=0,count=0;
        for(unsigned i=0;i<n;++i){
            const double p=2.*pi*hz*i/rate;
            history[i&(N-1)]=static_cast<float>(.08*std::sin(p)+.22*std::sin(2*p+.3)+.12*std::sin(3*p+.7));
            const auto o=shifter.process(0,i,i&(N-1),history,period,ratio,delay,1.f,true,true,true,true,true,true,true,nullptr,false,true,true,false,true,true,true);
            pcm[i]=o.sample;req(std::isfinite(o.sample),"overlap finite PCM");
            if(i>rate*.15){++count;covered+=o.ready&&o.coverage>.99f;}
        }
        const double measured=midiAt(pcm,rate,static_cast<int>(rate*.28));
        const double expected=69.+12.*std::log2(hz*ratio/440.);
        const double err=100.*std::abs(measured-expected);worst=std::max(worst,err);
        req(covered>=count*.995,"compact overlap has complete stationary support");
        req(err<12.,"independent compact-overlap F0");
        ++tested;
    }
    std::cout<<"M7B10_OVERLAP tested="<<tested<<" worst_cents="<<worst<<'\n';
}
#endif
int main(){
#ifdef RAPPSON_M7B9_REGRESSION
    // Compact-overlap fixture is retained for offline ablation, not rerun.
    using Candidate=AccuracyFocusedEngine;
#else
    using Candidate=M7BFocusedEngine;
#endif
    guardModel();formantNeutral();double oldNoise=0,newNoise=0,power=0,oldPitch=0,newPitch=0,oldEnvelope=0,newEnvelope=0;
    unsigned oldDips=0,newDips=0,oldLong=0,newLong=0,cases=0;
    for(double rate:{32000.,48000.,96000.})for(int note:{40,45,57,69})for(int vowel:{0,1,2}){
        const unsigned input=note<57?2:1;const auto x=source(rate,note,vowel);
        const auto a=render<M7AFocusedEngine>(x,rate,LatencyMode::balanced32,note,input,64);
        const auto b=render<ArticulationFocusedEngine>(x,rate,LatencyMode::balanced32,note,input,64);
        const auto lazy=render<ArticulationLazyFocusedEngine>(x,rate,LatencyMode::balanced32,note,input,257);
        const auto c=render<Candidate>(x,rate,LatencyMode::balanced32,note,input,64);
        const auto partition=render<Candidate>(x,rate,LatencyMode::balanced32,note,input,257);
        req(b.y==lazy.y,"default formant neutral exact");req(c.y==partition.y,"candidate partition exact");
        req(a.voiced==c.voiced&&a.voiced>=a.stable*.9,"supported detector/target unchanged");
        const double ae=envelopeError(a.y,rate,a.hz,vowel),ce=envelopeError(c.y,rate,c.hz,vowel);
        req(c.centre<=a.centre+5.,"stable pitch noninferiority");req(ce<=ae+.25,"fixed-formant shape noninferiority");
        oldNoise+=a.noiseError;newNoise+=c.noiseError;power+=a.noisePower;oldDips+=a.dips;newDips+=c.dips;
        oldLong+=a.longDips;newLong+=c.longDips;oldPitch+=a.centre;newPitch+=c.centre;oldEnvelope+=ae;newEnvelope+=ce;++cases;
        std::cout<<"M7B_CASE rate="<<rate<<" note="<<note<<" vowel="<<vowel<<" old_pitch="<<a.centre<<" new_pitch="<<c.centre<<" old_envelope_db="<<ae<<" new_envelope_db="<<ce<<" old_dips="<<a.dips<<" new_dips="<<c.dips<<" old_long_dips="<<a.longDips<<" new_long_dips="<<c.longDips<<'\n';
    }
    std::cout<<"M7B_SUMMARY cases="<<cases<<" old_noise_nrmse="<<std::sqrt(oldNoise/power)<<" new_noise_nrmse="<<std::sqrt(newNoise/power)<<" old_pitch_mean="<<oldPitch/cases<<" new_pitch_mean="<<newPitch/cases<<" old_envelope_mean="<<oldEnvelope/cases<<" new_envelope_mean="<<newEnvelope/cases<<" old_dips="<<oldDips<<" new_dips="<<newDips<<" old_long_dips="<<oldLong<<" new_long_dips="<<newLong<<'\n';
    req(cases==36&&newNoise<oldNoise*.0625,"consonant PCM NRMSE improves at least 75%");
    req(newPitch<oldPitch*.5&&newEnvelope<oldEnvelope*.75,"pitch and envelope benefit");
    req(newDips<oldDips*.6&&oldLong>0&&newLong==0,"period-normalized continuity benefit");
}
