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
int main(){
    guardModel();formantNeutral();double oldNoise=0,newNoise=0,power=0,oldPitch=0,newPitch=0;unsigned oldDips=0,newDips=0,phaseDips=0,supported=0,cases=0;double phaseNoise=0,phasePitch=0,oldEnvelope=0,newEnvelope=0,phaseEnvelope=0,lowOld=0,lowNew=0,lowPhase=0;unsigned lowCases=0;unsigned periodicDips=0,naturalDips=0,oldLong=0,newLong=0,phaseLong=0,periodicLong=0,naturalLong=0;double periodicNoise=0,naturalNoise=0,periodicPitch=0,naturalPitch=0,periodicEnvelope=0,naturalEnvelope=0;
    for(double rate:{32000.,48000.,96000.})for(int note:{40,45,57,69})for(int vowel:{0,1,2}){
        const unsigned input=note<57?2:1;const auto x=source(rate,note,vowel);
        const auto a=render<M7AFocusedEngine>(x,rate,LatencyMode::balanced32,note,input,64);
        const auto b=render<ArticulationFocusedEngine>(x,rate,LatencyMode::balanced32,note,input,64);
        const auto c=render<M7BFocusedEngine>(x,rate,LatencyMode::balanced32,note,input,257);
        const auto phase=render<PhaseDilatedFocusedEngine>(x,rate,LatencyMode::balanced32,note,input,64);
        const auto periodic=render<PeriodicTransientFocusedEngine>(x,rate,LatencyMode::balanced32,note,input,64);
        const auto natural=render<NaturalFocusedEngine>(x,rate,LatencyMode::balanced32,note,input,257);
        periodicDips+=periodic.dips;naturalDips+=natural.dips;periodicNoise+=periodic.noiseError;naturalNoise+=natural.noiseError;periodicPitch+=periodic.centre;naturalPitch+=natural.centre;
        oldLong+=a.longDips;newLong+=c.longDips;phaseLong+=phase.longDips;periodicLong+=periodic.longDips;naturalLong+=natural.longDips;
        phaseDips+=phase.dips;phaseNoise+=phase.noiseError;phasePitch+=phase.centre;
        const auto ae=envelopeError(a.y,rate,a.hz,vowel),ce=envelopeError(c.y,rate,c.hz,vowel),pe=envelopeError(phase.y,rate,phase.hz,vowel);
        const auto qe=envelopeError(periodic.y,rate,periodic.hz,vowel),ne=envelopeError(natural.y,rate,natural.hz,vowel);periodicEnvelope+=qe;naturalEnvelope+=ne;
        oldEnvelope+=ae;newEnvelope+=ce;phaseEnvelope+=pe;if(note<57){++lowCases;lowOld+=ae;lowNew+=ce;lowPhase+=pe;}
        req(b.y==c.y,"default formant neutral and partition exact");req(a.voiced==c.voiced,"detector/target unchanged");
        oldNoise+=a.noiseError;newNoise+=c.noiseError;power+=a.noisePower;oldDips+=a.dips;newDips+=c.dips;++cases;
        if(a.voiced>=a.stable*.9&&a.centre<50){++supported;oldPitch+=a.centre;newPitch+=c.centre;req(c.centre<=a.centre+5.,"supported stable pitch noninferiority");}
        std::cout<<"M7B_CASE rate="<<rate<<" note="<<note<<" vowel="<<vowel<<" old_noise_error="<<a.noiseError<<" new_noise_error="<<c.noiseError<<" old_pitch="<<a.centre<<" new_pitch="<<c.centre<<" old_dips="<<a.dips<<" new_dips="<<c.dips<<" phase_dips="<<phase.dips<<" phase_pitch="<<phase.centre<<" periodic_dips="<<periodic.dips<<" natural_dips="<<natural.dips<<" old_long_dips="<<a.longDips<<" phase_long_dips="<<phase.longDips<<" natural_long_dips="<<natural.longDips<<" natural_pitch="<<natural.centre<<" periodic_pitch="<<periodic.centre<<" natural_envelope_db="<<ne<<" periodic_envelope_db="<<qe<<" old_envelope_db="<<ae<<" candidate_envelope_db="<<ce<<" phase_envelope_db="<<pe<<" voiced="<<a.voiced<<"/"<<a.stable<<" limited="<<a.limited<<'\n';
    }
    std::cout<<"M7B_SUMMARY cases="<<cases<<" supported="<<supported<<" old_noise_nrmse="<<std::sqrt(oldNoise/power)<<" new_noise_nrmse="<<std::sqrt(newNoise/power)<<" old_pitch_mean="<<oldPitch/std::max(1u,supported)<<" new_pitch_mean="<<newPitch/std::max(1u,supported)<<" old_dips="<<oldDips<<" new_dips="<<newDips<<" phase_dips="<<phaseDips<<" phase_noise_nrmse="<<std::sqrt(phaseNoise/power)<<" phase_pitch_mean="<<phasePitch/cases<<" old_envelope_mean="<<oldEnvelope/cases<<" new_envelope_mean="<<newEnvelope/cases<<" phase_envelope_mean="<<phaseEnvelope/cases<<" low_old_envelope="<<lowOld/lowCases<<" low_new_envelope="<<lowNew/lowCases<<" low_phase_envelope="<<lowPhase/lowCases<<" periodic_dips="<<periodicDips<<" natural_dips="<<naturalDips<<" old_long_dips="<<oldLong<<" new_long_dips="<<newLong<<" phase_long_dips="<<phaseLong<<" periodic_long_dips="<<periodicLong<<" natural_long_dips="<<naturalLong<<" periodic_noise_nrmse="<<std::sqrt(periodicNoise/power)<<" natural_noise_nrmse="<<std::sqrt(naturalNoise/power)<<" periodic_pitch_mean="<<periodicPitch/cases<<" natural_pitch_mean="<<naturalPitch/cases<<" periodic_envelope_mean="<<periodicEnvelope/cases<<" natural_envelope_mean="<<naturalEnvelope/cases<<'\n';
    req(supported>=18&&newNoise<oldNoise,"consonant benefit");req(newDips<=oldDips+3,"continuity aggregate");
}
