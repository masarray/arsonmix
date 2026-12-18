// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// LMS M2 native PCM kernel. Not a second callback, mixer, or device manager.
// CONTROL: validate/compile/allocate. AUDIO: bounded process only.
#include "../builtin_fx/ChannelCompressor.h"
#include "CompressorGrTelemetry.h"
#include "LimiterTelemetry.h"
#include <algorithm>
#include <atomic>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace armix::lms {
struct VerifiedOutputPort final {
    std::string identity; // exact verified device-native pin, not DEMO/GUI ordinal
    int callbackOrdinal=-1;
};
struct ParametricBand final {
    double frequencyHz=1000.,q=0.70710678118,gainDb=0.;
    bool enabled=true; // same bypass semantics as LMS Output EQ editor
    bool operator==(const ParametricBand&)const noexcept=default;
};
// CONTROL-origin voltage model. Values are REQUIRED measured/manufacturer data,
// NOT defaults and NOT a browser checkbox. A validated value set is not proof
// of hardware calibration and NEVER grants permission to ARM an ASIO pin.
struct DriverVoltageModel final {
    std::string profileId;            // external driver/manufacturer reference
    double dacFullScaleVrms=0.;     // measured DAC sine RMS at digital 0dBFS
    double amplifierVoltageGain=0.; // measured volts-out / volts-in (linear)
    double continuousDriverVrms=0.; // manufacturer-derived electrical limit
    double driverPeakVolts=0.;      // manufacturer-derived instantaneous limit
    double minimumHighpassHz=0.;   // 0 only when no safety HPF is specified
    double rmsWindowMs=500.;       // thermal-oriented detector time constant
    double releaseMs=150.;         // attenuation release, immediate peak attack
};
struct OutputCompressor final {
    bool enabled=false;
    armix::builtin_fx::CompressorSettings settings{};
    bool operator==(const OutputCompressor& o)const noexcept {
        const auto& a=settings;const auto& b=o.settings;
        return enabled==o.enabled&&a.thresholdDb==b.thresholdDb&&a.ratio==b.ratio&&a.attackMs==b.attackMs&&a.releaseMs==b.releaseMs&&a.kneeDb==b.kneeDb&&a.makeupDb==b.makeupDb&&a.mix==b.mix;
    }
};
struct OutputPatch final {
    std::string outputId,portIdentity;
    int sourceSide=0,section=0;  // section [0,ways); side 0=L/mono, 1=R
    double delayMs=0.,gainDb=0.;
    std::vector<ParametricBand> peq; // max 8 fully prepared peaking bands
    bool mute=true,limiterEnabled=false,polarityInverted=false;
    double ceilingDbfs=-6.;
    // A host-owned, explicit operator acknowledgement, NOT proof of physical protection.
    bool confirmedSpeakerProfile=false;
    std::optional<DriverVoltageModel> voltageModel; // host CONTROL only
    OutputCompressor compressor{};
    bool prepareAdditionalInput=false; // opt-in CONTROL authority for this exact speaker output
};
struct SpeakerSystemRequest final {
    std::uint64_t deviceEpoch=0,graphRevision=0;
    double sampleRate=0.;
    int maxFrames=0,activeOutputChannels=0,ways=2; // 1..16, budget constrained
    bool stereo=true;
    bool digitalOutputOnly=false; // host still owns verified physical output authorization
    std::vector<double> crossoverHz; // ascending, ways-1
    std::vector<VerifiedOutputPort> verifiedPorts;
    std::vector<OutputPatch> outputs;
    std::size_t scratchBudgetBytes=16U*1024U*1024U;
};
enum class SpeakerPlanFault : std::uint8_t {
    none,invalidEpoch,invalidFormat,invalidCrossover,invalidPort,
    duplicatePort,invalidRoute,invalidOutputDsp,unconfirmedSpeaker,
    scratchBudget,preparationFailed,invalidVoltageModel
};
struct SpeakerPrepareResult final {
    SpeakerPlanFault fault=SpeakerPlanFault::none;
    std::size_t scratchBytes=0;
    [[nodiscard]] bool ok() const noexcept {return fault==SpeakerPlanFault::none;}
};

