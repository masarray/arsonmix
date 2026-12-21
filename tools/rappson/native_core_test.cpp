// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeSmartCore.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>
#include <numbers>
using namespace rappson;
static void req(bool v,const char* reason){if(!v){std::cerr<<"RAPPSON_NATIVE_FAIL "<<reason<<"\n";std::exit(1);}}
int main(){
    auto core=std::make_unique<NativeSmartCore>();
    auto reference=std::make_unique<dsp::M7BFocusedEngine>();
    constexpr double rate=48000.;constexpr int n=127;
    req(core->prepare(rate)&&reference->prepare(rate,dsp::Engine::LatencyMode::balanced32,dsp::Engine::QualityMode::advanced),"prepare");
    req(core->latency()==int(reference->latencySamples())&&core->latency()==1536,"PDC");
    req(reference->trySetParameters(smartDefaults()),"reference parameters");
    std::array<float,n> a{},b{},c{},d{};
    for(int block=0;block<500;++block){
        for(int i=0;i<n;++i)a[i]=b[i]=c[i]=d[i]=.13f*float(std::sin(2.*std::numbers::pi*223.*(block*n+i)/rate));
        core->render(a.data(),b.data(),n);reference->processPrepared(c.data(),d.data(),n);
        req(a==c&&b==d,"manual bit identical M7B");
    }
    req(core->quiescent(),"state accepted");
    core->port.write(Param::key,0.f);req(!core->quiescent(),"pending edit not capture");
    core->consume();req(core->quiescent(),"edit accepted");
    core->port.setSource(22);req(!core->quiescent(),"guide pending");
    const auto manual=core->port.capture();const auto saved=core->port.encode();
    NativeSmartPort restored;req(restored.decode(saved)&&restored.source()==22&&restored.capture()==manual,"state roundtrip");
    req(!restored.decode(saved+"corrupt")&&restored.source()==22&&restored.capture()==manual,"strict restore");
    // C major triads and repeated G/F/C accompaniment, no PCM alteration.
    NativeMusicSourceAnalyzer analyzer;req(analyzer.prepare(rate),"shared analyzer prepare");
    auto other=std::make_unique<NativeSmartCore>();req(other->prepare(rate),"second consumer prepare");other->port.setSource(22);
    bool followed=false,heardChord=false;
    for(int block=0;block<1600;++block){
        const std::array<double,3> notes=block<800?std::array<double,3>{261.6256,329.6276,391.9954}:
            block<1200?std::array<double,3>{196.,246.9417,293.6648}:std::array<double,3>{261.6256,329.6276,391.9954};
        for(int i=0;i<n;++i){
            const double t=(block*n+i)/rate;float music=0;
            for(auto hz:notes)music+=.09f*float(std::sin(2.*std::numbers::pi*hz*t));
            a[i]=b[i]=music;c[i]=d[i]=.1f*float(std::sin(2.*std::numbers::pi*223.*t));
        }
        const auto copy=a;
        analyzer.observe(a.data(),b.data(),n,core->freshGuide(22)||other->freshGuide(22));
        core->observeEstimate(22,analyzer.key(),analyzer.chord());other->observeEstimate(22,analyzer.key(),analyzer.chord());
        req(a==copy&&b==copy,"music PCM read only");
        auto e=c,f=d;core->render(c.data(),d.data(),n);other->render(e.data(),f.data(),n);
        req(core->guideReadback().encode()==other->guideReadback().encode(),"shared source consistent");
        const auto g=core->guideReadback();followed|=g.following;heardChord|=g.chord>=0;
    }
    req(followed&&heardChord,"real music detector reaches key/chord");
    req(core->port.capture()==manual&&core->port.source()==22,"guide does not mutate manual state");
    for(int block=0;block<110;++block){c.fill(0);d.fill(0);core->render(c.data(),d.data(),n);c.fill(0);d.fill(0);other->render(c.data(),d.data(),n);}
    req(!core->guideReadback().following&&core->guideReadback().chord<0,"missing source fallback");
    analyzer.observe(a.data(),b.data(),n,core->freshGuide(22)||other->freshGuide(22));
    core->observeEstimate(22,analyzer.key(),analyzer.chord());core->consume();req(!core->guideReadback().following,"no stale key on resume");
    core->port.write(Param::key,3);core->consume();req(core->musicSourceChannel()==0&&!core->guideReadback().following,"manual override");
    // C major followed by a borrowed E-major chord: admit G# without
    // disallowing F or other in-scale melody/passing notes.
    const armix::harmony::MusicKeyEstimate cMajor{0,0,.16f};
    const armix::harmony::MusicChordEstimate borrowed{4,0,.19f,0};
    const auto cScale=scaleMask(0,0);
    const auto borrowedMask=musicCorrectionMask(cMajor,borrowed);
    req(borrowedMask==(cScale|(1u<<8)),"borrowed chord augments scale");
    req(musicCorrectionMask(cMajor,{4,0,.079f,0})==cScale,"weak chord leaves scale unchanged");
    const auto guided=std::make_unique<NativeSmartCore>();
    const auto uncertain=std::make_unique<NativeSmartCore>();
    const auto dryTune=std::make_unique<dsp::M7BFocusedEngine>();
    req(guided->prepare(rate)&&uncertain->prepare(rate)&&
        dryTune->prepare(rate,dsp::Engine::LatencyMode::balanced32,dsp::Engine::QualityMode::advanced),"guided comparison prepare");
    guided->port.setSource(22);uncertain->port.setSource(22);
    auto noTune=smartDefaults();noTune[index(Param::tune)]=0.f;
    req(dryTune->trySetParameters(noTune),"no-tune baseline");
    MeterFrame landed{};std::uint32_t rev=0;
    for(int block=0;block<240;++block){
        guided->observeEstimate(22,cMajor,borrowed);
        uncertain->observeEstimate(22,{},{});
        for(int i=0;i<n;++i){
            const double t=(block*n+i)/rate;
            a[i]=b[i]=c[i]=d[i]=.13f*float(std::sin(2.*std::numbers::pi*415.3*t));
        }
        auto e=a,f=b;
        guided->render(e.data(),f.data(),n);
        uncertain->render(a.data(),b.data(),n);
        dryTune->processPrepared(c.data(),d.data(),n);
        req(a==c&&b==d,"unresolved music must not apply manual tuning");
        guided->meters.read(landed,rev);
    }
    req(landed.voiced&&landed.note==68,"audio target follows G# in borrowed chord");
    req(guided->guideReadback().noteMask==borrowedMask,"readback shows active scale plus chord");
    for(int i=0;i<90;++i){
        guided->observeEstimate(22,{},{});a.fill(0);b.fill(0);guided->render(a.data(),b.data(),n);
    }
    req(guided->guideReadback().following,"short uncertain passage holds accepted key");
    for(int i=0;i<180;++i){
        guided->observeEstimate(22,{},{});a.fill(0);b.fill(0);guided->render(a.data(),b.data(),n);
    }
    req(!guided->guideReadback().following,"ambiguity cannot hold stale key indefinitely");
    guided->observeEstimate(22,cMajor,borrowed);guided->consume();
    req(guided->guideReadback().following,"automatic recovery after valid key");
    guided->port.setSource(23);guided->consume();
    guided->observeEstimate(22,cMajor,borrowed);guided->consume();
    req(!guided->guideReadback().following,"previous music source cannot leak into new source");
    int engagedNaturalRates=0;
    for(const double sr:{44100.,48000.,96000.}) {
        for(const int mode:{0,1,2}) {
            auto previous=std::make_unique<dsp::M7BFocusedEngine>();
            auto smooth=std::make_unique<dsp::M7BFocusedEngine>();
            const auto profile=dsp::Engine::LatencyMode::balanced32;
            const auto quality=dsp::Engine::QualityMode::advanced;
            req(previous->prepare(sr,profile,quality)&&smooth->prepare(sr,profile,quality),"paired natural prepare");
            smooth->setNaturalTransitionSmoothing(true);
            auto preset=smartDefaults();
            preset[index(Param::humanize)]=mode==1?15.f:85.f;
            preset[index(Param::retune)]=18.f;
            if(mode==2)preset[index(Param::tune)]=0.f;
            for(unsigned i=0;i<12;++i)preset[index(offset(Param::note0,i))]=float((cScale>>i)&1u);
            req(previous->trySetParameters(preset)&&smooth->trySetParameters(preset),"paired natural settings");
            req(previous->latencySamples()==smooth->latencySamples(),"unchanged natural latency");
            double phase=0.;
            float oldPeak=0,newPeak=0,prevOld=0,prevNew=0;
            bool audible=false;
            for(int sample=0;sample<int(sr*1.2);++sample){
                const double t=sample/sr;
                const double contour=t<.25?0.:t<.36?std::min(1.,(t-.25)/.11)*5.:
                    t<.61?5.:t<.74?5.-(t-.61)/.13*5.:0.;
                const double midi=60.28+contour+.20*std::sin(2.*std::numbers::pi*5.*t);
                phase+=2.*std::numbers::pi*440.*std::exp2((midi-69.)/12.)/sr;
                float x=.15f*float(std::sin(phase)+.22*std::sin(phase*2.));
                auto y=x;
                previous->processPrepared(&x,nullptr,1);smooth->processPrepared(&y,nullptr,1);
                req(std::isfinite(y),"natural PCM finite");
                if(mode!=0)req(x==y,"Hard and TUNE off unchanged");
                audible|=std::abs(y)>.02f;
                const auto old=previous->telemetry(),now=smooth->telemetry();
                if(t>.18&&t<.84&&old.voiced&&now.voiced){
                    oldPeak=std::max(oldPeak,std::abs(old.correctionCents-prevOld));
                    newPeak=std::max(newPeak,std::abs(now.correctionCents-prevNew));
                }
                prevOld=old.correctionCents;prevNew=now.correctionCents;
            }
            req(audible,"no mute on transition");
            if(mode==0){
                std::cout<<"NATURAL_TUNE "<<int(sr)<<" peak_step "<<oldPeak<<" -> "<<newPeak<<" cents\n";
                if(oldPeak>3.f&&newPeak<oldPeak*.80f)++engagedNaturalRates;
                req(newPeak<=oldPeak+.02f&&newPeak<2.55f,"rapid bends bounded without worsening already-smooth transitions");
                req(previous->telemetry().targetNote==smooth->telemetry().targetNote,"settled target unchanged");
                req(std::abs(previous->telemetry().correctionCents-smooth->telemetry().correctionCents)<.25f,"settled note correction unchanged");
            }
        }
    }
    req(engagedNaturalRates>0,"fixture exercises real slew-limit reduction");
    std::cout<<"RAPPSON_NATIVE_CORE PASS manual_pcm=63500 stereo_samples_each pdc=1536 guide=1 fallback=1 state=1 shared=2 stale_resume=0 borrowed_target=68 uncertainty_no_tune=1\n";
}
