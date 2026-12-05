// SPDX-License-Identifier: AGPL-3.0-only
#include "dsp/Engine.h"
#include <iostream>
#include <memory>
#include <vector>
#include <cstdlib>
using namespace rappson;
using namespace rappson::dsp;
static unsigned checks=0;
static void req(bool x,const char* what){++checks;if(!x){std::cerr<<"QUALITY_FAIL "<<what<<std::endl;std::exit(1);}}
static float harmonic(double phase,float fundamental=.05f){
    // Generate in double precision and explicitly round once to the PCM fixture type.
    return static_cast<float>(fundamental*std::sin(phase)+.18f*std::sin(2*phase)+.04f*std::sin(3*phase));
}
static void tracking(){
    for(double rate:{32000.,44100.,48000.,96000.,192000.}){
        PitchTracker p;p.prepare(rate,PitchTracker::Analysis::fastHigh,true);
        unsigned voiced=0,wrong=0,total=0;
        for(unsigned i=0;i<static_cast<unsigned>(rate*.4);++i){
            p.push(harmonic(2.*pi*82.*i/rate),i,3);
            if(i>rate*.15&&i%static_cast<unsigned>(rate*.001)==0){
                ++total;const auto o=p.latest();if(o.hz>0&&o.confidence>=.84f){++voiced;if(o.hz>160)++wrong;}
            }
        }
        std::cout<<"QUALITY_LOW rate="<<rate<<" voiced="<<voiced<<" wrong="<<wrong<<" total="<<total<<std::endl;
        req(wrong==0,"low harmonic fast rejection");
        for(double hz:{220.,330.,440.}){
            p.reset();unsigned good=0,n=0;
            for(unsigned i=0;i<static_cast<unsigned>(rate*.25);++i){
                p.push(harmonic(2.*pi*hz*i/rate,.15f),i,3);
                if(i>rate*.1&&i%static_cast<unsigned>(rate*.001)==0){
                    ++n;const auto o=p.latest();
                    if(o.confidence>=.84f&&std::abs(o.hz-hz)<hz*.025)++good;
                }
            }
            req(good>=n*.95,"high voiced accuracy");
        }
    }
}
static void pitchContour(){
    using P=PitchTracker;using O=P::Observation;
    const O left{100.,220.f,.97f},right{388.,223.199f,.94f};
    const auto middle=P::interpolateVoiced(left,left,right,244.,289.);
    req(std::abs(1200.f*std::log2(middle.hz/220.f)-12.5f)<.02f,"log F0 midpoint");
    req(middle.confidence==right.confidence&&middle.at==244.,"conservative confidence and time");
    const auto same=[&](O a){return a.at==left.at&&a.hz==left.hz&&a.confidence==left.confidence;};
    req(same(P::interpolateVoiced(left,left,{388.,0.f,0.f},244.,289.)),"no unvoiced bridge");
    req(same(P::interpolateVoiced(left,left,{388.,233.f,.83f},244.,289.)),"no weak-confidence bridge");
    req(same(P::interpolateVoiced(left,left,{388.,440.f,.99f},244.,289.)),"no octave bridge");
    req(same(P::interpolateVoiced(left,left,{388.,230.f,.99f},244.,289.)),"no rapid voiced transition bridge");
    req(same(P::interpolateVoiced(left,left,{680.,233.f,.99f},244.,289.)),"no missing hop bridge");
    req(same(P::interpolateVoiced(left,left,right,99.,289.)),"no extrapolation");
    // Actual detector, not merely helper arithmetic. A continuous 5Hz
    // vibrato and slow glide; compare both selectors on the same immutable
    // observation ring at the existing 32ms alignment.
    constexpr double rate=48000.;
    P tracker;tracker.prepare(rate,P::Analysis::balanced,true);
    double phase=0,oldPrev=0,newPrev=0,oldCurvature=0,newCurvature=0,oldDelta=0,newDelta=0;
    double oldError=0,newError=0;unsigned n=0,interpolated=0;
    for(unsigned i=0;i<96000;++i){
        const double t=i/rate;
        const auto midi=[&](double a){return 57.+1.2*a+.38*std::sin(2.*pi*5.*a);};
        phase+=2.*pi*220.*std::exp2((midi(t)-57.)/12.)/rate;
        tracker.push(harmonic(phase,.15f),i,3);
        if(i<12000||i%48u!=0u)continue;
        const double at=static_cast<double>(i)-1536.;
        const auto a=tracker.nearestAtForOfflineTests(at),b=tracker.interpolatedAtForOfflineTests(at);
        const bool va=a.hz>0&&a.confidence>=.84f,vb=b.hz>0&&b.confidence>=.84f;
        req(va==vb,"voicing decision preserved");
        if(!va)continue;
        const double ca=1200.*std::log2(a.hz/220.f),cb=1200.*std::log2(b.hz/220.f);
        const double truth=100.*(midi(at/rate)-57.);
        oldError+=std::abs(ca-truth);newError+=std::abs(cb-truth);
        if(n>1){const double x=ca-oldPrev-oldDelta,y=cb-newPrev-newDelta;oldCurvature+=x*x;newCurvature+=y*y;}
        oldDelta=ca-oldPrev;newDelta=cb-newPrev;oldPrev=ca;newPrev=cb;
        ++n;if(a.hz!=b.hz)++interpolated;
    }
    req(n>1000&&interpolated>n/2,"real detector contour interpolation exercised");
    req(oldCurvature>0&&newCurvature<oldCurvature*.5,"less F0 staircase curvature");
    req(newError<=oldError+static_cast<double>(n),"glide accuracy not materially worse");
    std::cout<<"P1_CONTOUR samples="<<n<<" interpolated="<<interpolated
             <<" old_curvature_rms="<<std::sqrt(oldCurvature/(n-2))
             <<" new_curvature_rms="<<std::sqrt(newCurvature/(n-2))
             <<" old_mae_cents="<<oldError/n<<" new_mae_cents="<<newError/n<<std::endl;
}
static void octaveTransitions(){
    for(auto profile:{PitchTracker::Analysis::balanced,PitchTracker::Analysis::live,PitchTracker::Analysis::fastHigh}){
        PitchTracker p;p.prepare(48000.,profile,true);
        double phase=0;unsigned good=0,total=0;
        for(unsigned i=0;i<48000;++i){
            const double hz=i<24000?220.:440.;
            phase+=2.*pi*hz/48000.;
            p.push(harmonic(phase,.15f),i,3);
            if(i>28800&&i%48==0){++total;const auto o=p.latest();if(o.confidence>=.84&&std::abs(o.hz-440.)<11.)++good;}
        }
        req(good>=total*.95,"genuine octave up not locked to prior note");
    }
}
static void contour(){
    VocalContour v;v.prepare(1000);
    double projection=0,power=0;
    for(int i=0;i<3000;++i){
        const float s=std::sin(2.f*pi*5.f*i/1000.f);
        const float out=v.update(60.f+.4f*s,i==0,1.f,1.f);
        if(i>1000){projection+=out*s;power+=s*s;}
        req(std::isfinite(out)&&std::abs(out)<=.5f,"contour bounded");
    }
    std::cout<<"QUALITY_VIBRATO preserved_projection="<<projection/power<<std::endl;
    req(projection/power>.15,"vibrato component retained");
    req(v.update(65.f,true,1.f,1.f)==0,"note change resets contour");
    req(v.update(65.4f,false,0.f,1.f)==0,"hard tune no contour");
}
static void formant(){
    constexpr double rate=48000.;
    FormantEnvelope f;f.prepare(rate);
    double lo=0,hi=0,origLo=0,origHi=0;float last=0,prev=0;
    // Noise-driven stable resonator at 700 Hz. Independent band-energy
    // projection on 700 and 1000Hz probes after envelope adaptation.
    std::uint32_t random=193;
    double yl=0,yh=0,xl=0,xh=0;
    const float a=2.f*.97f*std::cos(2.f*pi*700.f/48000.f);
    for(unsigned i=0;i<96000;++i){
        random=random*1664525u+1013904223u;
        const float noise=static_cast<float>(static_cast<int>(random>>16)-32768)/32768.f;
        const float x=.008f*noise+a*last-.97f*.97f*prev;prev=last;last=x;
        f.analyse(x,true,1.43f);const float y=f.process(x,true);
        req(std::isfinite(y)&&std::abs(y)<=8,"formant bounded");
        // one-pole complex demodulation / band energy with ~50Hz bandwidth
        const float c1=std::cos(2.f*pi*700.f*i/48000.f),c2=std::cos(2.f*pi*1000.f*i/48000.f);
        yl+=.006*(y*c1-yl);yh+=.006*(y*c2-yh);xl+=.006*(x*c1-xl);xh+=.006*(x*c2-xh);
        if(i>24000){lo+=yl*yl;hi+=yh*yh;origLo+=xl*xl;origHi+=xh*xh;}
    }
    const double change=10.*std::log10((hi/lo)/(origHi/origLo));
    std::cout<<"QUALITY_FORMANT relative_band_shift_db="<<change<<std::endl;
    req(f.ready()&&change>1.,"warped envelope moves energy upward");
    f.reset();
    for(int i=0;i<4000;++i){const float x=.2f*std::sin(.1f*i);f.analyse(x,true,1.f);req(f.process(x,true)==x,"neutral formant exact");}
}
static void outputVibrato(){
    constexpr double rate=48000.;
    std::vector<float> input(96000);double phase=0;
    for(unsigned i=0;i<input.size();++i){
        const double t=i/rate;
        const double hz=220.*std::exp2((.18+.28*std::sin(2.*pi*5.*t))/12.);
        phase+=2.*pi*hz/rate;input[i]=harmonic(phase,.15f);
    }
    auto measure=[&](float humanize){
        PreviewPort p;p.write(Param::scale,2);p.write(Param::fxOn,0);
        p.write(Param::play,0);p.write(Param::tune,1);p.write(Param::retune,0);p.write(Param::humanize,humanize);
        auto e=std::make_unique<Engine>();req(e->prepare(rate,Engine::LatencyMode::balanced32,Engine::QualityMode::advanced),"vibrato prepare");
        e->setParameters(p.capture());auto y=input;
        e->processPrepared(y.data(),nullptr,static_cast<int>(y.size()));
        double mean=0,sinProjection=0,cosProjection=0;int n=0;
        for(int center=24000;center<72000;center+=480){
            const auto at=center+static_cast<int>(e->latencySamples());
            auto corr=[&](int lag){
                double xy=0,xx=0,yy=0;
                for(int j=at-768;j<at+768;j+=2){const double a=y[j],b=y[j-lag];xy+=a*b;xx+=a*a;yy+=b*b;}
                return xy/std::sqrt(xx*yy+1.e-20);
            };
            int lag=198;double best=-2.;
            for(int k=198;k<=240;++k){const auto c=corr(k);if(c>best){best=c;lag=k;}}
            const auto a=corr(lag-1),b=corr(lag),c=corr(lag+1),den=a-2*b+c;
            const double hz=rate/(lag+(std::abs(den)>1.e-9?std::clamp(.5*(a-c)/den,-.5,.5):0.));
            const double cents=1200.*std::log2(hz/220.);
            mean+=cents;sinProjection+=cents*std::sin(2.*pi*5.*center/rate);cosProjection+=cents*std::cos(2.*pi*5.*center/rate);++n;
        }
        return std::array<double,2>{mean/n,2.*std::hypot(sinProjection,cosProjection)/n};
    };
    const auto hard=measure(0),natural=measure(100);
    std::cout<<"QUALITY_OUTPUT_VIBRATO hard_mean_cents="<<hard[0]<<" hard_depth_cents="<<hard[1]<<" natural_mean_cents="<<natural[0]<<" natural_depth_cents="<<natural[1]<<std::endl;
    req(std::abs(hard[0])<20.&&std::abs(natural[0])<20.,"corrected center pitch");
    req(natural[1]>hard[1]+5.,"actual output retains more modulation");
}
static void engine(){
    PreviewPort p;p.write(Param::scale,2);p.write(Param::tune,1);p.write(Param::fxOn,1);
    for(unsigned i=0;i<7;++i)p.write(offset(Param::fx0,i),i==0?1.f:0.f);
    p.write(Param::fxX0,7);p.write(Param::fxY0,75);p.write(Param::humanize,70);
    const auto s=p.capture();
    std::vector<float> in(48000);
    double phase=0;std::uint32_t noise=7;
    for(unsigned i=0;i<in.size();++i){
        const double t=i/48000.;phase+=2.*pi*(t<.45?220.:330.)*std::exp2(.3*std::sin(2.*pi*5.*t)/12.)/48000.;
        noise=noise*1664525u+1013904223u;
        in[i]=t<.08||t>.9?0.f:t>.35&&t<.45?.05f*static_cast<float>(static_cast<int>(noise>>16)-32768)/32768.f:harmonic(phase,.15f);
    }
    for(auto mode:{Engine::LatencyMode::balanced32,Engine::LatencyMode::live20,Engine::LatencyMode::fast12}){
        auto render=[&](int block,bool bypass){
            auto e=std::make_unique<Engine>();req(e->prepare(48000.,mode,Engine::QualityMode::advanced),"prepare");
            auto settings=s;if(bypass)settings[index(Param::bypass)]=1;
            e->setParameters(settings);auto out=in;
            for(unsigned i=0;i<out.size();i+=static_cast<unsigned>(block))
                e->processPrepared(out.data()+i,nullptr,static_cast<int>(std::min<std::size_t>(block,out.size()-i)));
            for(float x:out)req(std::isfinite(x)&&std::abs(x)<=8,"engine finite");
            if(bypass)for(unsigned i=0;i<out.size();++i)req(out[i]==(i<e->latencySamples()?0.f:in[i-e->latencySamples()]),"exact bypass");
            return out;
        };
        req(render(64,false)==render(257,false),"advanced phrase partition exact");
        render(127,true);
    }
}
int main(){tracking();pitchContour();octaveTransitions();contour();formant();outputVibrato();engine();std::cout<<"QUALITY_PASS checks="<<checks<<std::endl;}