// 2 x 2nd-order Butterworth = LR4, 24 dB/oct, in-phase complementary pair.
struct Biquad final {
    double b0=1.,b1=0.,b2=0.,a1=0.,a2=0.,z1=0.,z2=0.;
    [[nodiscard]] float process(float in) noexcept {
        const double x=static_cast<double>(in),y=b0*x+z1;
        z1=b1*x-a1*y+z2;z2=b2*x-a2*y;
        if(std::abs(z1)<1.e-28)z1=0.;
        if(std::abs(z2)<1.e-28)z2=0.;
        return static_cast<float>(y);
    }
    static Biquad make(double sr,double hz,bool high) noexcept {
        constexpr double q=0.7071067811865475244;
        constexpr double pi=3.14159265358979323846;
        const double w=2.*pi*hz/sr,c=std::cos(w),a=std::sin(w)/(2.*q);
        const double scale=1./(1.+a);
        Biquad b;
        b.b0=((high?(1.+c):(1.-c))*.5)*scale;
        b.b1=(high?-(1.+c):(1.-c))*scale;
        b.b2=b.b0;b.a1=-2.*c*scale;b.a2=(1.-a)*scale;
        return b;
    }
    static Biquad peak(double sr,double hz,double q,double gainDb) noexcept {
        constexpr double pi=3.14159265358979323846;
        const double w=2.*pi*hz/sr,c=std::cos(w),alpha=std::sin(w)/(2.*q);
        const double A=std::pow(10.,gainDb/40.),scale=1./(1.+alpha/A);
        Biquad b;
        b.b0=(1.+alpha*A)*scale;
        b.b1=-2.*c*scale;
        b.b2=(1.-alpha*A)*scale;
        b.a1=b.b1;
        b.a2=(1.-alpha/A)*scale;
        return b;
    }
};

