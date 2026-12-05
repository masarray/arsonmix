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
    std::cout<<"RAPPSON_NATIVE_CORE PASS manual_pcm=63500 stereo_samples_each pdc=1536 guide=1 fallback=1 state=1 shared=2 stale_resume=0\n";
}
