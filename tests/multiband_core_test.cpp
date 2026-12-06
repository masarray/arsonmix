// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/multiband/MultibandViewModel.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>
using namespace armix::builtin_fx::multiband;
static void check(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
static Settings neutral(double rate) {
    Settings s;s.crossover={140.,2000.,std::min(10000.,rate*.4)};
    for(auto& b:s.band)b.compressor.enabled=false;
    return s;
}
static Core make(const Settings& s,double rate){
    Prepared p;Core c;check(Core::prepareSettings(s,rate,1,p),"prepare settings");
    check(c.prepare(p),"prepare core");return c;
}
int main(){
    check(std::abs(gainLaw(-10.,Stage{-20.,2.,0.,-60.,20.,100.,true})+5.)<1.e-12,"hard knee");
    Stage s{-20.,4.,8.,-3.,20.,100.,true};
    check(std::abs(gainLaw(-20.,s)+.75)<1.e-12,"soft knee midpoint");
    check(gainLaw(0.,s)==-3.&&gainLaw(-30.,s)==0.,"range");
    double worst=0.;
    for(double rate:{32000.,44100.,48000.,96000.}){
        const auto st=neutral(rate);
        for(double hz:{30.,100.,140.,200.,500.,1000.,2000.,5000.,10000.}){
            if(hz>=rate*.45)continue;
            auto c=make(st,rate);
            const auto n=static_cast<std::size_t>(rate);
            std::vector<float> l(n),r(n);
            for(std::size_t i=0;i<n;++i)l[i]=r[i]=static_cast<float>(.5*std::sin(2.*pi*hz*i/rate));
            double input=0.;for(std::size_t i=n/2;i<n;++i)input+=l[i]*l[i];
            c.process(l.data(),r.data(),n);
            double output=0.;for(std::size_t i=n/2;i<n;++i){output+=l[i]*l[i];check(l[i]==r[i],"stereo symmetry");}
            worst=std::max(worst,std::abs(10.*std::log10(output/input)));
        }
    }
    check(worst<.02,"neutral reconstruction magnitude > .02 dB");
    std::cout<<"worst neutral magnitude dB "<<worst<<'\n';
    const double rate=48000.;Settings st;for(auto& b:st.band){b.compressor.threshold=-24.;b.compressor.ratio=4.;b.compressor.knee=0.;b.compressor.range=-18.;}
    constexpr std::size_t n=48000;std::vector<float> l(n),r(n),a(n),b(n);
    for(std::size_t i=0;i<n;++i){l[i]=static_cast<float>(.5*std::sin(2.*pi*500.*i/rate));r[i]=l[i]*.3f;}
    a=l;b=r;auto one=make(st,rate),chunked=make(st,rate);
    const auto begin=std::chrono::steady_clock::now();one.process(l.data(),r.data(),n);
    const auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-begin).count();
    for(std::size_t i=0;i<n;){auto len=std::min(n-i,std::size_t(1+i%257));chunked.process(a.data()+i,b.data()+i,len);i+=len;}
    check(l==a&&r==b,"PCM block partition invariance");
    check(one.meter().samplePosition==n&&chunked.meter().samplePosition==n,"sample timeline");
    check(one.meter().compressorGr[1][0]<-3.,"compression active");
    check(std::abs(one.meter().compressorGr[1][0]-one.meter().compressorGr[1][1])<1.e-9,"stereo linked");
    check(one.meter().limiterGr[1][0]==0.,"disabled limiter");
    std::cout<<"48000 stereo frames elapsed seconds (advisory) "<<elapsed<<" GR "<<one.meter().compressorGr[1][0]<<'\n';
    Prepared p;st.band[1].stereoLink=0.;check(Core::prepareSettings(st,rate,2,p)&&one.apply(p),"unlink");
    for(std::size_t i=0;i<n;++i){l[i]=static_cast<float>(.5*std::sin(2.*pi*500.*i/rate));r[i]=l[i]*.03f;}
    one.process(l.data(),r.data(),n);
    check(one.meter().compressorGr[1][0]<one.meter().compressorGr[1][1]-3.,"unlinked independent");
    st.band[1].limiter.enabled=true;st.band[1].limiter.threshold=-40.;
    check(Core::prepareSettings(st,rate,3,p)&&one.apply(p),"limiter apply");
    for(std::size_t i=0;i<n;++i)l[i]=r[i]=static_cast<float>(.5*std::sin(2.*pi*500.*i/rate));
    one.process(l.data(),r.data(),n);check(one.meter().limiterGr[1][0]<-3.,"limiter independent");
    st.bypass=true;check(Core::prepareSettings(st,rate,4,p)&&one.apply(p),"bypass edit");
    std::fill(l.begin(),l.end(),.125f);r=l;one.process(l.data(),r.data(),n);
    check(l.back()==.125f&&r.back()==.125f&&one.meter().compressorGr[1][0]==0.,"settled bypass identity");
    one.resetHolds();check(one.meter().maxCompressorGr[1][0]==0.,"hold reset");
    check(!one.apply(p),"stale revision");
    st.crossover={1000.,500.,10000.};check(!Core::prepareSettings(st,rate,5,p),"reject unordered topology");
    st=neutral(rate);st.crossover[0]=std::numeric_limits<double>::quiet_NaN();check(!Core::prepareSettings(st,rate,5,p),"reject NaN");
    auto clean=make(neutral(rate),rate);l[0]=std::numeric_limits<float>::infinity();r[0]=std::numeric_limits<float>::quiet_NaN();
    clean.process(l.data(),r.data(),n);for(float x:l)check(std::isfinite(x),"finite recovery");
    // Automated crossover movement must remain finite and bounded, not a zero-phase claim.
    auto moving=make(neutral(rate),rate);
    for(unsigned j=2;j<70;++j){
        auto v=neutral(rate);v.crossover={j%2?70.:500.,j%2?900.:4000.,j%2?7000.:14000.};
        check(Core::prepareSettings(v,rate,j,p)&&moving.apply(p),"topology update");
        for(std::size_t i=0;i<256;++i)l[i]=r[i]=static_cast<float>(.4*std::sin((i+256*j)*.13));
        moving.process(l.data(),r.data(),256);
        for(std::size_t i=0;i<256;++i)check(std::isfinite(l[i])&&std::abs(l[i])<3.,"bounded crossover transition");
    }
    Binding bind;auto settings=neutral(rate);
    check(bind.prepare(settings,rate,17),"binding prepare");
    settings.band[0].makeupDb=3.;
    check(!bind.submit(settings,16,2),"wrong generation");
    check(bind.submit(settings,17,2),"queue validated transaction");
    check(!bind.quiescent(),"pending control is not quiescent");
    check(bind.acceptedRevision()==1&&bind.acceptedSettings().band[0].makeupDb==0.,"no optimistic accepted state");
    std::fill(l.begin(),l.end(),.125f);r=l;bind.process(l.data(),r.data(),2048);
    Binding::Ack ack;check(bind.pollAck(ack)&&ack.applied&&ack.revision==2,"audio ACK");
    check(bind.acceptedRevision()==2&&bind.acceptedSettings().band[0].makeupDb==3.,"actual accepted readback");
    Binding::Snapshot snap;check(bind.pollMeter(snap)&&snap.generation==17&&snap.meter.revision==2&&snap.meter.samplePosition==2048,"coherent generation/revision/PCM snapshot");
    check(!bind.submit(settings,17,2),"stale control revision");
    for(std::uint64_t j=3;j<11;++j)check(bind.submit(settings,17,j),"bounded queue capacity");
    check(!bind.submit(settings,17,11),"bounded backpressure");
    for(unsigned i=0;i<8;++i)bind.process(l.data(),r.data(),256);
    for(std::uint64_t j=3;j<11;++j)check(bind.pollAck(ack)&&ack.applied&&ack.revision==j,"ordered completions");
    check(bind.quiescent(),"drained controls");
    ViewModel vm;vm.select(2);vm.editor(Editor::limiter);vm.display(Display::overlay);
    check(bind.acceptedRevision()==10&&bind.quiescent(),"view navigation audio neutral");
    auto base=neutral(rate);base.band[0].compressor.threshold=-20.;base.band[1].compressor.threshold=-30.;
    Settings linked;
    check(ViewModel::edit(base,linked,0,Param::threshold,-25.,false,3),"relative linked edit");
    check(linked.band[0].compressor.threshold==-25.&&linked.band[1].compressor.threshold==-35.&&linked.band[2].compressor.threshold==-24.,"preserve relative offsets");
    check(ViewModel::edit(base,linked,0,Param::attack,40.,false,3)&&std::abs(linked.band[1].compressor.attackMs-40.)<1.e-10,"linked log time");
    check(!ViewModel::edit(base,linked,0,Param::makeup,2.,true,0),"stage scope rejection");
    const auto desc=descriptor(Param::attack);check(std::abs(fromNormalized(toNormalized(15.,desc),desc)-15.)<1.e-10,"log mapping inverse");
    // A DC step in low band isolates the gain-time law from sinusoidal detector ripple.
    auto dyn=neutral(rate);dyn.band[0].compressor=Stage{-20.,4.,0.,-18.,20.,100.,true};
    auto envelope=make(dyn,rate);std::fill(l.begin(),l.end(),.5f);r=l;
    envelope.process(l.data(),r.data(),n);
    const double target=gainLaw(levelDb(.5),dyn.band[0].compressor);
    check(std::abs(envelope.meter().compressorGr[0][0]-target)<.05,"steady feedforward gain law");
    std::fill(l.begin(),l.end(),.005f);r=l;envelope.process(l.data(),r.data(),n);
    check(std::abs(envelope.meter().compressorGr[0][0])<.01,"settled release");
    std::cout<<"multiband core, binding and view model PASS\n";
}