class PreparedSpeakerSystem final {
public:
    struct OutputProtectionReadback final {
        bool voltageModelPrepared=false; // calibration has NOT been proven
        float gainReductionDb=0.f;
        float preLimitRmsDigital=0.f;
        float outputPeakDigital=0.f;
    };
private:
    struct Section final {
        int side=0,way=0;
        std::array<Biquad,2> hp{},lp{};
        bool hasHigh=false,hasLow=false;
    };
    struct Destination final {
        int source=0,physical=0,additionalSection=-1;
        bool additionalTouched=false;
        float gain=1.f,ceiling=1.f,polarity=1.f;
        float gainTarget=1.f,gainStep=0.f;
        int gainRemaining=0;
        bool mute=true,limit=false,voltageMode=false,safetyHpf=false;
        float voltagePeakDigital=1.f,voltageRmsDigital=1.f;
        float attenuation=1.f;
        double rmsPower=0.,rmsCoefficient=0.,releaseCoefficient=0.;
        double delaySamples=0.;
        std::array<Biquad,2> safetyHp{};
        std::vector<Biquad> eq;
        std::optional<armix::builtin_fx::ChannelCompressor> compressor;
        CompressorGrBucket compGr;
        LimiterBucket limiterMeter;
        std::vector<float> ring;
        std::size_t write=0;
        [[nodiscard]] float delay(float sample) noexcept {
            if(delaySamples<=0.)return sample;
            ring[write]=sample;
            double read=static_cast<double>(write)-delaySamples;
            if(read<0.)read+=static_cast<double>(ring.size());
            const auto index=static_cast<std::size_t>(read);
            const auto other=(index+1)%ring.size();
            const float frac=static_cast<float>(read-static_cast<double>(index));
            const float result=ring[index]+(ring[other]-ring[index])*frac;
            if(++write==ring.size())write=0;
            return result;
        }
    };
    std::uint64_t epoch_=0,revision_=0;
    int capacity_=0,physicalCount_=0,ways_=0;
    bool stereo_=false,digitalOutputOnly_=false;
    std::vector<Section> sections_,additionalSections_;
    std::vector<Destination> destinations_;
    std::vector<float> scratch_;
    // Separate lock-free telemetry storage; all writes are AUDIO, CONTROL
    // only samples atomic values. No vectors/heap or locking in process().
    std::unique_ptr<std::atomic<float>[]> lastGrDb_,lastRms_,lastPeak_;
    std::unique_ptr<std::atomic<std::uint64_t>[]> lastCompGr_,lastLimiter_;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    std::size_t usedBytes_=0;
public:
    PreparedSpeakerSystem()=default;
    PreparedSpeakerSystem(const PreparedSpeakerSystem&)=delete;
    PreparedSpeakerSystem& operator=(const PreparedSpeakerSystem&)=delete;
    PreparedSpeakerSystem(PreparedSpeakerSystem&&)=default;
    PreparedSpeakerSystem& operator=(PreparedSpeakerSystem&&)=default;
    [[nodiscard]] std::uint64_t compressorGr(std::size_t index) const noexcept {
        return index<destinations_.size()&&lastCompGr_?lastCompGr_[index].load(std::memory_order_acquire):0;
    }
    [[nodiscard]] std::uint64_t limiterMeter(std::size_t index)const noexcept{return index<destinations_.size()&&lastLimiter_?lastLimiter_[index].load(std::memory_order_acquire):0;}
    [[nodiscard]] std::size_t scratchBytes() const noexcept{return usedBytes_;}
    [[nodiscard]] std::size_t sectionCount() const noexcept{return sections_.size();}
    [[nodiscard]] std::size_t destinationCount() const noexcept{return destinations_.size();}
    [[nodiscard]] std::uint64_t epoch() const noexcept{return epoch_;}
    [[nodiscard]] std::uint64_t revision() const noexcept{return revision_;}
    [[nodiscard]] bool outputProtectionReadback(std::size_t index,
                                    OutputProtectionReadback& out) const noexcept {
        if(index>=destinations_.size()||!lastGrDb_||!lastRms_||!lastPeak_)
            return false;
        out.voltageModelPrepared=destinations_[index].voltageMode;
        out.gainReductionDb=lastGrDb_[index].load(std::memory_order_acquire);
        out.preLimitRmsDigital=lastRms_[index].load(std::memory_order_acquire);
        out.outputPeakDigital=lastPeak_[index].load(std::memory_order_acquire);
        return true;
    }

    // AUDIO only: apply a coherent host trim intent without recreating
    // the crossover, delay ring, PEQ state or limiter history.
    void setDigitalGain(std::size_t index,float linear) noexcept {
        if(!digitalOutputOnly_||index>=destinations_.size()||!std::isfinite(linear))return;
        auto& d=destinations_[index];
        if(d.voltageMode)return;
        linear=std::clamp(linear,.001f,1.9952624f);
        if(linear==d.gainTarget)return;
        d.gainTarget=linear;d.gainRemaining=128;d.gainStep=(linear-d.gain)/128.f;
    }

