// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/anti_noiz/AntiNoizNativeSession.h"
#include "../tools/anti-noiz/RtAllocationProbe.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <random>
#include <limits>
using namespace armix::builtin_fx::anti_noiz;
void check(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::abort();}}
static void testThresholdDirection(){
    auto expander=NativeSession::roomStarter().manual;
    const auto low=ManualExpander::cut(-54.f,expander);
    expander.thresholdDb+=6.f;
    check(ManualExpander::cut(-54.f,expander)>low&&ManualExpander::cut(-20.f,expander)==0.f,
          "clockwise threshold expands more quiet sound, not normal speech");
    const auto gain=[](float offset){
        return ManualSpectral::target(4.f,std::pow(10.f,-offset/10.f),.2f,.72f);
    };
    check(gain(-6.f)>gain(0.f)&&gain(0.f)>gain(6.f)&&gain(6.f)>=.2f,
          "clockwise spectral threshold offset yields stronger suppression within the reduction cap");
}
static void testSpectralEditsKeepExpanderTimeline(){
    Core ref,edited;
    const auto defaults=NativeSession::roomStarter();
    check(ref.setSettings(defaults)&&edited.setSettings(defaults)&&ref.prepare(48000,1)&&edited.prepare(48000,1),
          "independent cold spectral control comparison");
    std::array<float,127> a{},b{};
    for(int block=0;block<1100;++block){
        for(int i=0;i<127;++i){
            const int at=block*127+i;
            const double amp=at%24000<4600?.075:at%16000<7000?.0016:.0044;
            a[i]=float(amp*std::sin(.11*at));b[i]=a[i];
        }
        if(block%3==1){auto s=defaults;s.noiseOffsetDb=float(block%39-19);check(edited.setSettings(s),"spectral-only setup");}
        ref.process(a.data(),nullptr,127);edited.process(b.data(),nullptr,127);
        check(a==b&&ref.residualGain()==edited.residualGain(),"spectral-only edits cannot retime the expander");
    }
}
static void testAuditionReturnsOverFiveMilliseconds(){
    constexpr int rate=48000, frames=128;
    Core core;auto settings=NativeSession::roomStarter();
    settings.mode=Core::Mode::Voice;settings.spectralManual=true;
    check(core.setSettings(settings)&&core.prepare(rate,1)&&core.beginLearn(),"audition setup");
    std::array<float,frames> a{};std::mt19937 gen(9);
    std::uniform_real_distribution<float> noise(-.003f,.003f);
    auto process=[&](int n){for(int i=0;i<n;++i)a[i]=noise(gen);core.process(a.data(),nullptr,n);};
    for(int i=0;i<3*rate/frames;++i)process(frames);
    check(core.hasProfile()&&core.audition(),"trusted profile starts Noise Only");
    for(int i=0;i<5;++i)process(frames);
    settings.noiseOffsetDb=2.f;
    check(core.setSettings(settings)&&core.auditionActive(),"setting edit does not cut a live audition instantly");
    process(frames);
    check(core.auditionActive(),"ramp spans the block boundary");
    for(int i=0;i<2;++i)process(frames);
    check(!core.auditionActive(),"audition returns to the wet path in the bounded ramp");
}
static void testRoomStarterWithoutLearn(){
    for(auto role:{Core::SourceRole::Unknown,Core::SourceRole::SpeechMic}){
        constexpr int frames=128,rate=48000;
        NativeSession fx(true);
        check(fx.acceptedSettings().manual.enabled&&fx.acceptedSettings().manual.thresholdDb==-50.f,
              "native fresh insert uses room starter settings");
        check(fx.prepare(rate,1,role)&&fx.latency()==256,"room starter keeps existing PDC");
        check(fx.observed().profile&&fx.observed().factoryProfile&&!fx.observed().learning,
              "room starter seeded before any PCM or Learn");
        double outPause=0.,outVoice=0.,inPause=0.,inVoice=0.;
        NativeSession::Snapshot meter;
        std::array<float,frames> block{};
        for(int b=0;b<640;++b){
            const double level=b<350?.0009:.045;
            for(int i=0;i<frames;++i)
                block[i]=float(level*std::sin(2.*std::numbers::pi_v<double>*320.*(b*frames+i)/rate));
            const auto dry=block;
            fx.process(block.data(),nullptr,frames);
            while(fx.pollTelemetry(meter))check(meter.profile&&meter.factoryProfile,"starter and learned telemetry are distinct");
            for(int i=0;i<frames;++i){
                check(std::isfinite(block[i]),"room starter produced invalid audio");
                if(b>=250&&b<345){inPause+=double(dry[i])*dry[i];outPause+=double(block[i])*block[i];}
                if(b>=540){inVoice+=double(dry[i])*dry[i];outVoice+=double(block[i])*block[i];}
            }
        }
        const auto pause=10.*std::log10(outPause/inPause), voice=10.*std::log10(outVoice/inVoice);
        check(pause<=-10.&&pause>-22.2&&std::abs(voice)<.25,"room starter reduces pauses without cutting steady voice");
        std::cout<<"ROOM_STARTER,"<<int(role)<<",PAUSE_DB="<<pause<<",VOICE_DB="<<voice<<'\n';
        Core::Settings previous{};
        previous.manual.enabled=false;previous.silenceDb=9.f;
        NativeSession restored(true);
        check(restored.restore(NativeState::encode(previous))&&restored.prepare(rate,1,role),
              "existing Shows can override the new insert profile");
        check(!restored.acceptedSettings().manual.enabled&&restored.acceptedSettings().silenceDb==9.f,
              "restore preserves old expander settings");
    }
}
static void testAutomaticRoomProfile(){
    constexpr int rate=48000,frames=128;
    std::array<float,frames> block{};
    auto simulate=[&](Core::SourceRole role,int scenario){
        NativeSession fx(true);
        if(scenario==3)check(fx.restore(NativeState::encode(NativeSession::roomStarter())),"restore room parameters");
        check(fx.prepare(rate,1,role),"automatic acquisition setup");
        const bool seeded=role==Core::SourceRole::SpeechMic&&scenario!=3;
        check(fx.observed().profile==seeded&&fx.observed().factoryProfile==seeded,
              "only eligible factory inserts are seeded");
        std::mt19937 rng(39);
        std::uniform_real_distribution<float> noise(-.0025f,.0025f);
        NativeSession::Snapshot snapshot;
        bool sawLearning=false;
        for(int i=0;i<rate*5/frames;++i){
            for(auto& value:block)value=scenario==2?0.f:noise(rng)*(scenario==1?30.f:1.f);
            if(scenario==4&&sawLearning){
                check(fx.submit({17,Control::Kind::learn,{}}),"explicit Learn during automatic acquisition");
                fx.consume();
                Control::Completion ack;
                check(fx.poll(ack)&&ack.applied&&ack.state.learning,"explicit Learn takes ownership cleanly");
                return true;
            }
            rtprobe::begin();fx.process(block.data(),nullptr,frames);const auto allocations=rtprobe::end();
            check(rtprobe::empty(allocations),"automatic profile allocates nothing on AUDIO");
            while(fx.pollTelemetry(snapshot))sawLearning|=snapshot.learning;
        }
        if(scenario==0&&role==Core::SourceRole::SpeechMic)
            return sawLearning&&snapshot.profile&&!snapshot.factoryProfile&&snapshot.spectrum.noiseValid&&
                snapshot.learnStatus==NativeSession::LearnStatus::Accepted&&fx.latency()==256;
        return !sawLearning&&snapshot.profile==seeded&&snapshot.factoryProfile==seeded;
    };
    check(simulate(Core::SourceRole::SpeechMic,0),"fresh mic automatically qualifies measured background");
    check(simulate(Core::SourceRole::SpeechMic,1),"loud foreground cannot become the room profile");
    check(simulate(Core::SourceRole::SpeechMic,2),"digital silence cannot become the room profile");
    check(simulate(Core::SourceRole::SpeechMic,3),"restore never reopens automatic profile capture");
    check(simulate(Core::SourceRole::SpeechMic,4),"operator Learn supersedes automatic capture");
    check(simulate(Core::SourceRole::Music,0),"music cannot trigger automatic room profile");
}
static void testFactoryProfilePcmAndPersistence(){
    for(unsigned rate:{44100u,48000u,88200u,96000u}){
        NativeSession factory,unity;
        auto s=NativeSession::roomStarter();
        s.manual.enabled=false; // isolate actual spectral benefit
        const auto bytes=NativeState::encodeFactory(s);
        auto corrupt=bytes;corrupt.back()=1;
        check(!factory.restore(corrupt)&&factory.restore(bytes)&&unity.restore(NativeState::encode(s)),
              "only a valid factory marker opts in; legacy shows are untouched");
        check(factory.prepare(rate,1,Core::SourceRole::SpeechMic)&&unity.prepare(rate,1,Core::SourceRole::SpeechMic)&&
              factory.observed().factoryProfile&&factory.savesFactoryProfile()&&!unity.observed().profile&&
              factory.latency()==unity.latency(),"factory is available after state reopen with unchanged PDC");
        check(factory.observed().spectrum.noiseValid&&!factory.observed().sidechainReference,
              "factory PSD does not claim measured expander reference");
        for(auto role:{Core::SourceRole::Music,Core::SourceRole::Mixed}){
            NativeSession protectedProgram;
            check(protectedProgram.restore(bytes)&&protectedProgram.prepare(rate,2,role)&&
                  !protectedProgram.observed().profile,"no implicit factory profile on music/mixed");
        }
        std::array<float,128> a{},b{};
        double db[2]{};
        for(int pass=0;pass<2;++pass){
            double in=0,out=0;
            for(unsigned pos=0;pos<rate/2;pos+=a.size()){
                for(unsigned i=0;i<a.size();++i){
                    const double t=double(pos+i)/rate;
                    a[i]=b[i]=float(.0012*std::sin(t*2.*std::numbers::pi*235.)+
                        (pass?.04*std::sin(t*2.*std::numbers::pi*605.):0.));
                }
                rtprobe::begin();factory.process(a.data(),nullptr,int(a.size()));const auto alloc=rtprobe::end();
                unity.process(b.data(),nullptr,int(b.size()));
                check(rtprobe::empty(alloc),"factory render allocation-free");
                for(unsigned i=0;pos>=rate/4&&i<a.size();++i){in+=double(b[i])*b[i];out+=double(a[i])*a[i];}
            }
            db[pass]=10.*std::log10(out/in);
        }
        std::cout<<"FACTORY,"<<rate<<",NOISE_DB="<<db[0]<<",VOICE_DB="<<db[1]<<'\n';
        check(db[0]<-1.&&db[0]>=-4.1&&std::abs(db[1])<.25,"bounded reduction and strong foreground protection");
        check(factory.submit({101,Control::Kind::clearProfile,{}}),"clear factory request");factory.consume();
        Control::Completion ack;
        check(factory.poll(ack)&&ack.applied&&!ack.state.profile&&!factory.savesFactoryProfile(),
              "clear stops filtering and does not reseed on reopening");
    }
}
int main(){
    testThresholdDirection();
    testSpectralEditsKeepExpanderTimeline();
    testAuditionReturnsOverFiveMilliseconds();
    testRoomStarterWithoutLearn();
    testAutomaticRoomProfile();
    testFactoryProfilePcmAndPersistence();
    Core::Settings s;s.mode=Core::Mode::Voice;s.cleanDb=18;s.silenceDb=0;s.musicProtect=.75f;
    const auto bytes=NativeState::encode(s);
    Core::Settings decoded;check(NativeState::decode(bytes,decoded)&&decoded.cleanDb==18,"state codec");
    for(std::size_t n=0;n<bytes.size();++n)check(!NativeState::decode({bytes.data(),n},decoded),"truncation");
    for(auto [index,value]:std::array<std::pair<int,std::uint32_t>,5>{{{0,0},{4,5},{8,4},{12,0x7fc00000u},{24,2}}}){
        auto corrupt=bytes;NativeState::put(corrupt,std::size_t(index),value);
        check(!NativeState::decode(corrupt,decoded)&&decoded.cleanDb==18,"transactional reject");
    }
    auto legacy=bytes;NativeState::put(legacy,4,1);
    check(NativeState::decode({legacy.data(),NativeState::legacySize},decoded)&&!decoded.manual.enabled&&decoded.cleanDb==18,"v1 migration");
    auto v2=bytes;NativeState::put(v2,4,2);check(NativeState::decode({v2.data(),NativeState::v2Size},decoded)&&decoded.spectralEnabled&&decoded.artifactControl==.5f,"v2 migration");
    auto v3=bytes;NativeState::put(v3,4,3);check(NativeState::decode({v3.data(),NativeState::v3Size},decoded)&&!decoded.manual.smartVoice&&decoded.manual.smartMarginDb==9,"v3 migration");
    auto pro=s;pro.manual.enabled=true;pro.manual.gate=true;pro.manual.smartVoice=true;pro.manual.smartMarginDb=7;pro.manual.smartMaxLiftDb=18;pro.manual.rangeDb=96;pro.spectralManual=true;pro.noiseOffsetDb=7;pro.cleanDb=40;
    check(NativeState::decode(NativeState::encode(pro),decoded)&&decoded.manual.enabled&&decoded.manual.gate&&decoded.manual.rangeDb==96&&decoded.manual.smartVoice&&decoded.manual.smartMarginDb==7&&decoded.manual.smartMaxLiftDb==18&&decoded.cleanDb==40&&decoded.noiseOffsetDb==7,"v2 manual persistence");
    for(unsigned rate:{44100u,48000u,88200u,96000u})for(int channels:{1,2}){
        NativeSession native;check(native.restore(bytes),"cold restore");
        check(native.prepare(rate,channels),"prepare");
        check(native.latency()==(rate>48000?512:256),"PDC");
        check(native.acceptedSettings().cleanDb==18,"cold accepted");
        native.seal();check(!native.restore(bytes)&&!native.prepare(rate,channels),"sealed lifetime");
        std::array<float,128> l{},r{};rtprobe::Counts alloc{};
        Control::Completion ack;NativeSession::Snapshot meter,last;
        auto process=[&]{rtprobe::begin();native.process(l.data(),channels==2?r.data():nullptr,128);alloc+=rtprobe::end();while(native.pollTelemetry(meter))last=meter;};
        s.cleanDb=14;
        check(native.submit({1,Control::Kind::settings,s})&&!native.quiescent(),"queue");
        check(!native.submit({2,Control::Kind::learn,{}})&&!native.poll(ack),"single pending");
        check(native.acceptedSettings().cleanDb==18,"not optimistic");
        process();check(native.poll(ack)&&ack.applied&&ack.id==1&&native.quiescent(),"applied ACK");
        check(native.acceptedSettings().cleanDb==14,"accepted settings");
        check(native.submit({2,Control::Kind::learn,{}}),"learn request");
        process();check(native.poll(ack)&&ack.applied&&ack.state.learning,"learn started");
        native.onBypass(true,true);native.consume();process();
        check(native.submit({3,Control::Kind::learn,{}}),"bypass request");
        native.onBypass(true,true);native.consume();process();
        check(native.poll(ack)&&!ack.applied&&!ack.state.learning,"rack reject ACK");
        for(unsigned pos=0;pos<rate/10;pos+=128){native.onBypass(true,true);native.consume();process();}
        check(last.rackBypassed&&last.learnStatus==NativeSession::LearnStatus::Cancelled,"rack cancel telemetry");
        check(native.acceptedSettings().enabled,"rack bypass does not alter durable power");
        native.onBypass(false,false);
        check(native.submit({4,Control::Kind::learn,{}}),"resume learn");
        std::mt19937 gen(9);std::uniform_real_distribution<float> noise(-.003f,.003f);
        bool sawCandidate=false;
        for(unsigned pos=0;pos<3*rate;pos+=128){
            // Field regression: quiet microphone, initial mute, intermittent
            // large bursts. The old >32x abort / 15% discard cap rejected it.
            for(int i=0;i<128;++i){
                const double t=double(pos+unsigned(i))/rate;
                const float scale=t<.08?0.f:t<1.9&&int(t*10)%4==2?50.f:1.f;
                l[i]=noise(gen)*scale;r[i]=noise(gen)*scale;
            }
            process();while(native.pollTelemetry(meter))last=meter;
            if(!pos)check(native.poll(ack)&&ack.applied,"resume ACK");
            if(last.spectrum.candidate&&last.spectrum.noiseValid){sawCandidate=true;check(last.learning&&last.spectrum.progress>0&&last.spectrum.progress<=1,"checkpoint progress");}
        }
        check(last.profile&&!last.learning&&last.learnStatus==NativeSession::LearnStatus::Accepted,"learn qualified");
        check(sawCandidate,"capture preview observed");
        const auto trusted=last.spectrum;
        check(trusted.inputValid&&trusted.noiseValid&&!trusted.candidate&&trusted.bins==native.latency()/2+1,"trusted spectrum");
        check(std::abs(trusted.binHz-float(rate)/native.latency())<.01f,"frequency mapping");
        float sum=0.f;for(int k=0;k<trusted.bins;++k){check(std::isfinite(trusted.noise[k])&&trusted.noise[k]>=0.f,"finite noise PSD");sum+=trusted.noise[k];}
        check(sum>1.e-6f&&sum<5.e-6f,"window-normalized noise power excludes bursts");
        check(last.sidechainReference&&last.sidechainNoisePeak<.02f,"sidechain capture excludes large bursts");
        // Rejected relearn must remain distinguishable from the trusted profile.
        check(native.submit({5,Control::Kind::learn,{}}),"relearn");
        for(unsigned pos=0;pos<3*rate;pos+=128){
            l.fill(0);r.fill(0);process();while(native.pollTelemetry(meter))last=meter;
            if(!pos)check(native.poll(ack)&&ack.applied,"relearn ACK");
        }
        check(last.profile&&!last.learning&&last.learnStatus==NativeSession::LearnStatus::Rejected,"relearn rejection retains profile");
        check(last.spectrum.noiseValid&&!last.spectrum.candidate&&last.spectrum.noise==trusted.noise,"rejected candidate cannot replace trusted spectrum");
        check(last.sidechainReference&&last.sidechainNoisePeak>0&&last.sidechainThreshold>0,"sidechain reference readback");
        auto manual=s;manual.spectralManual=true;manual.manual.enabled=true;manual.manual.smartVoice=true;
        check(native.submit({6,Control::Kind::settings,manual}),"manual setting queue");process();check(native.poll(ack)&&ack.applied&&ack.state.sidechainReference&&ack.state.settings.manual.smartVoice,"manual ACK");
        check(native.submit({7,Control::Kind::audition,{}}),"audition queue");process();check(native.poll(ack)&&ack.applied&&ack.state.audition,"audition ACK");
        // Save while the source actually has a learned profile and active
        // audition. Neither transient may be inherited by a fresh instance.
        const auto activeState=NativeState::encode(native.acceptedSettings());
        NativeSession cold;check(cold.restore(activeState)&&cold.prepare(rate,channels),"cold active-state restore");
        check(NativeState::encode(cold.acceptedSettings())==activeState,"all durable fields roundtrip");
        check(!cold.observed().profile&&!cold.observed().sidechainReference&&!cold.observed().audition&&!cold.observed().learning,"no transient profile or audition persistence");
        native.onBypass(true,true);process();
        check(native.submit({8,Control::Kind::audition,{}}),"bypassed audition queue");process();check(native.poll(ack)&&!ack.applied&&!ack.state.audition,"bypass cancels and rejects audition");
        native.onBypass(false,false);
        check(native.submit({9,Control::Kind::clearProfile,{}}),"reset queue");process();check(native.poll(ack)&&ack.applied&&!ack.state.profile&&!ack.state.sidechainReference,"reset ACK");
        check(native.submit({10,Control::Kind::audition,{}}),"empty audition queue");process();check(native.poll(ack)&&!ack.applied,"no profile rejects audition");
        check(rtprobe::empty(alloc),"native callback allocation");
        const auto saved=NativeState::encode(native.acceptedSettings());
        native.release();check(!native.ready()&&!native.prepare(rate,channels),"published retirement");
        NativeSession fresh;check(fresh.restore(saved)&&fresh.prepare(rate,channels),"fresh epoch");
        check(!fresh.observed().profile&&fresh.observed().learnStatus==NativeSession::LearnStatus::Idle,"epoch invalidates PSD");
        check(!fresh.observed().spectrum.noiseValid&&!fresh.observed().spectrum.inputValid,"fresh epoch clears graph");
        std::cout<<"NATIVE_SESSION,"<<rate<<','<<channels<<",PDC="<<fresh.latency()<<",ACK/state/bypass/Learn/epoch PASS\n";
    }
    // Known-bin stereo tone: a drained versus a saturated telemetry queue.
    for(unsigned rate:{44100u,48000u,88200u,96000u}){
        NativeSession polled,blocked;
        for(auto* f:{&polled,&blocked}){
            check(f->prepare(rate,2),"tone prepare");
            check(f->submit({1,Control::Kind::learn,{}}),"tone learn");
        }
        const int n=polled.latency(),bin=8;
        std::array<float,128> l{},r{},otherL{},otherR{};
        NativeSession::Snapshot last,meter;
        Control::Completion a,b;rtprobe::Counts allocations{};
        for(unsigned pos=0;pos<3*rate;pos+=128){
            for(int i=0;i<128;++i){
                l[i]=.03f*float(std::sin(2.*std::numbers::pi_v<double>*bin*double(pos+i)/n));
                r[i]=-l[i];
            }
            otherL=l;otherR=r;
            rtprobe::begin();polled.process(l.data(),r.data(),128);blocked.process(otherL.data(),otherR.data(),128);allocations+=rtprobe::end();
            check(l==otherL&&r==otherR,"spectral polling exact PCM parity");
            if(!pos)check(polled.poll(a)&&blocked.poll(b)&&a.applied&&b.applied,"tone ACK");
            while(polled.pollTelemetry(meter))last=meter;
        }
        check(last.profile&&last.spectrum.noiseValid&&!last.spectrum.candidate,"tone profile accepted");
        const auto& x=last.spectrum.noise;
        check(std::max_element(x.begin(),x.begin()+last.spectrum.bins)-x.begin()==bin,"known FFT bin peak");
        float sum=0;for(int k=0;k<last.spectrum.bins;++k)sum+=x[k];
        check(std::abs(sum-.00045f)<.000015f,"known tone mean-square normalization");
        check(rtprobe::empty(allocations),"spectrum parity callback allocations");
        std::cout<<"SPECTRUM_NATIVE,"<<rate<<",bin="<<bin<<",power="<<sum<<",PCM_exact=PASS,observed_alloc_free=0\n";
    }
    NativeSession invalid;check(!invalid.prepare(32000,2)&&!invalid.prepare(48000,3),"unsupported layout/rate");
}
