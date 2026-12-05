// SPDX-License-Identifier: AGPL-3.0-only
#include "dsp/Engine.h"
#include <iostream>
#include <cstdlib>
#include <memory>
#include <vector>
#include <chrono>
using namespace rappson;using namespace rappson::dsp;
static void req(bool ok,const char* msg){if(!ok){std::cerr<<"M6BC_FAIL "<<msg<<'\n';std::exit(1);}}
static void model(){
    unsigned caughtOld=0,caughtNew=0,glideTicks=0,vibratoWrong=0;
    for(float base:{45.f,57.f,69.f,81.f})for(int direction:{-1,1}){
        PhraseNoteDecision a;TransitionNoteDecision b;a.prepare(1000);b.prepare(1000);
        auto step=[&](float m){int p=nearestNote(m,0xfff);return std::pair{a.update(m,p,0xfff,.97f,6,1.f),b.update(m,p,0xfff,.97f,6,1.f)};};
        for(int i=0;i<100;++i)step(base);
        // 24ms slightly mistuned semitone note followed by original note.
        bool x=false,y=false;const int dest=static_cast<int>(base)+direction;
        for(int i=0;i<24;++i){auto [u,v]=step(base+.79f*direction);x|=u==dest;y|=v==dest;}
        caughtOld+=x;caughtNew+=y;req(y,"short offset note recognized");
        for(int i=0;i<100;++i)step(base);
        for(int i=0;i<150;++i){step(base+direction*3.f*i/149.f);if(b.glide()>.5f)++glideTicks;}
        for(int i=0;i<50;++i)step(base+direction*3.f);
        req(b.glide()<.01f,"glide settles");
        a.reset();b.reset();
        for(int i=0;i<1000;++i){auto [u,v]=step(base+.70f*std::sin(2.f*pi*5.f*i/1000.f));(void)u;if(i>150&&v!=static_cast<int>(base))++vibratoWrong;}
        req(b.glide()<.01f,"wide vibrato not treated as glide");
    }
    req(caughtNew>caughtOld&&vibratoWrong==0&&glideTicks>200,"short-note and glide evidence");
    std::cout<<"M6BC_MODEL old_short="<<caughtOld<<" new_short="<<caughtNew<<" glide_ticks="<<glideTicks<<" wrong_vibrato="<<vibratoWrong<<'\n';
}
static void seam(){
    VoiceContinuity a;CoherentVoiceContinuity b;a.prepare(48000);b.prepare(48000);
    double p=0,q=0,d=0;unsigned count=0;
    for(int i=0;i<48000;++i){
        const float x=.2f*std::sin(2.f*pi*220.f*i/48000.f),y=.2f*std::sin(2.f*pi*220.f*i/48000.f+1.9f);
        const float u=a.process(x,y,true,true,.5f,1.f),v=b.process(x,y,true,true,.5f,1.f);
        if(i>10000){p+=u*u;q+=v*v;d+=x*x;++count;}
    }
    req(q>p*1.25&&q<d*1.05,"seam partial-coverage energy improvement bounded");
    req(b.process(.1f,-.2f,false,false,0.f,1.f)==.1f,"unsupported exact dry");
    std::cout<<"M6C_SEAM old_db="<<10*std::log10(p/d)<<" new_db="<<10*std::log10(q/d)<<" samples="<<count<<'\n';
}
struct R {std::vector<float> y;unsigned shortHits=0,stable=0,total=0;double glideError=0,spikes=0,energy=0,cpu=0,pitchError=0;unsigned dips=0;};
template<class E> R render(double rate,int block,float base,float h){
    auto e=std::make_unique<E>();req(e->prepare(rate,LatencyMode::balanced32,QualityMode::advanced),"prepare");
    PreviewPort p;p.write(Param::scale,2);p.write(Param::input,3);p.write(Param::fxOn,0);p.write(Param::play,0);p.write(Param::tune,1);p.write(Param::formant,1);p.write(Param::humanize,h);p.write(Param::retune,3);req(e->trySetParameters(p.capture()),"state");
    const unsigned n=static_cast<unsigned>(rate*2),hop=static_cast<unsigned>(rate*.001),lat=e->latencySamples();
    R r;r.y.resize(n);double phase=0;
    auto midi=[&](double t){if(t<.25)return double(base)+.22;if(t<.295)return double(base)+.79;if(t<.55)return double(base)+.22;if(t<.70)return double(base)+.22+3.*(t-.55)/.15;if(t<1.)return double(base)+3.22;if(t<1.4)return double(base)+3.22+.55*std::sin(2.*pi*5.*(t-1.));return double(base)+3.22;};
    for(unsigned i=0;i<n;++i){const double t=i/rate;phase+=2.*pi*440.*std::exp2((midi(t)-69.)/12.)/rate;const float env=t<1.5||t>1.55?1.f:.04f;r.y[i]=env*static_cast<float>(.17*std::sin(phase)+.08*std::sin(2.*phase+.2)+.04*std::sin(3.*phase+.4));}
    const auto dry=r.y;
    for(unsigned at=0;at<n;){
        const unsigned k=std::min({static_cast<unsigned>(block),n-at,hop-at%hop});
        const auto t0=std::chrono::steady_clock::now();e->processPrepared(r.y.data()+at,nullptr,static_cast<int>(k));r.cpu+=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();at+=k;if(at%hop||at<lat)continue;
        const double t=(at-lat)/rate;const auto m=e->telemetry();
        if(t>.265&&t<.295&&m.voiced&&m.targetNote==static_cast<int>(base)+1)++r.shortHits;
        if(t>.78&&t<.96){++r.total;if(m.voiced&&m.targetNote==static_cast<int>(base)+3)++r.stable;}
        if(t>.60&&t<.69&&m.voiced)r.glideError+=std::abs(m.correctionCents+22.);
    }
    for(float x:r.y)req(std::isfinite(x)&&std::abs(x)<=8,"finite output");
    const unsigned window=static_cast<unsigned>(rate*.025);
    for(unsigned at=lat+static_cast<unsigned>(rate*.15);at+window<n;at+=window/5){
        double x=0,y=0,sp=0;for(unsigned j=0;j<window;++j){const auto k=at+j;x+=dry[k-lat]*dry[k-lat];y+=r.y[k]*r.y[k];if(j>=2)sp=std::max(sp,static_cast<double>(std::abs(r.y[k]-2*r.y[k-1]+r.y[k-2])));}
        if(x/window<.001)continue;
        if(y<x*.501187)++r.dips;
        r.spikes=std::max(r.spikes,sp/std::sqrt(x/window));r.energy+=y;
    }
    // Record all register failures before deciding whether the candidate is admissible.
    // Independent autocorrelation on output steady plateau, not input detector.
    const int center=static_cast<int>(rate*.88)+static_cast<int>(lat),width=static_cast<int>(rate*.025);
    const double target=440.*std::exp2((base+3.-69.)/12.),period=rate/target;
    auto correlation=[&](int lag){double xy=0,xx=0,yy=0;for(int j=center-width;j<center+width;j+=2){double x=r.y[j],y=r.y[j-lag];xy+=x*y;xx+=x*x;yy+=y*y;}return xy/std::sqrt(xx*yy+1.e-20);};
    int best=static_cast<int>(period);double top=-2;for(int k=static_cast<int>(period*.92);k<=static_cast<int>(period*1.08);++k){const auto q=correlation(k);if(q>top){top=q;best=k;}}
    const double a=correlation(best-1),b=correlation(best),c=correlation(best+1),den=a-2*b+c;const double lag=best+(std::abs(den)>1.e-9?std::clamp(.5*(a-c)/den,-.5,.5):0.);
    r.pitchError=1200.*std::log2(rate/(lag*target));
    return r;
}
int main(){
    model();seam();
    unsigned oa=0,na=0,od=0,nd=0,baselineLimits=0,candidateFailures=0,highRecovered=0;double og=0,ng=0;std::vector<double> ratios;
    for(double rate:{32000.,48000.,96000.})for(float base:{45.f,57.f,69.f,76.f,81.f}){
        auto a=render<MusicalFocusedEngine>(rate,64,base,100),b=render<TransitionFocusedEngine>(rate,64,base,100),c=render<ExpressiveFocusedEngine>(rate,64,base,100),d=render<ExpressiveFocusedEngine>(rate,257,base,100);
        req(c.y==d.y,"partition parity");req(c.shortHits==b.shortHits,"seam does not change intent");
        const auto high=render<HighRegisterFocusedEngine>(rate,64,base,100);
        const auto highOther=render<HighRegisterFocusedEngine>(rate,257,base,100);
        req(high.y==highOther.y,"high register partition parity");
        if(high.stable>=high.total*.95&&std::abs(high.pitchError)<25.&&a.stable<a.total*.95)++highRecovered;
        req(high.stable>=c.stable,"fractional guard cannot regress stable target count");
        std::cout<<"M6BC_HIGH rate="<<rate<<" base="<<base<<" stable="<<high.stable<<'/'<<high.total<<" output_local_error="<<high.pitchError<<'\n';
        const bool supported=a.stable>=a.total*.95&&std::abs(a.pitchError)<25.;
        if(!supported)++baselineLimits;
        const bool candidateOK=b.stable>=b.total*.95&&c.stable>=c.total*.95&&std::abs(b.pitchError)<25.&&std::abs(c.pitchError)<25.;
        if((supported&&!candidateOK)||b.stable<a.stable||c.stable<a.stable)++candidateFailures;
        if(supported){oa+=a.shortHits;na+=b.shortHits;og+=a.glideError;ng+=b.glideError;od+=b.dips;nd+=c.dips;}
        std::cout<<"M6BC_REGISTER rate="<<rate<<" base="<<base<<" stable_old="<<a.stable<<'/'<<a.total<<" stable_transition="<<b.stable<<" stable_seam="<<c.stable<<" error_old="<<a.pitchError<<" error_transition="<<b.pitchError<<" error_seam="<<c.pitchError<<" baseline_supported="<<supported<<'\n';
        ratios.push_back(c.cpu/a.cpu);
        std::cout<<"M6BC_AUDIO rate="<<rate<<" base="<<base<<" old_short_ticks="<<a.shortHits<<" new_short_ticks="<<b.shortHits<<" old_glide_error="<<a.glideError<<" new_glide_error="<<b.glideError<<" transition_dips="<<b.dips<<" seam_dips="<<c.dips<<" cpu_ratio="<<ratios.back()<<'\n';
    }
    req(na>oa&&ng<og,"end-to-end transition benefit");req(nd<=od,"no aggregate seam dip regression");
    std::sort(ratios.begin(),ratios.end());
    std::cout<<"M6BC_SUMMARY old_short_ticks="<<oa<<" new_short_ticks="<<na<<" old_glide_error="<<og<<" new_glide_error="<<ng<<" before_dips="<<od<<" after_dips="<<nd<<" median_cpu_ratio="<<ratios[ratios.size()/2]<<" baseline_limits="<<baselineLimits<<" candidate_failures="<<candidateFailures<<'\n';
    req(candidateFailures==0,"no candidate stable-note regression");
    std::cout<<"M6BC_HIGH_RECOVERY "<<highRecovered<<"/"<<baselineLimits<<'\n';
    req(highRecovered==baselineLimits&&baselineLimits==3,"restore all inherited high register failures");
}
