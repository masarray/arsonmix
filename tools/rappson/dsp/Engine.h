// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PitchTracker.h"
#include "EnginePort.h"
#include "MotionClock.h"
#include "CreativeFx.h"
#include "../../../engine/builtin_fx/HarmonyPitchSynchronous.h"
#include "../../../engine/builtin_fx/HarmonyLeadTune.h"
#include <limits>

namespace rappson::dsp {
class Engine final {
public:
    struct Telemetry {float inputHz=0,confidence=0,correctionCents=0,inputPeak=0,outputPeak=0;
        int targetNote=-1,learnedPitchClass=-1;unsigned motionStep=0;bool voiced=false,limited=false;};
    enum class LatencyMode {live20,balanced32,creative48};
    bool prepare(double rate,LatencyMode mode=LatencyMode::balanced32){
        if(!std::isfinite(rate)||rate<32000||rate>192000)return false;
        rate_=rate;
        const double ms=mode==LatencyMode::live20?20.:mode==LatencyMode::creative48?48.:32.;
        latency_=static_cast<unsigned>(std::lround(rate*ms*.001));
        tracker_.prepare(rate);motion_.prepare(rate);fx_.prepare(rate);
        for(auto& seam:seams_)seam.prepare(rate);
        controlPeriod_=std::max(1u,static_cast<unsigned>(std::lround(rate*.001)));
        alpha_=coefficient(rate,5);topologyStep_=1.f/static_cast<float>(rate*.004);
        reset();return true;
    }
    // Non-RT prepare/reset only. Audio-owner process and MIDI trigger are single-thread.
    void reset() noexcept {
        mid_={};side_={};shifter_.reset();tracker_.reset();motion_.reset();fx_.reset();
        for(auto& s:seams_)s.reset();
        time_=0;revision_=0;controlCount_=0;period_=0;correction_=0;noteAge_=0;targetNote_=-1;wasVoiced_=false;
        telemetry_={};histogram_={};learning_=false;pendingMidi_=false;
        params_=PreviewPort().capture();configure(params_,true);prepared_=latency_>0;
    }
    unsigned latencySamples() const noexcept {return latency_;}
    const Telemetry& telemetry() const noexcept {return telemetry_;} // audio owner/offline only
    void triggerMidi() noexcept {pendingMidi_=true;}
    void process(float* left,float* right,int frames,const ParameterMailbox& mailbox,double bpm=120.) noexcept {
        if(!prepared_||!left||frames<=0)return;
        Snapshot next{};
        if(mailbox.read(next,revision_))configure(next,false);
        processPrepared(left,right,frames,bpm);
    }
    // For offline or future host adapter; caller provides a coherent validated
    // snapshot. Configure does not allocate and topology changes fade through dry.
    void setParameters(const Snapshot& s) noexcept {if(validSnapshot(s))configure(s,false);}
    void processPrepared(float* left,float* right,int frames,double bpm=120.) noexcept {
        if(!prepared_||!left||frames<=0)return;
        bpm=std::isfinite(bpm)?std::clamp(bpm,30.,300.):120.;
        const bool stereo=right&&right!=left;
        for(int i=0;i<frames;++i){
            const float l=finiteSample(left[i]),r=stereo?finiteSample(right[i]):l;
            const auto result=sample(l,r,bpm);
            left[i]=result.l;if(stereo)right[i]=result.r;
        }
    }
private:
    static constexpr std::size_t capacity=32768,mask=capacity-1;
    using Shifter=armix::harmony::PitchSynchronousVoice<capacity,3>;
    float get(Param p)const noexcept{return params_[index(p)];}
    bool enabled(Param p)const noexcept{return get(p)>.5f;}
    float x(unsigned i)const noexcept{return get(offset(Param::fxX0,i));}
    float y(unsigned i)const noexcept{return get(offset(Param::fxY0,i));}
    void configure(const Snapshot& s,bool initial) noexcept {
        params_=s;noteMask_=0;
        for(unsigned i=0;i<12;++i)if(enabled(offset(Param::note0,i)))noteMask_|=1u<<i;
        pendingTopology_=static_cast<unsigned>(get(Param::fxOrder));
        if(initial){topology_=pendingTopology_;topologyFade_=1.f;}
        const bool fxOn=enabled(Param::fxOn),solo=enabled(Param::solo);
        const auto selected=static_cast<unsigned>(get(Param::fxSelected));
        for(unsigned i=0;i<7;++i){
            const float target=fxOn&&enabled(offset(Param::fx0,i))&&(!solo||selected==i)?1.f:0.f;
            if(initial)fxMix_[i].init(target,alpha_);else fxMix_[i].target=target;
        }
        for(unsigned i=0;i<4;++i){
            const float target=get(offset(Param::mix0,i))*.01f;
            if(initial)slotMix_[i].init(target,alpha_);else slotMix_[i].target=target;
        }
        const float mix=enabled(Param::bypass)?0.f:get(Param::mix)*.01f;
        const float gain=enabled(Param::bypass)?1.f:std::pow(10.f,get(Param::output)*.05f);
        if(initial){wet_.init(mix,alpha_);gain_.init(gain,alpha_);motionAmount_.init(0.f,alpha_);}
        else {wet_.target=mix;gain_.target=gain;}
        fx_.configure(y(1),y(3),y(4));
        if(enabled(Param::learn)&&!learning_)histogram_={};
        learning_=enabled(Param::learn);
    }
    void observe() noexcept {
        const auto at=static_cast<double>(time_)-latency_;
        const auto o=tracker_.at(at);
        const bool voiced=o.hz>0&&o.confidence>=.84f;
        telemetry_.voiced=voiced;telemetry_.inputHz=voiced?o.hz:0;telemetry_.confidence=o.confidence;
        if(!voiced){targetNote_=-1;noteAge_=0;correction_=0;wasVoiced_=false;telemetry_.targetNote=-1;telemetry_.correctionCents=0;return;}
        period_=static_cast<float>(rate_)/o.hz;
        const float midi=69.f+12.f*std::log2(o.hz/440.f);
        int target=nearestNote(midi,noteMask_);
        // Hysteresis around note boundaries: avoid alternating two targets.
        if(targetNote_>=0&&(noteMask_&(1u<<static_cast<unsigned>((targetNote_%12+12)%12)))&&
           std::abs(midi-targetNote_)<=std::abs(midi-target)+.12f)target=targetNote_;
        if(target!=targetNote_||!wasVoiced_)noteAge_=0;else noteAge_=std::min(noteAge_+controlPeriod_,static_cast<unsigned>(rate_*2.));
        targetNote_=target;wasVoiced_=true;
        const float age=static_cast<float>(noteAge_/rate_);
        const float sustain=std::clamp((age-.08f)*5.f,0.f,1.f)*get(Param::humanize)*.01f;
        const float desired=enabled(Param::tune)?(static_cast<float>(target)-midi)*(1.f-.82f*sustain):0.f;
        const float tau=get(Param::retune)*.001f+.001f+.12f*sustain;
        const float a=1.f-std::exp(-static_cast<float>(controlPeriod_/rate_)/tau);
        correction_+=a*(desired-correction_);
        telemetry_.targetNote=target;telemetry_.correctionCents=100.f*correction_;
        if(learning_){
            const auto pc=static_cast<unsigned>((static_cast<int>(std::lround(midi))%12+12)%12);
            histogram_[pc]+=o.confidence;
            telemetry_.learnedPitchClass=static_cast<int>(std::max_element(histogram_.begin(),histogram_.end())-histogram_.begin());
        }
    }
    float renderVoice(int voice,float dry,float semitones,float resonance,float mix) noexcept {
        auto& seam=seams_[static_cast<std::size_t>(voice)];
        bool ready=false;float tuned=dry,coverage=0;
        if(telemetry_.voiced&&period_>=8.f&&mix>.0001f&&(std::abs(semitones)>.002f||std::abs(resonance-1.f)>.002f||voice==2)){
            float ratio=std::exp2(std::clamp(semitones,-12.f,12.f)/12.f);
            if(std::abs(semitones)>12.f)telemetry_.limited=true;
            // Never admit a grain whose full lookback does not fit the
            // selected fixed latency. Lower notes may need the creative mode.
            const float delay=static_cast<float>(latency_)+(voice==2?static_cast<float>(rate_*.006):0.f);
            if(!Shifter::completeEpochWindow(period_,ratio,delay)){
                const float available=delay-.46f*period_-3.f;
                if(available>=period_){ratio=std::max(ratio,period_/available);telemetry_.limited=true;}
            }
            if(Shifter::completeEpochWindow(period_,ratio,delay)){
                const auto result=shifter_.process(voice,time_,static_cast<std::size_t>(time_)&mask,mid_,period_,ratio,delay,
                    resonance,true,true,true,true,true,true,true,nullptr,false,true,true);
                ready=result.ready;tuned=result.sample;coverage=result.coverage;
            }else telemetry_.limited=true;
        }
        // Preserve advancing dry PCM; never hold or repeat an old voiced sample.
        float a=dry,b=dry;seam.process(a,b,tuned,tuned,ready,mix*coverage);
        return a;
    }
    Stereo sample(float l,float r,double bpm) noexcept {
        const auto wi=static_cast<std::size_t>(time_)&mask;
        const float input=.5f*(l+r);
        mid_[wi]=input;side_[wi]=.5f*(l-r);
        tracker_.push(input,time_,static_cast<unsigned>(get(Param::input)));
        if(controlCount_==0){observe();controlCount_=controlPeriod_;}
        --controlCount_;
        const bool voiced=telemetry_.voiced;
        motion_.update(enabled(Param::play),static_cast<unsigned>(get(Param::trigger)),voiced,pendingMidi_);
        pendingMidi_=false;
        const auto pos=motion_.tick(enabled(Param::sync)?bpm:120.,static_cast<unsigned>(get(Param::rate)),get(Param::gate)*.01f,enabled(Param::motionLoop));
        telemetry_.motionStep=pos.step;telemetry_.limited=false;
        const auto di=(wi+capacity-latency_)&mask;
        const float dryMid=time_>=latency_?mid_[di]:0.f,drySide=time_>=latency_?side_[di]:0.f;
        const Stereo dry{dryMid+drySide,dryMid-drySide};
        std::array<float,7> f{};for(unsigned n=0;n<7;++n)f[n]=fxMix_[n].tick();
        const float creativePitch=x(0)*f[0];
        const float base=correction_+creativePitch;
        // PSOLA's unity within-grain read preserves local spectral structure.
        // Explicit throat is a bounded resonance coloration, not a full tract model.
        const float resonance=std::clamp(1.f+f[0]*(y(0)-100.f)*.0016f+
            (enabled(Param::formant)?0.f:base*.0066667f),.92f,1.08f);
        const float lead=renderVoice(0,dryMid,base,resonance,1.f);
        float motionPitch=0;
        if(pos.active&&voiced){
            motionPitch=get(offset(Param::step0,pos.step));
            if(enabled(Param::scaleLock)&&targetNote_>=0)
                motionPitch=static_cast<float>(nearestNote(static_cast<float>(targetNote_)+motionPitch,noteMask_)-targetNote_);
        }
        motionAmount_.target=pos.active&&voiced?get(Param::motionMix)*.01f:0.f;
        const float m=motionAmount_.tick();
        const float moving=renderVoice(1,dryMid,base+motionPitch,resonance,m>0.f?1.f:0.f);
        const float main=blend(lead,moving,m);
        // Doubled voice shares source timeline, with separate epoch state and
        // arrival delay. Width pans only the backing; lead remains centered.
        const float duet=renderVoice(2,dryMid,base+x(2)*.01f,resonance,f[2]>.0001f?1.f:0.f);
        const float backing=f[2]*.24f;
        const float width=y(2)*.01f;
        Stereo wet{main+drySide+backing*duet*(1.f+.35f*width),main-drySide+backing*duet*(1.f-.35f*width)};
        wet=fx_.breath(wet,f[1]*x(1)*.01f);
        if(topology_!=pendingTopology_){
            topologyFade_=std::max(0.f,topologyFade_-topologyStep_);
            if(topologyFade_<=0.f)topology_=pendingTopology_;
        }else topologyFade_=std::min(1.f,topologyFade_+topologyStep_);
        const auto beforeRack=wet;
        const auto order=decodeOrder(topology_);
        std::array<float,4> mixes{};
        for(unsigned n=0;n<4;++n)mixes[n]=slotMix_[n].tick()*f[n+3]*(fxPresent(topology_,n)?1.f:0.f);
        for(auto n:order){
            switch(n){
                case 0:wet=fx_.tube(wet,x(3)*.01f,mixes[n]);break;
                case 1:wet=fx_.compress(wet,x(4)*.01f,mixes[n]);break;
                case 2:wet=fx_.echo(wet,x(5),y(5)*.01f,mixes[n]);break;
                case 3:wet=fx_.mutate(wet,x(6),y(6)*.01f,mixes[n]);break;
                default:break;
            }
        }
        wet=blend(beforeRack,wet,topologyFade_);
        auto out=blend(dry,wet,wet_.tick());
        const float gain=gain_.tick();
        out={finiteSample(out.l*gain),finiteSample(out.r*gain)};
        telemetry_.inputPeak=std::max(std::max(std::abs(l),std::abs(r)),telemetry_.inputPeak*.9995f);
        telemetry_.outputPeak=std::max(std::max(std::abs(out.l),std::abs(out.r)),telemetry_.outputPeak*.9995f);
        ++time_;return out;
    }
    double rate_=48000;unsigned latency_=0,controlPeriod_=48,controlCount_=0;
    std::uint64_t time_=0,revision_=0;bool prepared_=false,wasVoiced_=false,learning_=false,pendingMidi_=false;
    unsigned noteAge_=0,noteMask_=0xfff,topology_=0,pendingTopology_=0;
    int targetNote_=-1;float alpha_=0,topologyStep_=0,topologyFade_=1,period_=0,correction_=0;
    Snapshot params_{};Telemetry telemetry_{};
    std::array<float,12> histogram_{};
    std::array<float,capacity> mid_{},side_{};
    PitchTracker tracker_;Shifter shifter_;MotionClock motion_;CreativeFx fx_;
    std::array<armix::harmony::LeadRenderSeam,3> seams_{};
    std::array<Smooth,7> fxMix_{};std::array<Smooth,4> slotMix_{};
    Smooth wet_,gain_,motionAmount_;
};
}
