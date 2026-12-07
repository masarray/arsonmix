// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/multiband/MultibandViewModel.h"
#include "../engine/builtin_fx/multiband/MultibandStateCodec.h"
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
    // Actual fast-release bass harmonic distortion, not a curve fixture.
    auto bass=neutral(rate);bass.band[0].compressor=Stage{-24.,4.,0.,-24.,.1,5.,true};
    auto bassCore=make(bass,rate);
    for(std::size_t i=0;i<n;++i)l[i]=r[i]=static_cast<float>(.5*std::sin(2.*pi*50.*i/rate));
    bassCore.process(l.data(),r.data(),n);
    const auto harmonic=[&](unsigned h){
        double re=0.,im=0.;for(std::size_t i=n/2;i<n;++i){
            const double theta=2.*pi*50.*h*i/rate;
            re+=l[i]*std::cos(theta);im+=l[i]*std::sin(theta);
        }return std::hypot(re,im);
    };
    const double fundamental=harmonic(1);double distortion=0.;
    for(unsigned h=2;h<=10;++h){const auto v=harmonic(h);distortion+=v*v;}
    const double thd=std::sqrt(distortion)/fundamental;
    std::cout<<"50 Hz fast release settled THD ratio "<<thd<<'\n';
    check(fundamental>1.&&thd<.012,"bass detector ripple / THD");
    // Stage enable transition is independent of the stored release.
    auto stageOff=neutral(rate);stageOff.band[0].compressor=Stage{-24.,4.,0.,-24.,1.,3000.,true};
    auto stageCore=make(stageOff,rate);
    std::fill(l.begin(),l.end(),.5f);r=l;stageCore.process(l.data(),r.data(),n);
    check(stageCore.meter().compressorGr[0][0]<-8.,"stage compressed");
    stageOff.band[0].compressor.enabled=false;
    check(Core::prepareSettings(stageOff,rate,2,p)&&stageCore.apply(p),"stage disable");
    std::fill(l.begin(),l.end(),.5f);r=l;stageCore.process(l.data(),r.data(),960);
    check(std::abs(l[959]-.5f)<.001&&stageCore.meter().compressorGr[0][0]==0.,"stage off within 20 ms");
    auto impulse=make(neutral(rate),rate);std::fill(l.begin(),l.end(),0.f);r=l;l[0]=r[0]=.5f;
    impulse.process(l.data(),r.data(),n);
    double energy=0.;for(float x:l)energy+=double(x)*x;
    check(std::abs(energy-.25)<1.e-6&&std::abs(l[0])>1.e-6,"impulse reconstruction energy and causal arrival");
    auto aud=neutral(rate);aud.soloMask=1;auto solo=make(aud,rate);
    for(std::size_t i=0;i<n;++i)l[i]=r[i]=static_cast<float>(.5*std::sin(2.*pi*5000.*i/rate));
    solo.process(l.data(),r.data(),n);double soloPower=0.;
    for(std::size_t i=n/2;i<n;++i)soloPower+=l[i]*l[i];
    check(soloPower<.001,"low band audition rejects high signal");
    // Real stereo PCM FFT (anti-phase L/R must not cancel).
    Binding analyzer;auto cleanSettings=neutral(rate);cleanSettings.bypass=true;
    check(analyzer.prepare(cleanSettings,rate,91),"analyzer prepare");
    analyzer.setSpectrumEnabled(true);
    constexpr unsigned bin=64;
    for(std::size_t i=0;i<fftSize;++i){l[i]=static_cast<float>(.5*std::sin(2.*pi*bin*i/fftSize));r[i]=-l[i];}
    analyzer.process(l.data(),r.data(),fftSize);
    SpectrumFrame frame;check(analyzer.pollSpectrum(frame)&&frame.revision==1&&frame.generation==91&&frame.firstSample==0&&frame.dry,"actual coherent spectrum frame");
    SpectrumAnalysis fft;const auto spec=fft.analyze(frame);
    check(std::abs(spec.pre[bin]-levelDb(.5))<.03&&spec.pre==spec.post,"FFT calibration and stereo antiphase bypass");
    Binding::Snapshot rms;check(analyzer.pollMeter(rms)&&rms.meter.frames==fftSize&&std::abs(std::sqrt(rms.meter.outputPower[0]/rms.meter.frames)-.5/std::sqrt(2.))<.001,"actual RMS telemetry");
    analyzer.setSpectrumEnabled(false);analyzer.process(l.data(),r.data(),fftSize);
    check(!analyzer.pollSpectrum(frame),"hidden analyzer does not capture");
    cleanSettings.soloMask=4;cleanSettings.band[2].makeupDb=2.5;
    auto payload=StateCodec::encode(cleanSettings);Settings restored;
    check(StateCodec::decode(payload.data(),payload.size(),rate,restored)&&restored.band[2].makeupDb==2.5&&!restored.bypass&&!restored.soloMask,"state codec clears audition and host bypass");
    payload[4]=99;check(!StateCodec::decode(payload.data(),payload.size(),rate,restored),"reject unknown state version");
    // V2 extension preserves legacy bytes and defaults.
    auto ext=neutral(rate);ext.band[1].detector=Detector::envelope;ext.band[1].autoMakeup=true;ext.midSide=true;ext.inputLinked=false;ext.outputLinked=false;ext.inputRightDb=-6.;ext.outputRightDb=3.;
    auto exBytes=StateCodec::encode(ext);check(StateCodec::decode(exBytes.data(),exBytes.size(),rate,restored)&&restored==ext,"V2 extended state roundtrip");
    auto legacy=StateCodec::encode(neutral(rate));legacy[4]=1;
    check(StateCodec::decode(legacy.data(),StateCodec::legacyBytes,rate,restored)&&restored==neutral(rate),"V1 state migration");
    auto unlinked=neutral(rate);unlinked.inputLinked=false;unlinked.inputRightDb=-6.;unlinked.outputLinked=false;unlinked.outputRightDb=-6.;
    auto trims=make(unlinked,rate);std::fill(l.begin(),l.end(),.25f);r=l;trims.process(l.data(),r.data(),n);
    check(std::abs(r.back()/l.back()-dbGain(-12.))<.001,"independent physical LR input/output trim");
    auto ms=neutral(rate);ms.midSide=true;auto msCore=make(ms,rate);
    auto lrCore=make(neutral(rate),rate);for(std::size_t i=0;i<n;++i){l[i]=float(.2*std::sin(i*.07));r[i]=float(.13*std::sin(i*.13));}
    a=l;b=r;msCore.process(l.data(),r.data(),n);lrCore.process(a.data(),b.data(),n);
    double err=0.;for(std::size_t i=0;i<n;++i)err=std::max({err,std::abs(double(l[i])-a[i]),std::abs(double(r[i])-b[i])});
    check(err<1.e-6,"M/S neutral reconstruction");
    ms.band[0].compressor=Stage{-30.,4.,0.,-18.,5.,100.,true};ms.band[0].stereoLink=0.;ms.band[0].detector=Detector::envelope;
    auto mid=make(ms,rate);std::fill(l.begin(),l.end(),.25f);r=l;mid.process(l.data(),r.data(),n);
    check(mid.meter().compressorGr[0][0]<-5.&&mid.meter().compressorGr[0][1]>-.01&&std::abs(l.back()-r.back())<1.e-6,"actual M/S envelope detection");
    ms.band[0].autoMakeup=true;check(autoMakeupDb(ms.band[0])>0.&&autoMakeupDb(ms.band[0])<=6.,"bounded auto makeup law");
    auto autoCore=make(ms,rate);std::fill(a.begin(),a.end(),.25f);b=a;autoCore.process(a.data(),b.data(),n);
    check(std::abs(a.back())>std::abs(l.back())*1.1,"actual auto makeup PCM");
    auto grouped=neutral(rate);grouped.splitMask=0;auto merged=make(grouped,rate);auto separate=make(neutral(rate),rate);
    for(std::size_t i=0;i<n;++i){l[i]=float(.2*std::sin(i*.07));r[i]=float(.13*std::sin(i*.13));}a=l;b=r;merged.process(l.data(),r.data(),n);separate.process(a.data(),b.data(),n);
    check(l==a&&r==b,"single group phase-matched neutral reconstruction");
    grouped.band[0].compressor=Stage{-30.,4.,0.,-18.,5.,100.,true};check(Core::prepareSettings(grouped,rate,2,p)&&merged.apply(p),"merged root compression");
    for(std::size_t i=0;i<n;++i)l[i]=r[i]=float(.3*std::sin(2.*pi*5000.*i/rate));
    merged.process(l.data(),r.data(),n);
    check(merged.meter().compressorGr[0][0]<-5.&&merged.meter().compressorGr[3][0]==0.,"one detector acts on merged high-frequency slice");
    grouped.splitMask=7;check(Core::prepareSettings(grouped,rate,3,p)&&merged.apply(p),"restore boundaries");
    for(std::size_t i=0;i<n;++i)l[i]=r[i]=float(.3*std::sin(2.*pi*5000.*i/rate));
    merged.process(l.data(),r.data(),n);
    check(merged.meter().activeSplitMask==7&&merged.meter().topologyWet==1.&&merged.meter().compressorGr[0][0]>-.1,"settled split restores independent detector");
    double jump=0.;for(std::size_t i=1;i<n;++i)jump=std::max(jump,std::abs(double(l[i])-l[i-1]));
    check(jump<.4,"bounded topology transition");
    grouped.splitMask=0;grouped.soloMask=2;check(!Core::prepareSettings(grouped,rate,4,p),"inactive solo identity rejected");
    auto boundary=neutral(rate);boundary.splitMask=4;Settings shifted;
    check(ViewModel::moveBoundary(boundary,shifted,2,300.,rate*.45)&&shifted.crossover[2]==300.&&shifted.crossover[1]<300./1.12&&Core::prepareSettings(shifted,rate,1,p),"active boundary crosses dormant cuts");
    auto topologyBytes=StateCodec::encode(shifted);check(StateCodec::decode(topologyBytes.data(),topologyBytes.size(),rate,restored)&&restored==shifted,"group topology persisted");
    check(!ViewModel::edit(shifted,linked,1,Param::ratio,3.,false,15),"inactive group cannot receive independent edit");
    // Neutral real-time basis rotation must preserve the phase-reference PCM.
    auto basisSwitch=make(neutral(rate),rate),basisReference=make(neutral(rate),rate);auto basisSettings=neutral(rate);basisSettings.midSide=true;
    check(Core::prepareSettings(basisSettings,rate,2,p)&&basisSwitch.apply(p),"M/S ramp");
    for(std::size_t i=0;i<n;++i){l[i]=float(.2*std::sin(i*.07));r[i]=float(.13*std::sin(i*.13));}a=l;b=r;basisSwitch.process(l.data(),r.data(),n);basisReference.process(a.data(),b.data(),n);
    err=0.;for(std::size_t i=0;i<n;++i)err=std::max({err,std::abs(double(l[i])-a[i]),std::abs(double(r[i])-b[i])});check(err<1.e-6,"neutral basis transition transparency");
    // Measurement must see every intermediate peak and RMS window, not
    // just the latest display snapshot; queue overflow is a detectable gap.
    Binding measurement;auto dryMeasurement=neutral(rate);dryMeasurement.bypass=true;
    check(measurement.prepare(dryMeasurement,rate,101),"measurement prepare");
    for(int i=0;i<3;++i){std::fill_n(l.begin(),1600,i==1?.9f:.1f);std::fill_n(r.begin(),1600,i==1?.9f:.1f);measurement.process(l.data(),r.data(),1600);}
    std::uint64_t end=0;double peak=0.,power=0.;
    for(int i=0;i<3;++i){Binding::Snapshot window;check(measurement.pollMeterWindow(window)&&Binding::contiguousMeterWindow(end,window.meter),"ordered measurement windows");end=window.meter.samplePosition;peak=std::max(peak,window.meter.outputPeak[0]);power+=window.meter.outputPower[0];}
    check(end==4800&&peak>.89&&power>1300.,"intermediate peak and RMS retained");
    for(int i=0;i<10;++i){std::fill_n(l.begin(),1600,.1f);std::fill_n(r.begin(),1600,.1f);measurement.process(l.data(),r.data(),1600);}
    Binding::Snapshot dropped;while(measurement.pollMeterWindow(dropped))end=dropped.meter.samplePosition;
    std::fill_n(l.begin(),1600,.1f);std::fill_n(r.begin(),1600,.1f);measurement.process(l.data(),r.data(),1600);
    check(measurement.pollMeterWindow(dropped)&&!Binding::contiguousMeterWindow(end,dropped.meter),"telemetry overflow gap detected");
    // Connected transient program surrogate: low bass + decaying mid/high
    // percussion, alternate wet/bypass and dynamics automation on real PCM.
    // Explicitly not a subjective music listening test.
    auto program=neutral(rate);for(auto& band:program.band){band.compressor.enabled=true;band.compressor.ratio=3.;band.compressor.threshold=-26.;}
    auto burst=make(program,rate);double previous=0.,maxJump=0.,maxAbs=0.;std::uint64_t pos=0;
    for(unsigned j=0;j<180;++j){
        if(j%30==0){program.bypass=(j/30)%2!=0;program.band[1].compressor.enabled=(j/30)%3!=0;
            program.band[2].makeupDb=(j/30)%2?3.:0.;
            check(Core::prepareSettings(program,rate,j+2,p)&&burst.apply(p),"transient automation");}
        for(std::size_t i=0;i<256;++i,++pos){
            const double t=double(pos)/rate,env=std::exp(-double(pos%6000)/1200.);
            const double x=.16*std::sin(2.*pi*72.*t)+env*(.10*std::sin(2.*pi*430.*t)+.07*std::sin(2.*pi*3600.*t));
            l[i]=static_cast<float>(x);r[i]=static_cast<float>(.75*x);a[i]=l[i];b[i]=r[i];}
        burst.process(l.data(),r.data(),256);
        for(std::size_t i=0;i<256;++i){check(std::isfinite(l[i])&&std::isfinite(r[i]),"transient finite");
            maxJump=std::max(maxJump,std::abs(double(l[i])-previous));maxAbs=std::max(maxAbs,std::abs(double(l[i])));previous=l[i];}
        if(program.bypass&&j%30>=4)for(std::size_t i=0;i<256;++i)check(l[i]==a[i]&&r[i]==b[i],"automated settled bypass exact PCM");
    }
    check(maxJump<.4&&maxAbs<.8,"transient automation bounded");
    std::cout<<"transient surrogate max sample delta "<<maxJump<<" max amplitude "<<maxAbs<<'\n';
    std::cout<<"multiband core, binding, spectrum, state and acoustic regression PASS\n";
}
