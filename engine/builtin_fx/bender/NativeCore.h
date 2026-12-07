// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Model.h"
namespace arsonmix::bender {
// Single native audio owner. No additional audio FIFO or worker. Stereo
// vocal inserts intentionally synthesize one coherent mid voice; original
// side is retained only in the explicit dry/neutral portion of the mix.
class NativeCore final {
    static constexpr unsigned quantum=32;
    Core core_;
    Settings appliedSettings_{};
    Parameters effective_{};
    std::uint64_t seen_=0;
    std::atomic<std::uint64_t> applied_{0};
    std::atomic<bool> meterEnabled_{false};
    std::atomic<std::uint32_t> hz_{0};
    std::array<std::atomic<std::uint32_t>,4> meters_{};
    std::array<std::atomic<std::uint32_t>,2> phaseMeters_{};
    std::atomic<std::uint32_t> telemetryRevision_{0};
    std::array<float,2> phase_{},inc_{},motionValue_{},motionAlpha_{};
    std::array<float,4> source_{};
    float envelope_=0,pt_=0,attack_=0,release_=0,ptAlpha_=0,rate_=0;
    unsigned tick_=0,telemetryTick_=0,telemetryInterval_=1600;
    bool ready_=false;
    static float safe(float x)noexcept{return std::isfinite(x)?std::clamp(x,-8.f,8.f):0.f;}
    static float alpha(float rate,float seconds)noexcept{return -std::expm1(-1.f/(rate*seconds));}
    static bool sameVoice(const Parameters& a,const Parameters& b)noexcept{return a.pitch==b.pitch&&a.formant==b.formant&&a.mix==b.mix&&a.flatten==b.flatten&&a.flattenNote==b.flattenNote;}
    void configure() noexcept {
        const auto& s=appliedSettings_;
        for(unsigned i=0;i<2;++i){const auto& m=s.motion[i];inc_[i]=(m.sync?s.tempo/(60.f*m.beats):m.rate)*quantum/rate_;motionAlpha_[i]=m.smooth==0?1.f:alpha(rate_/quantum,.001f+.15f*m.smooth);}
        attack_=alpha(rate_,s.attackMs*.001f);release_=alpha(rate_,s.releaseMs*.001f);ptAlpha_=alpha(rate_/quantum,.001f+.15f*s.ptSmooth);
    }
    void updateMotion()noexcept {
        const auto& s=appliedSettings_;
        for(unsigned i=0;i<2;++i){const auto& m=s.motion[i];const float target=m.enabled?motionWave(m,phase_[i]):0.f;motionValue_[i]+=(target-motionValue_[i])*motionAlpha_[i];source_[i]=m.enabled?motionValue_[i]:0.f;phase_[i]+=inc_[i];phase_[i]-=std::floor(phase_[i]);}
        source_[2]=s.amEnabled?std::clamp(envelope_*s.amLevel,0.f,2.f):0.f;
        const float hz=s.ptEnabled?core_.detectedHz():0.f;const float pt=hz>0?std::clamp(std::log2(hz/440.f)-s.ptReference,-1.f,1.f):0.f;
        pt_+=(pt-pt_)*ptAlpha_;source_[3]=s.ptEnabled?pt_*s.ptLevel:0.f;
        auto p=s.voice;
        for(unsigned i=0;i<4;++i){p.pitch+=source_[i]*s.routes[i][0];p.formant+=source_[i]*s.routes[i][1];p.mix+=source_[i]*s.routes[i][2];}
        p.pitch=std::clamp(p.pitch,-12.f,12.f);p.formant=std::clamp(p.formant,-12.f,12.f);p.mix=std::clamp(p.mix,0.f,1.f);
        if(!sameVoice(p,effective_)){(void)core_.setParameters(p);effective_=p;}
    }
public:
    ControlPort port;
    bool prepare(double rate,int frames)noexcept {
        ready_=false;seen_=0;applied_.store(0);
        if(frames<1||!core_.prepare(rate))return false;
        rate_=float(rate);phase_={};motionValue_={};source_={};envelope_=pt_=0;tick_=telemetryTick_=0;telemetryInterval_=std::max(1u,unsigned(rate/30));hz_.store(0);for(auto& m:meters_)m.store(0);for(auto& p:phaseMeters_)p.store(0,std::memory_order_relaxed);
        effective_=Parameters{};ready_=true;consume();return quiescent();
    }
    void release()noexcept{ready_=false;applied_.store(0);}
    bool ready()const noexcept{return ready_;}
    int latency()const noexcept{return ready_?core_.latencySamples():0;}
    std::uint64_t appliedRevision()const noexcept{return applied_.load();}
    bool quiescent()const noexcept{return ready_&&appliedRevision()==port.revision();}
    void enableTelemetry(bool enable)noexcept{meterEnabled_.store(enable,std::memory_order_relaxed);}
    float detectedHz()const noexcept{return number(hz_.load(std::memory_order_relaxed));}
    float sourceValue(unsigned i)const noexcept{return i<4?number(meters_[i].load(std::memory_order_relaxed)):0.f;}
    float motionPhase(unsigned i)const noexcept{return i<2?number(phaseMeters_[i].load(std::memory_order_relaxed)):0.f;}
    std::uint32_t telemetryRevision()const noexcept{return telemetryRevision_.load(std::memory_order_acquire);}
    void consume()noexcept {
        if(!ready_)return;
        Settings next;auto revision=seen_;
        if(port.take(next,revision)){appliedSettings_=next;configure();
            (void)core_.setParameters(next.voice);effective_=next.voice;
            seen_=revision;applied_.store(revision);
        }
    }
    bool render(float* l,float* r,int n)noexcept {
        // Host prepare block size is a hint, not a processing limit.
        // This core owns only fixed sample-wise state, no block-sized scratch.
        if(!ready_||!l||n<1||r==l)return false;
        consume();const bool telemetry=meterEnabled_.load(std::memory_order_relaxed);
        for(int i=0;i<n;++i){
            const float a=safe(l[i]),b=r?safe(r[i]):a;float mid=.5f*(a+b);
            if(appliedSettings_.amEnabled){const float x=std::abs(mid);envelope_+=(x-envelope_)*(x>envelope_?attack_:release_);}
            if(tick_==0){updateMotion();tick_=quantum;}
            --tick_;
            core_.process(&mid,1);const float wet=core_.wetAmount();
            if(r){if(wet==0.f){l[i]=a;r[i]=b;}else{const float side=.5f*(a-b)*(1-wet);l[i]=safe(mid+side);r[i]=safe(mid-side);}}else l[i]=mid;
            if(telemetry&&++telemetryTick_>=telemetryInterval_){telemetryTick_=0;hz_.store(bits(core_.detectedHz()),std::memory_order_relaxed);for(unsigned j=0;j<4;++j)meters_[j].store(bits(source_[j]),std::memory_order_relaxed);for(unsigned j=0;j<2;++j)phaseMeters_[j].store(bits(phase_[j]-inc_[j]),std::memory_order_relaxed);telemetryRevision_.fetch_add(1,std::memory_order_release);}
        }return true;
    }
    std::size_t storageBytes()const noexcept{return sizeof(*this);}
};
} // namespace arsonmix::bender