    // A rejected candidate NEVER changes the prior accepted snapshot.
    static SpeakerPrepareResult prepare(const SpeakerSystemRequest& req,
        std::unique_ptr<PreparedSpeakerSystem>& accepted) {
        SpeakerPrepareResult result;
        try {
        if(!req.deviceEpoch||!req.graphRevision){
            result.fault=SpeakerPlanFault::invalidEpoch;return result;
        }
        if(!(req.sampleRate>=8000.&&req.sampleRate<=384000.)||
           !std::isfinite(req.sampleRate)||req.maxFrames<1||req.maxFrames>8192||
           req.ways<1||req.ways>16||req.activeOutputChannels<1||
           req.activeOutputChannels>256){
            result.fault=SpeakerPlanFault::invalidFormat;return result;
        }
        if(req.crossoverHz.size()!=static_cast<std::size_t>(req.ways-1)){
            result.fault=SpeakerPlanFault::invalidCrossover;return result;
        }
        double prev=15.;
        for(const auto hz:req.crossoverHz){
            if(!std::isfinite(hz)||hz<20.||hz<=prev*1.01||
               hz>=req.sampleRate*.45){
                result.fault=SpeakerPlanFault::invalidCrossover;return result;
            }
            prev=hz;
        }
        std::unordered_set<std::string> names;
        std::unordered_set<int> ordinals;
        if(req.verifiedPorts.empty()||req.verifiedPorts.size()>256){
            result.fault=SpeakerPlanFault::invalidPort;return result;
        }
        for(const auto& p:req.verifiedPorts) {
            if(p.identity.empty()||p.identity.starts_with("DEMO-")||
               p.callbackOrdinal<0||p.callbackOrdinal>=req.activeOutputChannels||
               !names.insert(p.identity).second||
               !ordinals.insert(p.callbackOrdinal).second){
                result.fault=SpeakerPlanFault::invalidPort;return result;
            }
        }
        if(req.outputs.size()>req.verifiedPorts.size()){
            result.fault=SpeakerPlanFault::invalidPort;return result;
        }
        std::unordered_set<std::string> logical;
        std::unordered_set<std::string> physical;
        std::size_t totalRing=0,totalEq=0,additionalSectionCount=0;
        for(const auto& p:req.outputs){
            if(p.outputId.empty()||p.portIdentity.empty()||
               !logical.insert(p.outputId).second||
               !physical.insert(p.portIdentity).second){
                result.fault=SpeakerPlanFault::duplicatePort;return result;
            }
            if((p.sourceSide!=0&&p.sourceSide!=1)||
               (!req.stereo&&p.sourceSide!=0)||
               p.section<0||p.section>=req.ways){
                result.fault=SpeakerPlanFault::invalidRoute;return result;
            }
            if(!std::any_of(req.verifiedPorts.begin(),req.verifiedPorts.end(),
                [&](const auto& x){return x.identity==p.portIdentity;})){
                result.fault=SpeakerPlanFault::invalidPort;return result;
            }
            if(!std::isfinite(p.gainDb)||p.gainDb< -60.||p.gainDb>6.||
               !std::isfinite(p.delayMs)||p.delayMs<0.||p.delayMs>500.||
               !std::isfinite(p.ceilingDbfs)||p.ceilingDbfs< -60.||p.ceilingDbfs>0.){
                result.fault=SpeakerPlanFault::invalidOutputDsp;return result;
            }
            if(p.peq.size()>8||!armix::builtin_fx::ChannelCompressor::validSettings(p.compressor.settings)){
                result.fault=SpeakerPlanFault::invalidOutputDsp;return result;
            }
            for(const auto& band:p.peq)
                if(!std::isfinite(band.frequencyHz)||band.frequencyHz<20.||
                   band.frequencyHz>=req.sampleRate*.45||
                   !std::isfinite(band.q)||band.q<.1||band.q>18.||
                   !std::isfinite(band.gainDb)||band.gainDb< -18.||
                   band.gainDb>18.){
                    result.fault=SpeakerPlanFault::invalidOutputDsp;return result;
                }
            totalEq+=p.peq.size();
            additionalSectionCount+=p.prepareAdditionalInput?1U:0U;
            if(p.voltageModel) {
                const auto& m=*p.voltageModel;
                const auto safe=[](double v,double lo,double hi) noexcept {
                    return std::isfinite(v)&&v>=lo&&v<=hi;
                };
                // A full measured-voltage model is all-or-nothing. A
                // partial/malformed profile cannot be treated as calibrated.
                if(m.profileId.empty()||m.profileId.size()>128||
                   !safe(m.dacFullScaleVrms,.1,50.)||
                   !safe(m.amplifierVoltageGain,1.,1000.)||
                   !safe(m.continuousDriverVrms,.01,10000.)||
                   !safe(m.driverPeakVolts,.01,20000.)||
                   !safe(m.minimumHighpassHz,0.,req.sampleRate*.45)||
                   (m.minimumHighpassHz!=0. && m.minimumHighpassHz<20.)||
                   !safe(m.rmsWindowMs,10.,30000.)||
                   !safe(m.releaseMs,5.,10000.)) {
                    result.fault=SpeakerPlanFault::invalidVoltageModel;return result;
                }
                const double normalization=std::sqrt(2.)*
                    m.dacFullScaleVrms*m.amplifierVoltageGain;
                const double peak=m.driverPeakVolts/normalization;
                const double rms=m.continuousDriverVrms/normalization;
                if(!safe(peak,1.e-7,1.)||!safe(rms,1.e-7,1.)||
                   m.driverPeakVolts<m.continuousDriverVrms) {
                    result.fault=SpeakerPlanFault::invalidVoltageModel;return result;
                }
            }
            if(!p.mute&&(!req.digitalOutputOnly||p.voltageModel.has_value())&&
               (!p.confirmedSpeakerProfile||!p.limiterEnabled)){
                result.fault=SpeakerPlanFault::unconfirmedSpeaker;return result;
            }
            const double samples=std::ceil(p.delayMs*req.sampleRate/1000.);
            if(samples>=static_cast<double>(
                std::numeric_limits<std::size_t>::max()/sizeof(float)-4)){
                result.fault=SpeakerPlanFault::scratchBudget;return result;
            }
            totalRing+=static_cast<std::size_t>(samples)+3;
        }
        const auto sections=static_cast<std::size_t>(req.ways)*(req.stereo?2U:1U);
        const auto maxFloats=req.scratchBudgetBytes/sizeof(float);
        const auto totalSamples=sections*static_cast<std::size_t>(req.maxFrames);
        const auto floatBytes=(totalRing+totalSamples)*sizeof(float);
        const auto telemetryBytes=req.outputs.size()*(3U*sizeof(std::atomic<float>)+2U*sizeof(std::atomic<std::uint64_t>));
        if(sections>maxFloats/static_cast<std::size_t>(req.maxFrames)||
           totalRing>maxFloats-totalSamples||
           floatBytes>req.scratchBudgetBytes||
           telemetryBytes>req.scratchBudgetBytes-floatBytes||
           totalEq*sizeof(Biquad)+additionalSectionCount*sizeof(Section)>req.scratchBudgetBytes-floatBytes-telemetryBytes){
            result.fault=SpeakerPlanFault::scratchBudget;return result;
        }
            auto next=std::make_unique<PreparedSpeakerSystem>();
            next->epoch_=req.deviceEpoch;next->revision_=req.graphRevision;
            next->capacity_=req.maxFrames;next->physicalCount_=req.activeOutputChannels;
            next->ways_=req.ways;next->stereo_=req.stereo;next->digitalOutputOnly_=req.digitalOutputOnly;
            next->scratch_.resize(sections*static_cast<std::size_t>(req.maxFrames));
            next->sections_.reserve(sections);
            for(int side=0;side<(req.stereo?2:1);++side)
              for(int way=0;way<req.ways;++way){
                Section s;s.side=side;s.way=way;
                if(way>0){
                    s.hasHigh=true;
                    s.hp[0]=s.hp[1]=Biquad::make(req.sampleRate,req.crossoverHz[way-1],true);
                }
                if(way<req.ways-1){
                    s.hasLow=true;
                    s.lp[0]=s.lp[1]=Biquad::make(req.sampleRate,req.crossoverHz[way],false);
                }
                next->sections_.push_back(s);
              }
            next->destinations_.reserve(req.outputs.size());
            next->additionalSections_.reserve(additionalSectionCount);
            if(!req.outputs.empty()) {
                next->lastGrDb_=std::make_unique<std::atomic<float>[]>(req.outputs.size());
                next->lastRms_=std::make_unique<std::atomic<float>[]>(req.outputs.size());
                next->lastPeak_=std::make_unique<std::atomic<float>[]>(req.outputs.size());
                next->lastCompGr_=std::make_unique<std::atomic<std::uint64_t>[]>(req.outputs.size());
                next->lastLimiter_=std::make_unique<std::atomic<std::uint64_t>[]>(req.outputs.size());
                for(std::size_t i=0;i<req.outputs.size();++i) {
                    next->lastCompGr_[i].store(0,std::memory_order_relaxed);next->lastLimiter_[i].store(0,std::memory_order_relaxed);
                    next->lastGrDb_[i].store(0.f,std::memory_order_relaxed);
                    next->lastRms_[i].store(0.f,std::memory_order_relaxed);
                    next->lastPeak_[i].store(0.f,std::memory_order_relaxed);
                }
            }
            for(const auto& p:req.outputs){
                Destination d;d.compGr.prepare(req.sampleRate);d.limiterMeter.prepare(req.sampleRate);
                const auto pin=std::find_if(req.verifiedPorts.begin(),req.verifiedPorts.end(),
                    [&](const auto& x){return x.identity==p.portIdentity;});
                d.physical=pin->callbackOrdinal;
                d.source=p.sourceSide*req.ways+p.section;
                if(p.prepareAdditionalInput){
                    d.additionalSection=static_cast<int>(next->additionalSections_.size());
                    next->additionalSections_.push_back(next->sections_[static_cast<std::size_t>(d.source)]);
                }
                d.gain=d.gainTarget=static_cast<float>(std::pow(10.,p.gainDb/20.));
                d.mute=p.mute;d.limit=p.limiterEnabled;
                d.polarity=p.polarityInverted?-1.f:1.f;
                d.ceiling=static_cast<float>(std::pow(10.,p.ceilingDbfs/20.));
                if(p.voltageModel) {
                    const auto& m=*p.voltageModel;
                    const double norm=std::sqrt(2.)*m.dacFullScaleVrms*
                        m.amplifierVoltageGain;
                    d.voltageMode=true;
                    d.voltagePeakDigital=static_cast<float>(m.driverPeakVolts/norm);
                    d.voltageRmsDigital=static_cast<float>(m.continuousDriverVrms/norm);
                    d.rmsCoefficient=std::exp(-1000./(m.rmsWindowMs*req.sampleRate));
                    d.releaseCoefficient=std::exp(-1000./(m.releaseMs*req.sampleRate));
                    if(m.minimumHighpassHz>0.) {
                        d.safetyHpf=true;
                        d.safetyHp[0]=d.safetyHp[1]=Biquad::make(
                            req.sampleRate,m.minimumHighpassHz,true);
                    }
                }
                d.delaySamples=p.delayMs*req.sampleRate/1000.;
                if(p.compressor.enabled){
                    d.compressor.emplace();
                    if(!d.compressor->stageUnpublished(p.compressor.settings)||!d.compressor->prepare(req.sampleRate)){
                        result.fault=SpeakerPlanFault::invalidOutputDsp;return result;
                    }
                }
                d.eq.reserve(p.peq.size());
                for(const auto& band:p.peq)
                    if(band.enabled)
                        d.eq.push_back(Biquad::peak(req.sampleRate,band.frequencyHz,
                                                    band.q,band.gainDb));
                if(d.delaySamples>0.)
                    d.ring.resize(static_cast<std::size_t>(std::ceil(d.delaySamples))+3);
                next->destinations_.push_back(std::move(d));
            }
            next->usedBytes_=next->scratch_.size()*sizeof(float);
            for(const auto& d:next->destinations_)
                next->usedBytes_+=d.ring.size()*sizeof(float)+d.eq.size()*sizeof(Biquad);
            next->usedBytes_+=telemetryBytes+additionalSectionCount*sizeof(Section);
            result.scratchBytes=next->usedBytes_;
            accepted=std::move(next);
            return result;
        }catch(...){
            result.fault=SpeakerPlanFault::preparationFailed;return result;
        }
    }
    // AUDIO only. All source planes are copied into prepared section buffers
    // BEFORE output writes, so input aliasing physical MAIN is supported.
    // On stale epoch/revision, bad frame count, or absent pin: zero writes.
    [[nodiscard]] bool process(std::uint64_t currentDeviceEpoch,
        std::uint64_t acceptedGraphRevision,const float* mainL,
        const float* mainR,float* const* output,int physicalCount,
        int frames,bool nativeOutputAuthorized,int tapDestination=-1,float* tap=nullptr,int limiterDestination=-1,
        std::span<const float* const> additionalInputByDestination={}) noexcept {
        if(!nativeOutputAuthorized||currentDeviceEpoch!=epoch_||
           acceptedGraphRevision!=revision_||physicalCount!=physicalCount_||
           frames<1||frames>capacity_||!mainL||(stereo_&&!mainR)||!output)
            return false;
        for(const auto& d:destinations_)
            if(d.physical<0||d.physical>=physicalCount||!output[d.physical])
                return false;
        // The optional PCM inputs are borrowed per callback in accepted plan
        // order. They are never driver buffers or aliases of destinations.
        if(!additionalInputByDestination.empty()){
            if(additionalInputByDestination.size()!=destinations_.size())return false;
            for(std::size_t i=0;i<destinations_.size();++i){
                const auto* feed=additionalInputByDestination[i];
                if(!feed)continue;
                if(destinations_[i].additionalSection<0)return false;
                for(const auto& d:destinations_)if(feed==output[d.physical])return false;
            }
        }
        if(destinations_.empty())return true; // no active physical pins
        for(std::size_t idx=0;idx<sections_.size();++idx){
            auto& s=sections_[idx];
            const float* in=s.side?mainR:mainL;
            float* band=scratch_.data()+idx*static_cast<std::size_t>(capacity_);
            for(int i=0;i<frames;++i){
                float x=in[i];
                if(!std::isfinite(x))x=0.f;
                if(s.hasHigh)for(auto& b:s.hp)x=b.process(x);
                if(s.hasLow)for(auto& b:s.lp)x=b.process(x);
                band[i]=std::isfinite(x)?x:0.f;
            }
        }
        for(std::size_t destIndex=0;destIndex<destinations_.size();++destIndex){
            auto& d=destinations_[destIndex];
            float* out=output[d.physical];
            const float* band=scratch_.data()+static_cast<std::size_t>(d.source)*capacity_;
            const auto* const feed=additionalInputByDestination.empty()?nullptr:additionalInputByDestination[destIndex];
            d.additionalTouched=d.additionalTouched||feed!=nullptr;
            auto* const extra=!d.additionalTouched||d.additionalSection<0?nullptr:&additionalSections_[static_cast<std::size_t>(d.additionalSection)];
            const auto filteredContribution=[extra,feed](int i) noexcept {
                auto x=feed?feed[i]:0.f;
                if(!std::isfinite(x))x=0.f;
                if(extra->hasHigh)for(auto& b:extra->hp)x=b.process(x);
                if(extra->hasLow)for(auto& b:extra->lp)x=b.process(x);
                return std::isfinite(x)?x:0.f;
            };
            if(d.mute){
                // Drain the optional crossover without emitting any PCM.
                if(extra)for(int i=0;i<frames;++i)(void)filteredContribution(i);
                std::fill_n(out,frames,0.f);
                lastCompGr_[destIndex].store(0,std::memory_order_release);if(d.limiterMeter.active){d.limiterMeter.clear();lastLimiter_[destIndex].store(0,std::memory_order_release);}
                lastGrDb_[destIndex].store(0.f,std::memory_order_release);
                lastRms_[destIndex].store(0.f,std::memory_order_release);
                lastPeak_[destIndex].store(0.f,std::memory_order_release);
                continue;
            }
            float worstAttenuation=1.f,outputPeak=0.f,prePeak=0.f,limitGain=1.f;
            auto* capture=int(destIndex)==tapDestination?tap:nullptr;
            const bool meter=int(destIndex)==limiterDestination;
            if(!meter&&d.limiterMeter.active){d.limiterMeter.clear();lastLimiter_[destIndex].store(0,std::memory_order_release);}
            const auto shape=[&](int i) noexcept {
                // Separate linear LR4 histories let this destination hear
                // only its own added input. Everything nonlinear is downstream.
                float x=extra?band[i]+filteredContribution(i):band[i];
                if(extra&&!std::isfinite(x))x=0.f;
                if(d.safetyHpf)for(auto& hp:d.safetyHp)x=hp.process(x);
                for(auto& eq:d.eq)x=eq.process(x);
                if(capture)capture[i]=x;
                if(d.gainRemaining>0){
                    if(--d.gainRemaining==0)d.gain=d.gainTarget;else d.gain+=d.gainStep;
                }
                x=d.delay(x)*d.gain*d.polarity;
                return std::isfinite(x)?x:0.f;
            };
            // Destination plane is already owned by this render; reuse it
            // for the existing block compressor, ahead of final protection.
            if(d.compressor){for(int i=0;i<frames;++i)out[i]=shape(i);d.compressor->processMono(out,static_cast<std::size_t>(frames));}
            if(const auto packet=d.compGr.push(d.compressor?d.compressor->gainReductionDb():0.f,frames))
                lastCompGr_[destIndex].store(packet,std::memory_order_release);
            for(int i=0;i<frames;++i){
                float x=d.compressor?out[i]:shape(i);
                if(!std::isfinite(x))x=0.f;
                const float pre=meter?std::abs(x):0.f;if(meter)prePeak=std::max(prePeak,pre);
                if(d.limit && d.voltageMode) {
                    // Zero-latency SAMPLE-PEAK control + windowed input RMS.
                    // Explicitly not oversampled true peak or a speaker FAT.
                    const double power=static_cast<double>(x)*x;
                    d.rmsPower=d.rmsCoefficient*d.rmsPower+
                        (1.-d.rmsCoefficient)*power;
                    const float rms=static_cast<float>(std::sqrt(std::max(0.,d.rmsPower)));
                    float wanted=1.f;
                    const float ax=std::abs(x);
                    if(ax>d.voltagePeakDigital)
                        wanted=std::min(wanted,d.voltagePeakDigital/ax);
                    if(rms>d.voltageRmsDigital)
                        wanted=std::min(wanted,d.voltageRmsDigital/rms);
                    // Immediate reduction protects a known sample peak;
                    // exponential recovery avoids gain-pumping on release.
                    if(wanted<d.attenuation)d.attenuation=wanted;
                    else d.attenuation=static_cast<float>(
                        d.releaseCoefficient*d.attenuation+
                        (1.-d.releaseCoefficient)*wanted);
                    x*=d.attenuation;
                    worstAttenuation=std::min(worstAttenuation,d.attenuation);
                    // Last-resort SAMPLE-peak fence; intersample peaks and
                    // thermal/excursion limits are NOT certified here.
                    x=std::clamp(x,-d.voltagePeakDigital,d.voltagePeakDigital);
                }
                // Legacy dBFS ceiling remains only a digital fallback.
                if(d.limit)x=std::clamp(x,-d.ceiling,d.ceiling);
                if(meter&&d.limit&&d.voltageMode&&pre>std::abs(x))limitGain=std::min(limitGain,std::abs(x)/pre);
                out[i]=x;
                outputPeak=std::max(outputPeak,std::abs(x));
            }
            if(meter){if(d.limit&&!d.voltageMode&&prePeak>d.ceiling)limitGain=d.ceiling/prePeak;
                if(const auto packet=d.limiterMeter.push(prePeak,outputPeak,limitGain,frames))lastLimiter_[destIndex].store(packet,std::memory_order_release);}
            const float gr=worstAttenuation<1.f?
                -20.f*std::log10(std::max(worstAttenuation,1.e-9f)):0.f;
            lastGrDb_[destIndex].store(gr,std::memory_order_release);
            lastRms_[destIndex].store(d.voltageMode?
                static_cast<float>(std::sqrt(std::max(0.,d.rmsPower))):0.f,
                std::memory_order_release);
            lastPeak_[destIndex].store(outputPeak,std::memory_order_release);
        }
        return true;
    }
};
} // namespace armix::lms
