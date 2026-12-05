// SPDX-License-Identifier: AGPL-3.0-only
#include "dsp/Engine.h"
#include "SmartState.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>
using namespace rappson;using namespace rappson::dsp;
static void req(bool b,const char* m){if(!b){std::cerr<<"M7A_FAIL "<<m<<'\n';std::exit(1);}}
static void model(){
    unsigned shortNotes=0,glides=0,wrong=0;
    for(double dt:{.003,.004,.006}){
        TimedNoteIntent n;n.reset();double t=0;
        for(int i=0;i<30;++i,t+=dt)n.update(t,69.f,0xfff,.98f,1.f);
        const auto count=n.observations();
        for(int j=0;j<100;++j)req(n.update(t,69.79f,0xfff,.98f,1.f)==69,"duplicate evidence");
        req(n.observations()==count+1,"one distinct observation");
        bool landed=false;
        for(int i=1;i*dt<.027;++i)landed|=n.update(t+i*dt,69.79f,0xfff,.98f,1.f)==70;
        req(landed,"short landing");++shortNotes;
        n.reset();t=0;
        for(;t<.1;t+=dt)n.update(t,69.f,0xfff,.98f,1.f);
        for(;t<.25;t+=dt){n.update(t,69.f+static_cast<float>((t-.1)*20.),0xfff,.98f,1.f);if(n.gliding())++glides;}
        for(;t<.32;t+=dt)n.update(t,72.f,0xfff,.98f,1.f);
        req(!n.gliding(),"glide release");
        n.reset();
        for(t=0;t<1.;t+=dt){const int p=n.update(t,69.f+.65f*std::sin(2.f*pi*5.f*static_cast<float>(t)),0xfff,.98f,1.f);if(t>.15&&p!=69)++wrong;}
        req(n.update(t,69.f,1u<<10,.98f,1.f)%12==10,"mask change");
    }
    req(wrong==0&&glides>0,"vibrato and glide evidence");
    std::cout<<"M7A_MODEL short="<<shortNotes<<" glide_frames="<<glides<<" wrong_vibrato="<<wrong<<" duplicate_observations=0\n";
}
static void seam(){
    UnifiedVoiceContinuity a;a.prepare(48000);
    double e=0,old=0;CoherentVoiceContinuity b;b.prepare(48000);
    for(int i=0;i<48000;++i){
        float x=.2f*std::sin(2*pi*220*i/48000.f),y=.2f*std::sin(2*pi*220*i/48000.f+1.9f);
        float u=b.process(x,y,true,true,.7f,1.f),v=a.process(x,y,true,true,.7f,.6f);
        u=blend(x,u,.6f);if(i>10000){old+=u*u;e+=v*v;}
    }
    req(e>old,"single seam intermediate energy");
    req(a.process(.123f,-.2f,false,false,0.f,1.f)==.123f,"unsupported exact dry");
    req(a.process(.123f,-.2f,true,true,1.f,0.f)==.123f,"zero mix exact dry");
    std::cout<<"M7A_SEAM single_vs_nested_db="<<10*std::log10(e/old)<<'\n';
}
struct R{std::vector<float> y;double centre=0,glide=0,cpu=0,outputError=0,vibratoCentre=0,vibratoAmplitude=0;unsigned count=0,shortHits=0,wrong=0,dips=0;};
template<class E> R render(double rate,LatencyMode mode,int block,int note,float h,bool bypass=false){
    auto e=std::make_unique<E>();req(e->prepare(rate,mode,QualityMode::advanced),"prepare");
    auto s=smartDefaults();s[index(Param::input)]=1;s[index(Param::key)]=0;s[index(Param::scale)]=0;
    for(unsigned i=0;i<12;++i)s[index(offset(Param::note0,i))]=(scaleMask(0,0)&(1u<<i))?1.f:0.f;
    s[index(Param::humanize)]=h;s[index(Param::bypass)]=bypass?1.f:0.f;req(e->trySetParameters(s),"snapshot");
    R r;const unsigned n=static_cast<unsigned>(rate*2),hop=static_cast<unsigned>(rate*.001),lat=e->latencySamples();r.y.resize(n);
    double phase=0;for(unsigned i=0;i<n;++i){double t=i/rate,m=note+.35;if(t>.85&&t<.895)m=note+1.79;else if(t>=1.1&&t<1.25)m=note+.35+4.*(t-1.1)/.15;else if(t>=1.25)m=note+4.35+.30*std::sin(2*pi*5*(t-1.25));phase+=2*pi*440*std::exp2((m-69)/12)/rate;float env=t>.96&&t<.966?.01f:1.f;r.y[i]=env*static_cast<float>(.16*std::sin(phase)+.07*std::sin(2*phase+.3)+.03*std::sin(3*phase+.5));}
    const auto dry=r.y;
    for(unsigned at=0;at<n;){unsigned k=std::min({static_cast<unsigned>(block),n-at,hop-at%hop});auto start=std::chrono::steady_clock::now();e->processPrepared(r.y.data()+at,nullptr,k);r.cpu+=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();at+=k;if(at%hop||at<lat)continue;
        double t=(at-lat)/rate;const auto m=e->telemetry();
        if(t>.55&&t<.8){if(m.voiced){r.centre+=std::abs(35.+m.correctionCents);++r.count;}if(!m.voiced||m.targetNote!=note)++r.wrong;}
        if(t>.865&&t<.895&&m.voiced&&m.targetNote==note+2)++r.shortHits;
        if(t>1.15&&t<1.24&&m.voiced)r.glide+=std::abs(35.+m.correctionCents);
    }
    for(unsigned i=0;i<n;++i){req(std::isfinite(r.y[i])&&std::abs(r.y[i])<=8,"finite");if(bypass)req(r.y[i]==(i>=lat?dry[i-lat]:0.f),"exact bypass");}
    const unsigned w=static_cast<unsigned>(rate*.010);for(unsigned i=lat+w;i+w<n;i+=w/2){double a=0,b=0;for(unsigned j=0;j<w;++j){a+=dry[i+j-lat]*dry[i+j-lat];b+=r.y[i+j]*r.y[i+j];}if(a/w>.003&&b<a*.25)++r.dips;}
    if(!bypass){
        // Full 65..1400 Hz search, independent normalized autocorrelation.
        // No expected note/period prior. Search the earliest sufficiently
        // strong local peak, then refine the actual lag.
        const int step=std::max(1,static_cast<int>(rate/12000.)),lo=static_cast<int>(rate/step/1400.),hi=static_cast<int>(rate/step/65.);
        std::vector<double> corr(hi+2);
        const auto midiAt=[&](double t,double halfWindow){
            const int centre=static_cast<int>(rate*t)+static_cast<int>(lat),width=static_cast<int>(rate*halfWindow);
            double max=-1.;
            for(int lag=lo-1;lag<=hi+1;++lag){double xy=0,xx=0,yy=0;for(int i=centre-width;i<centre+width;i+=step){const double x=r.y[i],y=r.y[i-lag*step];xy+=x*y;xx+=x*x;yy+=y*y;}corr[lag]=xy/std::sqrt(xx*yy+1.e-20);if(lag>=lo&&lag<=hi)max=std::max(max,corr[lag]);}
            int best=lo;for(int lag=lo;lag<=hi;++lag)if(corr[lag]>=std::max(.70,max*.92)&&corr[lag]>=corr[lag-1]&&corr[lag]>=corr[lag+1]){best=lag;break;}
            const double a=corr[best-1],b=corr[best],c=corr[best+1],den=a-2*b+c;
            const double lag=best+(std::abs(den)>1.e-9?std::clamp(.5*(a-c)/den,-.5,.5):0.);
            return 69.+12.*std::log2(rate/(step*lag)/440.);
        };
        r.outputError=100.*std::abs(midiAt(.70,.032)-note);
        // Two full 5Hz vibrato cycles, estimate AC amplitude and DC centre
        // separately from raw detector telemetry.
        double mean=0,cosine=0,sine=0;
        for(int i=0;i<40;++i){
            const double t=1.50+i*.010,angle=2.*pi*5.*(t-1.25);
            const double cents=100.*(midiAt(t,.016)-(note+4));
            mean+=cents;cosine+=cents*std::cos(angle);sine+=cents*std::sin(angle);
        }
        r.vibratoCentre=std::abs(mean/40.);
        r.vibratoAmplitude=2.*std::hypot(cosine,sine)/40.;
    }
    return r;
}
#if defined(RAPPSON_M7B9_REGRESSION)
static void spectralHarmonics(){
    constexpr double rate=48000.;unsigned correct=0,count=0;
    for(double f:{165.,220.,275.})for(int multiple:{2,3})for(bool missing:{false,true}){
        PitchTracker tr;tr.prepare(rate,PitchTracker::Analysis::balanced,true,true,true,true,true);
        unsigned revision=0;double phase=0;
        for(unsigned i=0;i<static_cast<unsigned>(rate*.32);++i){
            phase+=2.*pi*f/rate;
            // A real low fundamental and a pure high harmonic must not be
            // collapsed into the same pitch. No reference enters the tracker.
            const float x=static_cast<float>(.60*std::sin(multiple*phase)+
                (missing?0.:.10*std::sin(phase+.4)+.07*std::sin((multiple+1)*phase+.8)));
            tr.push(x,i,3);
            if(tr.revision()==revision)continue;
            revision=tr.revision();const auto o=tr.latest();
            if(o.at/rate<.10)continue;
            const double expected=missing?f*multiple:f;
            ++count;if(o.hz>0&&o.confidence>=.84f&&std::abs(1200.*std::log2(o.hz/expected))<35.)++correct;
        }
    }
    std::cout<<"M7B9_SPECTRAL correct="<<correct<<" total="<<count<<'\n';
    req(count>=300&&correct==count,"dominant harmonic versus true isolated tone");
}
static void renderPeriodContinuity(){
    constexpr double rate=48000.;double discreteError=0,renderError=0;unsigned count=0;
    for(double f:{180.,330.,520.})for(double slope:{-14.,14.}){
        PitchTracker tr;tr.prepare(rate,PitchTracker::Analysis::balanced,true,true,true,true,true);
        double phase=0;
        for(unsigned i=0;i<static_cast<unsigned>(rate*.8);++i){
            const double sec=i/rate;
            phase+=2.*pi*f*std::exp2(slope*(sec-.4)/12.)/rate;
            tr.push(static_cast<float>(.5*std::sin(phase)+.27*std::sin(2*phase+.5)+.12*std::sin(3*phase+.8)),i,3);
            if(i%48||sec<.18||sec>.68)continue;
            const double at=i-rate*.032;
            const auto old=tr.at(at);float hz=0.f;const auto raw=tr.atWithRenderPeriod(at,hz);
            req(old.at==raw.at&&old.hz==raw.hz&&old.confidence==raw.confidence,"musical observation identity");
            if(raw.hz<=0||raw.confidence<.84f)continue;
            const double expected=f*std::exp2(slope*(at/rate-.4)/12.);
            req(hz>0,"valid rendered period");
            discreteError+=1200.*std::abs(std::log2(raw.hz/expected));
            renderError+=1200.*std::abs(std::log2(hz/expected));++count;
        }
    }
    std::cout<<"M7B10_RENDER_PERIOD paired="<<count<<" discrete_mean="<<discreteError/count<<" render_mean="<<renderError/count<<'\n';
    req(count>2000&&renderError<discreteError*.9,"source period interpolation benefit");
}
static void sourceCentreEvidence(){
    constexpr double rate=48000.;double leading=0,centred=0;unsigned paired=0,total=0;
    for(double f:{110.,180.,330.,520.})for(double slope:{-10.,10.}){
        PitchTracker tr;tr.prepare(rate,PitchTracker::Analysis::balanced,true,true,true,true,true);
        double phase=0;
        for(unsigned i=0;i<static_cast<unsigned>(rate*.8);++i){
            const double sec=i/rate;phase+=2.*pi*f*std::exp2(slope*(sec-.4)/12.)/rate;
            tr.push(static_cast<float>(.5*std::sin(phase)+.27*std::sin(2*phase+.5)+.12*std::sin(3*phase+.8)),i,3);
            if(i%48||sec<.18||sec>.68)continue;
            const double at=i-rate*.032;float hz=0;const auto raw=tr.atWithRenderPeriod(at,hz);
            if(raw.hz<=0||raw.confidence<.84f||hz<=0)continue;
            const double centre=at+rate/hz;
            const float ahead=tr.renderHzAtCentre(centre,hz);++total;
            req(tr.renderHzAtCentre(i+rate*.1,hz)==0.f,"no extrapolation");
            if(ahead<=0.f)continue;
            const double expected=f*std::exp2(slope*(centre/rate-.4)/12.);
            leading+=1200.*std::abs(std::log2(hz/expected));
            centred+=1200.*std::abs(std::log2(ahead/expected));++paired;
        }
    }
    std::cout<<"M7B10_SOURCE_CENTRE paired="<<paired<<" total="<<total<<" leading_mean="<<leading/std::max(1u,paired)<<" centre_mean="<<centred/std::max(1u,paired)<<'\n';
    req(paired>1000&&centred<leading*.75,"causal grain-centre evidence benefit");
}
static void centredEvidence(){
    double oldError=0,newError=0;unsigned paired=0,oldCount=0,newCount=0;
    constexpr double rate=48000.;
    for(double centre:{180.,330.,520.,760.})for(double slope:{-14.,14.}){
        PitchTracker oldTracker,newTracker;
        oldTracker.prepare(rate,PitchTracker::Analysis::balanced,true,true,true,false);
        newTracker.prepare(rate,PitchTracker::Analysis::balanced,true,true,true,true);
        double phase=0;unsigned revision=0;
        for(unsigned i=0;i<static_cast<unsigned>(rate*.8);++i){
            const double t=i/rate;
            phase+=2.*pi*centre*std::exp2(slope*(t-.4)/12.)/rate;
            const float sample=static_cast<float>(.5*std::sin(phase)+.27*std::sin(2*phase+.5)+.12*std::sin(3*phase+.8));
            oldTracker.push(sample,i,3);newTracker.push(sample,i,3);
            if(oldTracker.revision()==revision)continue;
            revision=oldTracker.revision();
            req(revision==newTracker.revision(),"identical analysis cadence");
            const auto a=oldTracker.latest(),b=newTracker.latest();
            req(a.at==b.at,"identical published source timestamp");
            if(a.at/rate<.15||a.at/rate>.65)continue;
            const bool av=a.hz>0&&a.confidence>=.84f,bv=b.hz>0&&b.confidence>=.84f;
            oldCount+=av;newCount+=bv;if(!av||!bv)continue;
            const double reference=centre*std::exp2(slope*(a.at/rate-.4)/12.);
            oldError+=1200.*std::abs(std::log2(a.hz/reference));
            newError+=1200.*std::abs(std::log2(b.hz/reference));++paired;
        }
    }
    std::cout<<"M7B9_CENTRED_EVIDENCE paired="<<paired<<" old_voiced="<<oldCount<<" new_voiced="<<newCount<<" old_mean="<<oldError/std::max(1u,paired)<<" new_mean="<<newError/std::max(1u,paired)<<'\n';
    req(paired>=500&&newCount>=oldCount&&newError<oldError*.8,"centred source-time contour evidence");
}
#endif
int main(){
#if defined(RAPPSON_M7B9_REGRESSION)
    centredEvidence();spectralHarmonics();renderPeriodContinuity();sourceCentreEvidence();
    using Candidate=AccuracyFocusedEngine;
#elif defined(RAPPSON_M7B_REGRESSION)
    using Candidate=M7BFocusedEngine;
#else
    using Candidate=M7AFocusedEngine;
#endif
    model();seam();double oldCentre=0,newCentre=0,oldGlide=0,newGlide=0,oldOutput=0,newOutput=0,oldVibrato=0,newVibrato=0,oldVibratoCentre=0,newVibratoCentre=0;unsigned count=0,wrong=0,oldShort=0,newShort=0,oldDips=0,newDips=0;std::vector<double> cpu;
    for(double rate:{32000.,48000.,96000.})for(auto mode:{LatencyMode::live20,LatencyMode::balanced32,LatencyMode::creative48,LatencyMode::fast12})for(int note:{60,72}){
        auto a=render<HighRegisterFocusedEngine>(rate,mode,64,note,100),b=render<TimedFocusedEngine>(rate,mode,64,note,100),c=render<Candidate>(rate,mode,64,note,100),d=render<Candidate>(rate,mode,257,note,100);
        req(c.y==d.y,"partition exact");req(b.wrong==c.wrong&&b.shortHits==c.shortHits,"seam does not alter decision");
        oldOutput+=a.outputError;newOutput+=c.outputError;oldVibrato+=a.vibratoAmplitude;newVibrato+=c.vibratoAmplitude;oldVibratoCentre+=a.vibratoCentre;newVibratoCentre+=c.vibratoCentre;oldCentre+=a.centre;newCentre+=c.centre;count+=c.count;wrong+=c.wrong;oldShort+=a.shortHits;newShort+=c.shortHits;oldGlide+=a.glide;newGlide+=c.glide;oldDips+=a.dips;newDips+=c.dips;cpu.push_back(c.cpu/a.cpu);
        std::cout<<"M7A_CASE rate="<<rate<<" mode="<<static_cast<int>(mode)<<" note="<<note<<" old_center_sum="<<a.centre<<" new_center_sum="<<c.centre<<" old_wrong="<<a.wrong<<" new_wrong="<<c.wrong<<" old_short="<<a.shortHits<<" new_short="<<c.shortHits<<" old_dips="<<a.dips<<" new_dips="<<c.dips<<" old_output_error="<<a.outputError<<" new_output_error="<<c.outputError<<" old_vibrato_amplitude="<<a.vibratoAmplitude<<" new_vibrato_amplitude="<<c.vibratoAmplitude<<" old_vibrato_centre="<<a.vibratoCentre<<" new_vibrato_centre="<<c.vibratoCentre<<" old_glide="<<a.glide<<" new_glide="<<c.glide<<'\n';
    }
    for(auto mode:{LatencyMode::live20,LatencyMode::balanced32,LatencyMode::creative48,LatencyMode::fast12})render<Candidate>(48000,mode,127,60,70,true);
    std::sort(cpu.begin(),cpu.end());
    std::cout<<"M7A_SUMMARY count="<<count<<" wrong="<<wrong<<" old_center_mean="<<oldCentre/count<<" new_center_mean="<<newCentre/count<<" old_short="<<oldShort<<" new_short="<<newShort<<" old_glide="<<oldGlide<<" new_glide="<<newGlide<<" old_dips="<<oldDips<<" new_dips="<<newDips<<" old_output_mean="<<oldOutput/cpu.size()<<" new_output_mean="<<newOutput/cpu.size()<<" old_vibrato_amplitude="<<oldVibrato/cpu.size()<<" new_vibrato_amplitude="<<newVibrato/cpu.size()<<" old_vibrato_centre="<<oldVibratoCentre/cpu.size()<<" new_vibrato_centre="<<newVibratoCentre/cpu.size()<<" median_cpu_ratio="<<cpu[cpu.size()/2]<<'\n';
    req(count>5000&&wrong==0&&newCentre<oldCentre*.5,"steady pitch centre improvement");
    req(newShort>=oldShort,"short note noninferiority");req(newDips<=oldDips,"continuity noninferiority");req(newGlide<=oldGlide,"glide noninferiority");req(newOutput<=oldOutput&&newOutput/cpu.size()<5.,"independent output centre accuracy");
    req(newVibrato>=oldVibrato*.65&&newVibrato/cpu.size()>=8.&&newVibrato/cpu.size()<=50.,"preserve expressive vibrato");
    req(newVibratoCentre<=oldVibratoCentre+1.,"vibrato centre noninferiority");
}
