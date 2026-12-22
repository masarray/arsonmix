// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeSmartCore.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>
#include <numbers>
using namespace rappson;
static void req(bool v,const char* reason){if(!v){std::cerr<<"RAPPSON_NATIVE_FAIL "<<reason<<"\n";std::exit(1);}}
// Phase-continuous vowel, glide up/down, register jump and a 16 ms
// consonant-like level hole. Measure rendered PCM, not pitch command logs.
static void renderedTransitionProbe(){
    for(const double rate:{44100.,48000.,96000.}){
        std::vector<float> source(std::size_t(rate*3.));
        double phase=0;
        for(std::size_t i=0;i<source.size();++i){
            const double t=i/rate,local=std::fmod(t,1.);
            const double contour=local<.22?0.:local<.36?3.*(local-.22)/.14:
                local<.57?3.:local<.72?3.-3.*(local-.57)/.15:0.;
            const double midi=(t<1.5?52.31:67.47)+contour+.26*std::sin(2.*std::numbers::pi*5.3*t);
            phase+=2.*std::numbers::pi*440.*std::exp2((midi-69.)/12.)/rate;
            const double envelope=.08+.92*std::clamp((std::abs(local-.55)-.008)*70.,0.,1.);
            const double fade=std::clamp(std::min(t,3.-t)*200.,0.,1.);
            source[i]=float(fade*envelope*(.15*std::sin(phase)+.065*std::sin(2.*phase)+
                           .022*std::sin(3.*phase+.2)+.01*std::sin(4.*phase)));
        }
        for(const bool chromatic:{true,false}){
            const auto render=[&](bool tune,bool smooth,std::size_t block){
                using Engine=dsp::M7BFocusedEngine;
                auto e=std::make_unique<Engine>();
                req(e->prepare(rate,Engine::LatencyMode::balanced32,Engine::QualityMode::advanced),"rendered transition prepare");
                e->setNaturalTransitionSmoothing(smooth);
                auto p=smartDefaults();
                p[index(Param::tune)]=tune?1.f:0.f;p[index(Param::formant)]=1.f;
                p[index(Param::humanize)]=85.f;p[index(Param::retune)]=18.f;
                const auto mask=chromatic?0xfffu:scaleMask(3,0);
                for(unsigned k=0;k<12;++k)p[index(offset(Param::note0,k))]=float((mask>>k)&1u);
                req(e->trySetParameters(p),"transition settings");
                auto y=source;
                for(std::size_t at=0;at<y.size();at+=block)
                    e->processPrepared(y.data()+at,nullptr,int(std::min(block,y.size()-at)));
                return y;
            };
            const auto dry=render(false,false,127),prior=render(true,false,127),current=render(true,true,127);
            req(current!=dry&&current==render(true,true,513),"PCM correction active and block partition invariant");
            const auto win=std::size_t(std::lround(rate*.006));
            const auto measure=[&](const std::vector<float>& y){
                double peak=0.,lowest=1.;
                for(auto i=std::size_t(rate*.12);i+win<y.size();++i){
                    req(std::isfinite(y[i]),"finite rendered transition");
                    peak=std::max(peak,std::abs(double(y[i+1])-2.*y[i]+y[i-1]));
                    if(i%win)continue;
                    double used=0.,base=0.;
                    for(std::size_t j=0;j<win;++j){used+=y[i+j]*y[i+j];base+=dry[i+j]*dry[i+j];}
                    if(base>.01)lowest=std::min(lowest,std::sqrt(used/base));
                }
                return std::array<double,2>{peak,lowest};
            };
            const auto b=measure(prior),a=measure(current);
            req(a[0]<=b[0]*1.10&&a[1]>=.70,"no new sharp impulse or deep dropout in fixture");
            std::cout<<"RAPPSON_PCM_TRANSITION "<<int(rate)<<" "<<(chromatic?"chromatic":"EbMajor")
                <<" peak_second_diff "<<b[0]<<" -> "<<a[0]<<" min_6ms_rms "<<b[1]<<" -> "<<a[1]<<"\n";
        }
    }
}
// The native AntiVals subscriber uses this same chord/key authority.
static void antiValsSharedGuideProbe(){
    constexpr unsigned rate=48000;
    MusicGuideLatch guide;guide.prepare(rate);
    const armix::harmony::MusicKeyEstimate c{0,0,.13f};
    const armix::harmony::MusicChordEstimate e{4,0,.14f};
    req(guide.mask()==0,"AntiVals starts without music authority");
    guide.observe(c,e);
    const unsigned borrowed=scaleMask(0,0)|(1u<<8);
    req(guide.mask()==borrowed,"AntiVals admits borrowed chord without discarding scale");
    guide.advance(4000);guide.observe(c,{4,0,.075f});
    req(guide.mask()==borrowed,"AntiVals short uncertain chord retains authority");
    guide.advance(801);req(guide.mask()==scaleMask(0,0),"AntiVals stale borrowed chord expires");
    guide.observe(c,e);guide.observe({2,0,.12f},{});
    req(guide.mask()==scaleMask(2,0),"AntiVals changed key drops unrelated chord");
    guide.advance(31201);req(guide.mask()==0,"AntiVals stale key suspends correction");
    guide.observe(c,e);guide.reset();req(guide.mask()==0,"AntiVals source reset clears context");
    const armix::harmony::MusicKeyEstimate d{2,0,.12f};
    guide.observe(c,{},c);guide.observe(d,{},c);
    guide.advance(2000);guide.observe({}, {}, c);
    req(guide.mask()==scaleMask(2,0),"stale scale history cannot undo a confirmed key change");
    guide.advance(32000);guide.observe({}, {}, c);
    req(guide.mask()==0,"stale conflicting scale remains ineligible");
    guide.observe({}, {}, d);
    req(guide.mask()==scaleMask(2,0)&&guide.scaleOnly(),"consistent scale reacquires without a false tonic");
    // Real anti-phase backing PCM, not injected estimates. The same detector
    // already used by RappSon is authoritative for AntiVals at A440.
    for(const double fs:{44100.,48000.,96000.})for(const int root:{0,3}){
        NativeMusicSourceAnalyzer analyzer;req(analyzer.prepare(fs),"AntiVals shared detector prepare");
        guide.prepare(fs);
        auto rapp=std::make_unique<NativeSmartCore>();
        req(rapp->prepare(fs),"RappSon rapid progression prepare");rapp->port.setSource(5);
        bool scaleOnly=false;
        constexpr int chords[8][3]={{0,4,7},{5,9,0},{7,11,2},{2,5,9},
          {4,7,11},{9,0,4},{11,2,5},{0,4,7}};
        constexpr int n=127;
        float l[n],r[n];
        bool locked=false;
        for(int at=0;at<int(fs*6);at+=n){
            for(int i=0;i<n;++i){
                const int period=int(std::lround(fs*.3)),pos=at+i;
                double x=0;
                for(int note:chords[(pos/period)%8])
                    x+=.15*std::sin(2.*std::numbers::pi*440.*std::exp2((60.+root+note-69.)/12.)*(pos%period)/fs);
                l[i]=float(x);r[i]=-l[i];
            }
            analyzer.observe(l,r,n,at!=0,true);
            const auto key=analyzer.key();
            guide.observe(key,analyzer.chord(),analyzer.scaleEvidence());guide.advance(n);
            rapp->observeEstimate(5,key,analyzer.chord(),analyzer.scaleEvidence());rapp->consume();
            const auto g=rapp->guideReadback();
            if(g.following&&g.scaleOnly){
                req(g.noteMask==scaleMask(unsigned(root),0),"RappSon scale-only mask equals qualified progression");
                scaleOnly=true;
            }
            float a[n]{},b[n]{};rapp->render(a,b,n);
            if(guide.mask()==scaleMask(unsigned(root),0))locked=true;
        }
        req(locked&&guide.mask()==scaleMask(unsigned(root),0),"AntiVals rapid progression retains correct scale");
        req(scaleOnly&&rapp->guideReadback().following,"RappSon rapid key ambiguity retains scale without manual fallback");
        std::fill_n(l,n,0.f);std::fill_n(r,n,0.f);
        for(int at=0;at<int(fs*3);at+=n){
            analyzer.observe(l,r,n,true,true);
            const auto key=analyzer.key();
            guide.observe(key,analyzer.chord(),analyzer.scaleEvidence());guide.advance(n);
            rapp->observeEstimate(5,key,analyzer.chord(),analyzer.scaleEvidence());
            float a[n]{},b[n]{};rapp->render(a,b,n);
        }
        req(guide.mask()==0&&!rapp->guideReadback().following,"pitch guide source silence revokes old scale");
        analyzer.idle();guide.reset();
        req(!analyzer.scaleEvidence().valid()&&guide.mask()==0,"AntiVals source disarm resets scale history");
    }
}
// A stable note is not an eternal note lock: after a verified melodic
// move, ongoing vibrato at the destination must not resurrect the old target.
static void vocalNoteLatchProbe(){
    unsigned total=0;
    for(double dt:{.003,.005,.008})for(int leap:{-5,-3,3,5})for(double glide:{.08,.18,.4}){
        dsp::TimedNoteIntent intent;
        for(double t=0;t<2.;t+=dt){
            const double midi=69+leap*std::clamp((t-.5)/glide,0.,1.)+.65*std::sin(2*std::numbers::pi*5*t);
            const int target=intent.update(t,float(midi),0xfff,.98f,1.f);
            if(t>.2&&t<.45)req(target==69,"RappSon stable vibrato does not chatter");
            if(t>1.3){req(target==69+leap,"RappSon moving vibrato reacquires actual note");++total;}
        }
    }
    req(total>5500,"RappSon sustained-note transition coverage");
}
// Natural-only periodic latch: a biased vibrato crosses discrete note
// thresholds without representing a new note. Genuine short ornament
// landings must retain the original rapid response.
static void expressiveOrnamentProbe(){
    unsigned oldWrong=0,newWrong=0,frames=0;
    for(double dt:{.003,.005,.008})for(double freq:{4.,5.,6.,7.})for(double depth:{.65,.85,1.}){
        dsp::TimedNoteIntent a,b;
        for(double t=0;t<2.5;t+=dt){
            const float m=69.2f+float(depth*std::sin(2*std::numbers::pi*freq*t));
            const int x=a.update(t,m,0xfff,.98f,.85f,false),y=b.update(t,m,0xfff,.98f,.85f,true);
            if(t>1.){oldWrong+=x!=69;newWrong+=y!=69;++frames;}
        }
    }
    req(oldWrong>1000&&newWrong==0&&frames>11000,"biased vibrato periodic center is stable");
    unsigned plateaus=0,oldTicks=0,newTicks=0;
    for(double dt:{.003,.005,.008})for(double duration:{.060,.080,.100})for(double ramp:{.010,.018})for(int sign:{-1,1}){
        dsp::TimedNoteIntent a,b,hardA,hardB;
        constexpr int seq[]{0,1,2,1,0};bool hit[5]{};
        for(double t=0;t<1.6;t+=dt){
            const double pos=t-.65;float m=69.f;int target=-1;unsigned at=0;bool plateau=false;
            if(pos<0)m+=.65f*std::sin(2*std::numbers::pi*5*t);
            else if(pos<(ramp+duration)*5){
                at=std::min(4,int(pos/(ramp+duration)));
                const double local=pos-at*(ramp+duration);
                const float g=std::clamp(float(local/ramp),0.f,1.f);
                const float prev=at?float(seq[at-1]*sign):.65f*std::sin(2*std::numbers::pi*5*.65);
                m+=prev+(seq[at]*sign-prev)*g+.15f;target=69+sign*seq[at];plateau=local>=ramp;
            }
            const int x=a.update(t,m,0xfff,.98f,.85f,false),y=b.update(t,m,0xfff,.98f,.85f,true);
            req(hardA.update(t,m,0xfff,.98f,0.f,false)==hardB.update(t,m,0xfff,.98f,0.f,true),"hard intent does not change");
            if(plateau){oldTicks+=x==target;newTicks+=y==target;hit[at]|=y==target;}
        }
        for(int j=1;j<5;++j){req(hit[j],"short cengkok note is recognized");++plateaus;}
    }
    req(plateaus==144&&newTicks>=oldTicks,"cengkok plateau retention");
    // Check rendered output F0, independently of engine target/command
    // telemetry. Retain periodic modulation while removing center detune.
    for(double rate:{44100.,48000.,96000.}){
        auto e=std::make_unique<dsp::M7BFocusedEngine>();
        req(e->prepare(rate,dsp::Engine::LatencyMode::balanced32,dsp::Engine::QualityMode::advanced),"vibrato render prepare");
        e->setNaturalTransitionSmoothing(true);auto p=smartDefaults();
        p[index(Param::humanize)]=85.f;p[index(Param::retune)]=18.f;p[index(Param::tune)]=1.f;
        p[index(Param::formant)]=1.f;
        for(unsigned i=0;i<12;++i)p[index(offset(Param::note0,i))]=1.f;
        req(e->trySetParameters(p),"vibrato natural settings");
        std::vector<float> y(size_t(rate*3.));double phase=0;
        constexpr double note=52.,depth=.65;
        for(size_t i=0;i<y.size();i++){
            const double t=i/rate,m=note+.20+depth*std::sin(2*std::numbers::pi*5*t);
            phase+=2*std::numbers::pi*440*std::exp2((m-69)/12)/rate;
            y[i]=float(.16*std::sin(phase)+.07*std::sin(2*phase+.3)+.03*std::sin(3*phase+.5));
        }
        for(size_t at=0;at<y.size();at+=127)e->processPrepared(y.data()+at,nullptr,int(std::min(size_t(127),y.size()-at)));
        const int step=std::max(1,int(rate/12000.)),lo=int(rate/step/1000.),hi=int(rate/step/70.);
        std::vector<double> ac(hi+2);
        double mean=0.,sine=0.,cosine=0.;
        constexpr int count=40;
        for(int n=0;n<count;n++){
            const double t=1.6+n*.020,angle=2*std::numbers::pi*5*t;
            const int center=int(rate*t)+int(e->latencySamples()),half=int(rate*.018);
            for(int lag=lo-1;lag<=hi+1;lag++){
                double xx=0.,yy=0.,xy=0.;
                for(int j=center-half;j<center+half;j+=step){
                    const double x=y[j],z=y[j-lag*step];xx+=x*x;yy+=z*z;xy+=x*z;
                }
                ac[lag]=xy/std::sqrt(xx*yy+1.e-20);
            }
            const double max=*std::max_element(ac.begin()+lo,ac.begin()+hi+1);
            int best=-1;for(int lag=lo;lag<=hi;++lag)if(ac[lag]>=std::max(.70,max*.93)&&ac[lag]>=ac[lag-1]&&ac[lag]>=ac[lag+1]){best=lag;break;}
            req(best>=lo,"independent vibrato F0 estimate");
            const double den=ac[best-1]-2*ac[best]+ac[best+1];
            const double period=best+(std::abs(den)>1.e-9?std::clamp(.5*(ac[best-1]-ac[best+1])/den,-.5,.5):0.);
            const double cents=100*(69.+12*std::log2(rate/(step*period*440.))-note);
            mean+=cents;cosine+=cents*std::cos(angle);sine+=cents*std::sin(angle);
        }
        const double center=mean/count,amplitude=2*std::hypot(cosine,sine)/count;
        std::cout<<"RAPPSON_ORNAMENT_PCM "<<int(rate)<<" center_cents="<<center<<" vibrato_cents="<<amplitude<<"\n";
        req(std::abs(center)<18&&amplitude>=depth*100*.50&&amplitude<depth*100*1.3,"natural rendered pitch center and vibrato retained");
    }
}
int main(){
    antiValsSharedGuideProbe();
    vocalNoteLatchProbe();
    expressiveOrnamentProbe();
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
    guided->observeEstimate(22,{},borrowed,armix::harmony::MusicKeyEstimate{0,0,.045f});guided->consume();
    const auto onlyScale=guided->guideReadback();
    req(onlyScale.following&&onlyScale.scaleOnly&&onlyScale.noteMask==borrowedMask&&
        NativeGuideReadback::decode(onlyScale.encode()).scaleOnly,"RappSon scale-only evidence preserves borrowed note and honest readback");
    guided->observeEstimate(22,{9,1,.16f},{});guided->consume();
    req(guided->guideReadback().following&&!guided->guideReadback().scaleOnly&&
        guided->guideReadback().noteMask==borrowedMask,"relative key does not invalidate shared pitch-class authority");
    guided->observeEstimate(22,cMajor,borrowed);guided->consume();
    // A weak chord estimate is missing evidence, not a confirmed change.
    for(int block=0;block<30;++block){
        const auto weak=block%2?armix::harmony::MusicChordEstimate{4,0,.079f,0}:armix::harmony::MusicChordEstimate{};
        guided->observeEstimate(22,cMajor,weak);
        for(int i=0;i<n;++i)a[i]=b[i]=.13f*float(std::sin(2.*std::numbers::pi*415.3*((240+block)*n+i)/rate));
        guided->render(a.data(),b.data(),n);guided->meters.read(landed,rev);
        req(guided->guideReadback().noteMask==borrowedMask,"borrowed chord survives intermittent uncertain estimate");
        req(!landed.voiced||landed.note==68,"held vocal target remains G sharp");
    }
    for(int block=0;block<15;++block){guided->observeEstimate(22,cMajor,{});a.fill(0);b.fill(0);guided->render(a.data(),b.data(),n);}
    guided->consume();req(guided->guideReadback().following&&guided->guideReadback().noteMask==cScale,"uncertain chord expires independently of valid key");
    guided->observeEstimate(22,cMajor,borrowed);guided->consume();
    guided->observeEstimate(22,cMajor,{5,0,.20f,0});guided->consume();
    req(guided->guideReadback().chord==5&&guided->guideReadback().noteMask==cScale,"confident new chord replaces prior immediately");
    guided->observeEstimate(22,cMajor,borrowed);guided->consume();
    const armix::harmony::MusicKeyEstimate dMajor{2,0,.16f};
    guided->observeEstimate(22,dMajor,{});guided->consume();
    req(guided->guideReadback().chord<0&&guided->guideReadback().noteMask==scaleMask(2,0),"old chord cannot cross key change");
    guided->observeEstimate(22,cMajor,borrowed);guided->consume();
    req(guided->guideReadback().chord==4&&guided->guideReadback().noteMask==borrowedMask,"simultaneous new key plus chord admitted together");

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
    renderedTransitionProbe();
    std::cout<<"RAPPSON_NATIVE_CORE PASS manual_pcm=63500 stereo_samples_each pdc=1536 guide=1 fallback=1 state=1 shared=2 stale_resume=0 borrowed_target=68 uncertainty_no_tune=1\n";
}
