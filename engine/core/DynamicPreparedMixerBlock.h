// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ExternalStereoMix.h"
#include "DynamicChannelRoster.h"
#include "NativePcmSourceIdentity.h"
#include "FxLifecyclePolicy.h"
#include "AutoDuckerKeyContext.h"
#include "RealtimeSlew64.h"
#include "StereoLatencyDelay.h"
#include "RealtimeStereoControlWord.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <memory>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <numeric>
#include <span>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

// DYN1A: replacement-ready runtime-sized, device-INDEPENDENT prepared PCM
// kernel. NOT connected to a second host audio callback or a GUI +CHANNEL.
// Control builds/validates/budgets; audio thread processes immutable schedule,
// preallocated scratch and caller-owned FX references. No heap/locks in process.
// Migrate the current ten-strip LiveDryRoutingLab to this ONE kernel at DYN1B.
namespace armix::mixer {

// Legacy physical aggregate initializers stay valid. Virtual music never
// borrows an unused physical callback ordinal.
enum class DynamicSourceKind : std::uint8_t { physical, playerDeck };
struct DynamicSourcePatch final {
    ChannelId id{};
    int inputL=-1, inputR=-1; // physical callback ordinals only
    bool stereo=false;
    DynamicSourceKind kind=DynamicSourceKind::physical;
    std::uint64_t deckId=0; // nonzero iff kind == playerDeck
};
// A borrowed, callback-lifetime view of device-rate, worker-prepared PCM.
// The caller advances each deck's FIFO exactly once before graph fan-out.
struct DynamicPlayerPcmBlock final {
    std::uint64_t deckId=0;
    const float* left=nullptr;
    const float* right=nullptr;
};
// Callback-local private PFL capture. Storage belongs to the host, never
// aliases programme/physical output. A successful graph render publishes
// only the selected strip's post-insert, pre-fader/pre-mute PCM; no WIRE,
// SOLO, gain, monitor mix or DSP state is changed. A missing lane/invalid
// quantum yields an empty receipt, never the previous block's samples.
class DynamicPflCapture final {
public:
    static constexpr int capacity=8192;
    ChannelId requested{};
    void reset() noexcept {captured_={};frames_=0;}
    void capture(ChannelId id,const float* l,const float* r,int frames) noexcept {
        if(!requested.value||id!=requested||frames<1||frames>capacity)return;
        std::copy_n(l,frames,left_.data());
        std::copy_n(r,frames,right_.data());
        captured_=id;frames_=frames;
    }
    // Assemble the same pre-fader tap across the existing leased render
    // slices. A valid but dormant strip is silence, never stale samples.
    bool append(const DynamicPflCapture& slice,int offset,int frames) noexcept {
        if(!requested.value||slice.requested!=requested||offset!=frames_||
           offset<0||offset>capacity||frames<1||frames>capacity-offset)return false;
        if(slice.captured_.value){
            if(slice.captured_!=requested||slice.frames_!=frames)return false;
            std::copy_n(slice.left_.data(),frames,left_.data()+offset);
            std::copy_n(slice.right_.data(),frames,right_.data()+offset);
        }else{
            std::fill_n(left_.data()+offset,frames,0.f);
            std::fill_n(right_.data()+offset,frames,0.f);
        }
        captured_=requested;frames_+=frames;return true;
    }
    ChannelId captured() const noexcept {return captured_;}
    std::span<const float> left() const noexcept {return {left_.data(),static_cast<std::size_t>(frames_)};}
    std::span<const float> right() const noexcept {return {right_.data(),static_cast<std::size_t>(frames_)};}
private:
    ChannelId captured_{};
    int frames_=0;
    std::array<float,capacity> left_{},right_{};
};
// Optional host-owned programme tap for an independent sink. This is NOT
// PFL: it observes the causal post-insert, post-mute/solo/fader/pan lane,
// before terminal/physical output alignment and host output envelopes.
// No borrowed scratch pointer can escape the render lease. A known dormant
// channel produces explicit silence; a missing/invalid request has no receipt.
class DynamicProgrammeTap final {
public:
    static constexpr int capacity=8192; // same maximum as the native host quantum
    enum class State : std::uint8_t { unavailable, dormant, rendered };
    ChannelId requested{};
    void reset() noexcept {captured_={};frames_=0;state_=State::unavailable;}
    static bool eligible(ChannelRole role) noexcept {
        return role==ChannelRole::input||role==ChannelRole::group||
               role==ChannelRole::fxReturn;
    }
    void capture(ChannelId id,const float* l,const float* r,int frames) noexcept {
        if(!requested.value||id!=requested||frames<1||frames>capacity||!l||!r)return;
        std::copy_n(l,frames,left_.data());std::copy_n(r,frames,right_.data());
        captured_=id;frames_=frames;state_=State::rendered;
    }
    void silence(ChannelId id,int frames) noexcept {
        if(!requested.value||id!=requested||frames<1||frames>capacity)return;
        std::fill_n(left_.data(),frames,0.f);std::fill_n(right_.data(),frames,0.f);
        captured_=id;frames_=frames;state_=State::dormant;
    }
    ChannelId captured() const noexcept {return captured_;}
    State state() const noexcept {return state_;}
    std::span<const float> left() const noexcept {return {left_.data(),static_cast<std::size_t>(frames_)};}
    std::span<const float> right() const noexcept {return {right_.data(),static_cast<std::size_t>(frames_)};}
private:
    ChannelId captured_{};
    State state_=State::unavailable;
    int frames_=0;
    std::array<float,capacity> left_{},right_{};
};
// Host-owned whole-callback receipt. A driver interval may be rendered in
// several native graph quanta; no partial or mixed-generation PCM escapes.
// Allocate once outside the callback; append only into fixed stereo storage.
// A failed optional tap does not invalidate otherwise valid hardware PCM.
class DynamicProgrammeBlock final {
public:
    static constexpr int capacity=DynamicProgrammeTap::capacity;
    ChannelId requested{};
    void reset() noexcept {
        source_={};epoch_=revision_=0;frames_=written_=0;valid_=complete_=false;
        slice_.reset();slice_.requested={};
    }
    bool begin(std::uint64_t epoch,int frames) noexcept {
        reset();
        if(!requested.value||!epoch||frames<1||frames>capacity)return false;
        source_=requested;epoch_=epoch;frames_=frames;valid_=true;
        slice_.requested=source_;return true;
    }
    DynamicProgrammeTap* slice() noexcept {
        if(!valid_||complete_)return nullptr;
        slice_.reset();return &slice_;
    }
    bool append(int offset,int frames,std::uint64_t epoch,std::uint64_t revision) noexcept {
        if(!valid_||complete_||epoch!=epoch_||!revision||
           (revision_&&revision_!=revision)||offset!=written_||
           frames<=0||frames>frames_-written_||slice_.captured()!=source_||
           slice_.state()==DynamicProgrammeTap::State::unavailable||
           slice_.left().size()!=static_cast<std::size_t>(frames)||
           slice_.right().size()!=static_cast<std::size_t>(frames)){
            reset();return false;
        }
        revision_=revision;
        std::copy_n(slice_.left().data(),frames,left_.data()+offset);
        std::copy_n(slice_.right().data(),frames,right_.data()+offset);
        written_+=frames;slice_.reset();return true;
    }
    // Borrow a successfully assembled private programme slice. Consumers
    // use this within the same callback, never after a rejected graph lease.
    std::array<const float*,2> renderedSlice(int offset,int count)const noexcept {
        if(!valid_||offset<0||count<=0||offset>written_||count>written_-offset)
            return {nullptr,nullptr};
        return {left_.data()+offset,right_.data()+offset};
    }
    // Apply the host's existing startup/output ramp to the exact sample
    // already assembled. Invalid/absent optional tap remains a no-op.
    void scale(int index,float gain) noexcept {
        if(valid_&&!complete_&&index>=0&&index<written_){
            left_[index]*=gain;right_[index]*=gain;
        }
    }
    bool finish(std::uint64_t epoch) noexcept {
        if(!valid_||complete_||epoch!=epoch_||written_!=frames_){
            reset();return false;
        }
        complete_=true;return true;
    }
    ChannelId captured() const noexcept {return complete_?source_:ChannelId{};}
    std::uint64_t revision() const noexcept {return complete_?revision_:0;}
    std::array<float*,2> pcm() noexcept {
        return complete_?std::array<float*,2>{left_.data(),right_.data()}:
                         std::array<float*,2>{nullptr,nullptr};
    }
    int frames() const noexcept {return complete_?frames_:0;}
private:
    DynamicProgrammeTap slice_;
    ChannelId source_{};
    std::uint64_t epoch_=0,revision_=0;
    int frames_=0,written_=0;
    bool valid_=false,complete_=false;
    std::array<float,capacity> left_{},right_{};
};
// Default keeps all physical buses time-aligned. Independent monitoring
// removes only the terminal MONITOR pad, never its own DSP or fan-in PDC.
// This is an explicit prepared-graph policy, not a realtime control.
enum class MonitorLatencyPolicy : std::uint8_t { aligned, independent, monitorOnly };
constexpr bool validMonitorLatencyPolicy(MonitorLatencyPolicy mode) noexcept {
    return mode==MonitorLatencyPolicy::aligned||mode==MonitorLatencyPolicy::independent||
           mode==MonitorLatencyPolicy::monitorOnly;
}
enum class MainLatencyPolicy : std::uint8_t { aligned, liveFirst, independentChannels };
// Post-fader dynamics have two explicit timing contracts. Strict is useful
// for callers requiring sample coincidence; live ducking consumes the actual
// causal key, including source FX latency, without retiming the audible graph.
enum class SidechainTimingPolicy : std::uint8_t { requireCoincidence, causalLive };
// Control-only dependency; never an audible send.
struct DynamicSidechainDependency final {ChannelId source{},target{};};
struct DynamicGraphRequest final {
    std::vector<DynamicSourcePatch> sources;
    int physicalInputs=0;
    int maxFrames=512;
    std::size_t maxScratchBytes=64U*1024U*1024U; // admission, not channel-count cap
    bool mainMonoAfterFx=false; // legacy MAIN mono occurs after MAIN VST+balance
    MonitorLatencyPolicy monitorLatencyPolicy=MonitorLatencyPolicy::aligned;
    bool alignLiveMonitor=false; // explicitly selected for this hardware session
    std::vector<DynamicSidechainDependency> postFaderSidechains;
};
enum class DynamicGraphFault : std::uint8_t {
    none, noMaster, multipleMasters, invalidFrameCapacity,
    invalidPhysicalCount, missingSource, invalidSource,
    invalidSendDestination, duplicateSend, mainFeedback, cycle, invalidChannel,
    scratchBudget, overflow, multipleMonitors, monitorFeedback, invalidMonitorLatencyPolicy,
    invalidSidechain, sidechainLatency
};
struct DynamicGraphError final {
    DynamicGraphFault fault=DynamicGraphFault::none;
    ChannelId id{};
};

class DynamicPreparedMixerBlock final {
    struct Edge final {
        std::size_t destination=0;
        std::uint64_t id=0;
        float panL=0.f,panR=0.f,initialGain=1.f;
        bool pre=false,primary=false,enabled=true;
    };
    struct Lane final {
        ChannelId id{};
        ProcessingFormat format=ProcessingFormat::mono;
        ChannelRole role=ChannelRole::input;
        int inputL=-1,inputR=-1;
        std::uint64_t playerDeckId=0; // disjoint from physical input
        bool inputStereo=false,enabled=false;
        bool monoPan=false; // mono source/processing, independent of VST rack width
        float gainL=1.f,gainR=1.f;
        std::size_t first=0,last=0,slot=0,keyFirst=0,keyLast=0;
    };
    // Immutable topology + atomics for live control targets. Callback-only
    // smoothed state is preallocated per accepted graph revision.
    // One atomic pair prevents a PAN/fader request crossing the callback
    // between separate L and R loads. A torn stereo target can cause a
    // transient image/level jump even with sample ramps. 64-bit atomics are
    // required lock-free: callback must never invoke a hidden mutex.
    using Word=armix::dsp::RealtimeStereoControlWord;
    struct StereoGainPair final {float left=1.f,right=1.f;};
    // True microphone mono uses equal-power PAN even when a stereo VST rack
    // processes its duplicated L/R PCM. A stereo physical source uses
    // balance PAN unless explicitly folded to mono processing. Computing
    // the coefficient is CONTROL-only; the callback reads one atomic pair.
    static StereoGainPair coefficients(bool monoPan,float gain,float pan) noexcept {
        if(monoPan)
            return {gain*std::sqrt(.5f*(1.f-pan)),
                    gain*std::sqrt(.5f*(1.f+pan))};
        return {gain*(pan>0.f?1.f-pan:1.f),
                gain*(pan<0.f?1.f+pan:1.f)};
    }
    struct AuxExtLimiter final {
        static constexpr float ceiling=0.7943282347f; // -2 dBFS sample peak
        float gain=1.f,releaseStep=0.f;
        int disabling=0;
        bool enabled=false;
        bool pending(bool wanted) const noexcept {return wanted||enabled||disabling>0;}
        void process(float* left,float* right,int frames,bool wanted,float release) noexcept {
            if(wanted){enabled=true;disabling=0;}
            else if(enabled){
                enabled=false;disabling=64;
                releaseStep=(1.f-gain)/64.f;
            }
            for(int f=0;f<frames;++f){
                const auto l=armix::rt::finitePcmOrZero(left[f]),r=armix::rt::finitePcmOrZero(right[f]);
                if(wanted){
                    const auto peak=std::max(std::abs(l),std::abs(r));
                    const auto safe=peak>ceiling?ceiling/peak:1.f;
                    gain=std::min(safe,gain+(1.f-gain)*release);
                    left[f]=std::clamp(l*gain,-ceiling,ceiling);
                    right[f]=std::clamp(r*gain,-ceiling,ceiling);
                }else if(disabling>0){
                    gain+=releaseStep;
                    if(--disabling==0)gain=1.f;
                    left[f]=l*gain;right[f]=r*gain;
                }else break; // fully bypassed: leave original PCM untouched
            }
        }
    };
    struct ChannelTarget final {
        std::atomic<std::uint64_t> state{Word::encode(1.f,1.f,false,false)};
        armix::dsp::RealtimeSlew64 appliedL{},appliedR{},gate{},inputApplied{},wireSumApplied{}; // AUDIO only
        std::atomic<float> inputGain{1.f}; // CONTROL writes, AUDIO reads
        std::atomic<bool> polarityInverted{false};
        static_assert(std::atomic<bool>::is_always_lock_free);
        std::atomic<bool> auxOutputLimiter{false};
        AuxExtLimiter auxExtLimiter; // AUDIO only
        std::atomic<float> wireSumGain{1.f};
        // A topology retirement is NOT a persisted MUTE/fader edit.
        static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
        std::atomic<std::uint64_t> retireRequest{0},retireReceipt{0};
        std::uint64_t retireObserved=0; // AUDIO-only request for this block
        float retireGain=1.f,retireGoal=1.f,retireStep=0.f;
        int retireRemaining=0,retireDuration=64,retireDrain=0; // AUDIO only
        // One post-insert sample per side, not a second FX render or FIFO.
        float postFxL=0.f,postFxR=0.f,joinL=0.f,joinR=0.f;
        int joinRemaining=0; // AUDIO only
    };
    // CONTROL only packs already verified callback-ordinal physical pin pairs.
    // 0xFFFF means missing right input for mono, never an active physical pin.
    static constexpr std::uint32_t packPhysical(int left,int right) noexcept {
        return static_cast<std::uint32_t>(left) |
               (static_cast<std::uint32_t>(right<0?0xffff:right)<<16);
    }
    static constexpr int physicalLeft(std::uint32_t word) noexcept {
        return static_cast<int>(word&0xffffu);
    }
    static constexpr int physicalRight(std::uint32_t word) noexcept {
        const auto right=static_cast<int>((word>>16)&0xffffu);
        return right==0xffff?-1:right;
    }
    struct SourceFade final {
        std::uint32_t current=0,next=0;
        int remaining=0; // AUDIO only; pending CONTROL target is one atomic
        int returnRemaining=0; // AUDIO only; fade in after missing capture pair
    };
    struct SendTarget final {
        static_assert(std::atomic<float>::is_always_lock_free,
            "Realtime SEND must never enter a hidden blocking atomic path");
        std::atomic<float> gain{1.f};
        std::atomic<bool> enabled{true};
        armix::dsp::RealtimeSlew64 applied{};
        // Transient structural retirement, not a persisted SEND enable edit.
        std::atomic<std::uint64_t> retireRequest{0},retireReceipt{0};
        std::uint64_t audioRetireTicket=0;
        std::size_t retireDrain=0; // AUDIO only, removed edge delay ring
    };
    // O1: immutable lane roster + one lock-free control target per lane.
    // The callback owns the transition state; a physical tap is NOT a WIRE.
    struct ExternalFade final {
        std::uint32_t current=0xffffffffu,next=0xffffffffu;
        int remaining=0;
    };
    static constexpr std::uint32_t noExternal=0xffffffffu;
    static constexpr std::uint32_t encodeExternal(int l,int r) noexcept {
        return l<0 ? noExternal :
            static_cast<std::uint32_t>(l) |
            (static_cast<std::uint32_t>(r)<<16);
    }
    static constexpr int externalLeft(std::uint32_t pair) noexcept {
        return pair==noExternal?-1:static_cast<int>(pair&0xffffu);
    }
    static constexpr int externalRight(std::uint32_t pair) noexcept {
        return pair==noExternal?-1:static_cast<int>(pair>>16);
    }
    static constexpr std::size_t notScheduled=std::numeric_limits<std::size_t>::max();
public:
    DynamicPreparedMixerBlock()=default;
    DynamicPreparedMixerBlock(const DynamicPreparedMixerBlock&)=delete;
    DynamicPreparedMixerBlock& operator=(const DynamicPreparedMixerBlock&)=delete;
    DynamicPreparedMixerBlock(DynamicPreparedMixerBlock&&)=default;
    DynamicPreparedMixerBlock& operator=(DynamicPreparedMixerBlock&&)=default;
    std::size_t channelCount() const noexcept {return lanes_.size();}
    std::size_t activeChannels() const noexcept {return renderOrder_.size();}
    int capacity() const noexcept {return capacity_;}
    std::size_t scratchBytes() const noexcept {return scratch_.size()*sizeof(float);}
    // CONTROL ONLY. Stable ChannelId lookup is outside the audio callback.
    // Does not replace the prepared audio graph, modify DSP topology, or
    // instantiate/copy a VST3 plugin. Audible gain is dezippered in process().
    bool setChannelMix(ChannelId id,float gain,float pan) noexcept {
        if(!id.value || !std::isfinite(gain) || gain<0.f || gain>4.f ||
           !std::isfinite(pan) || pan< -1.f || pan>1.f)return false;
        // Reuse the already-built ChannelId lookup; no O(N) scan on every
        // rapid GUI fader tick, no callback hash lookup and no new allocation.
        const auto found=controlIndex_.find(id.value);
        if(found==controlIndex_.end())return false;
        const auto i=found->second;
        const auto gains=coefficients(lanes_[i].monoPan,gain,pan);
        auto& target=channelTargets_[i];
        const auto old=Word::decode(target.state.load(std::memory_order_relaxed));
        // Serialized native CONTROL writer: keep mute/solo atomically paired
        // with this fader/PAN target, never four separately loaded controls.
        target.state.store(Word::encode(gains.left,gains.right,old.mute,old.solo),
                           std::memory_order_release);
        return true;
    }
    // CONTROL only: input DIGITAL trim, before FX, separate from FADER/PAN.
    // 64-sample dezipper is owned by the existing native callback.
    bool setChannelInputGain(ChannelId id,float gain) noexcept {
        if(!id.value || !std::isfinite(gain) || gain<0.f || gain>16.f)return false;
        const auto found=controlIndex_.find(id.value);
        if(found==controlIndex_.end() || lanes_[found->second].role!=ChannelRole::input)
            return false;
        channelTargets_[found->second].inputGain.store(gain,std::memory_order_release);
        return true;
    }
    bool setChannelPolarity(ChannelId id,bool inverted) noexcept {
        const auto found=controlIndex_.find(id.value);
        if(!id.value||found==controlIndex_.end()||lanes_[found->second].role!=ChannelRole::input)return false;
        channelTargets_[found->second].polarityInverted.store(inverted,std::memory_order_release);
        return true;
    }
    bool setAuxOutputLimiter(ChannelId id,bool enabled) noexcept {
        const auto found=controlIndex_.find(id.value);
        if(found==controlIndex_.end()||lanes_[found->second].role!=ChannelRole::group)return false;
        channelTargets_[found->second].auxOutputLimiter.store(enabled,std::memory_order_release);
        return true;
    }
    static float auxLimiterRelease(double rate) noexcept {
        return std::isfinite(rate)&&rate>=8000.&&rate<=768000.?
            static_cast<float>(-std::expm1(-1./(.18*rate))):.000115734f;
    }
    bool setChannelWireSumGain(ChannelId id,float gain) noexcept {
        if(!id.value || !std::isfinite(gain) || gain<0.f || gain>2.f)return false;
        const auto found=controlIndex_.find(id.value);
        if(found==controlIndex_.end() || (lanes_[found->second].role!=ChannelRole::input && lanes_[found->second].role!=ChannelRole::group && lanes_[found->second].role!=ChannelRole::fxReturn))
            return false;
        channelTargets_[found->second].wireSumGain.store(gain,std::memory_order_release);
        return true;
    }
    // Canonical physical-pin validation shared by structural preflight and
    // accepted realtime SOURCE changes. Never normalize an invalid draft
    // into an apparently successful ACK by replacing it with old pins.
    static bool validPhysicalPatch(int physicalInputs,int inputL,int inputR,
                                   bool stereo) noexcept {
        return physicalInputs>=0 && physicalInputs<=256 &&
               inputL>=0 && inputL<physicalInputs && inputL<0xffff &&
               (stereo ? (inputR>=0 && inputR<physicalInputs &&
                          inputR<0xffff && inputR!=inputL)
                       : inputR==-1);
    }
    // CONTROL-only validation for source-kind-tagged graph edits.
    // A deck has two PCM planes even if the mixer channel processing is mono.
    static bool validSourcePatch(const DynamicGraphRequest& request,
                                 const DynamicSourcePatch& patch) noexcept {
        if(patch.kind==DynamicSourceKind::physical)
            return patch.deckId==0 && validPhysicalPatch(
                request.physicalInputs,patch.inputL,patch.inputR,patch.stereo);
        return patch.kind==DynamicSourceKind::playerDeck &&
               patch.deckId!=0 && patch.stereo &&
               patch.inputL==-1 && patch.inputR==-1;
    }

    // Same-format live physical INPUT switch. Stable ChannelId and VST
    // instance never change; retain one latest target, no command FIFO.
    // A new source request during the 64-sample crossfade is coalesced and
    // starts only after the current ramp completes, avoiding a click.
    bool canSwitchPhysicalSource(ChannelId id,int inputL,int inputR,
                                 bool stereo) const noexcept {
        const bool detach=inputL==-1&&inputR==-1&&!stereo;
        if(!id.value ||
           (!detach&&!validPhysicalPatch(physicalInputs_,inputL,inputR,stereo)))
            return false;
        const auto it=controlIndex_.find(id.value);
        if(it==controlIndex_.end())return false;
        const auto& lane=lanes_[it->second];
        return lane.role==ChannelRole::input && lane.inputL>=0 &&
           !lane.playerDeckId &&
           (detach||(lane.inputStereo==stereo&&canRetargetSource(it->second,inputL,inputR)));
    }
    // One lock-free word binds the pin pair to its request generation.
    // A -> B -> A cannot settle on a receipt from the original A.
    bool setPhysicalSource(ChannelId id,int inputL,int inputR,bool stereo,
                           std::uint64_t* ticket=nullptr) noexcept {
        const DynamicSourcePatch patch{id,inputL,inputR,stereo};
        return setPhysicalSources({&patch,1},ticket);
    }
    // CONTROL only. One binding can be shared by several channels. Validate
    // every target and publish them as a single block-boundary update.
    bool setPhysicalSources(std::span<const DynamicSourcePatch> patches,
                            std::uint64_t* ticket=nullptr) noexcept {
        constexpr std::size_t maxChannels=512;
        if(patches.empty()||patches.size()>maxChannels||patches.size()>lanes_.size())return false;
        // A shared remap with different sink timings can change the PDC
        // feeder groups. Keep it on the prepared-graph path.
        if(patches.size()>1&&hasSelectiveSinkTimelines())return false;
        std::array<std::pair<std::size_t,std::uint64_t>,maxChannels> updates;
        std::size_t count=0;
        for(const auto& patch:patches){
            if(patch.kind!=DynamicSourceKind::physical||patch.deckId||
               !canSwitchPhysicalSource(patch.id,patch.inputL,patch.inputR,patch.stereo))return false;
            const auto i=controlIndex_.find(patch.id.value)->second;
            auto target=sourceTargets_[i].load(std::memory_order_relaxed);
            const auto pair=packPhysical(patch.inputL,patch.inputR);
            // Preserve a receipt for an exact retry.
            if(!(target>>32)||static_cast<std::uint32_t>(target)!=pair){
                const auto sequence=(target>>32)+1;
                if(sequence>0xffffffffull)return false;
                target=(sequence<<32)|pair;
            }
            for(std::size_t j=0;j<count;++j)if(updates[j].first==i)return false;
            updates[count++]={i,target};
        }
        const auto sequence=sourceSequence_->load(std::memory_order_relaxed);
        if(sequence>std::numeric_limits<std::uint64_t>::max()-2)return false;
        sourceSequence_->store(sequence+1,std::memory_order_release);
        for(std::size_t j=0;j<count;++j)
            sourceTargets_[updates[j].first].store(updates[j].second,std::memory_order_release);
        sourceSequence_->store(sequence+2,std::memory_order_release);
        if(ticket)*ticket=updates[0].second>>32;
        return true;
    }
    std::uint64_t requestedPhysicalSourceTicket(ChannelId id) const noexcept {
        const auto it=controlIndex_.find(id.value);
        if(it==controlIndex_.end()||lanes_[it->second].inputL<0)return 0;
        return sourceTargets_[it->second].load(std::memory_order_acquire)>>32;
    }
    std::uint64_t appliedPhysicalSourceTicket(ChannelId id) const noexcept {
        const auto it=controlIndex_.find(id.value);
        if(it==controlIndex_.end()||lanes_[it->second].inputL<0)return 0;
        const auto i=it->second;
        const auto target=sourceTargets_[i].load(std::memory_order_acquire);
        return sourceAppliedTargets_[i].load(std::memory_order_acquire)==target?
            target>>32:0;
    }
    bool setChannelMuteSolo(ChannelId id,bool mute,bool solo) noexcept {
        if(!id.value)return false;
        const auto it=controlIndex_.find(id.value);
        if(it==controlIndex_.end())return false;
        auto& target=channelTargets_[it->second];
        const auto old=Word::decode(target.state.load(std::memory_order_relaxed));
        target.state.store(Word::encode(old.left,old.right,mute,solo),
                           std::memory_order_release);
        return true;
    }
    // Change gain ONLY on an existing parallel send (PRE or POST).
    // Exclusive primary OUT and source/destination edits stay structural.
    bool setParallelSendGain(ChannelId source,ChannelId destination,
                             bool preFader,float gain) noexcept {
        if(!source.value || !destination.value || !std::isfinite(gain) ||
           gain<0.f || gain>4.f)return false;
        const auto found=controlIndex_.find(source.value);
        if(found==controlIndex_.end())return false;
        const auto& lane=lanes_[found->second];
        // Only that source's prepared CSR outgoing edges are examined.
        // The public GUI can address arbitrary stable ChannelIds regardless
        // of visual bank, strip position or hidden channels.
        for(std::size_t e=lane.first;e<lane.last;++e){
            const auto& edge=edges_[e];
            if(lanes_[edge.destination].id==destination &&
               edge.pre==preFader && !edge.primary) {
                // A structural fade owns this exact edge until commit/cancel.
                // Other SENDs remain writable, including those on this source.
                if(sendTargets_[e].retireRequest.load(std::memory_order_acquire))return false;
                sendTargets_[e].gain.store(gain,std::memory_order_release);
                return true;
            }
        }
        return false;
    }
    bool setParallelSendEnabled(ChannelId source,ChannelId destination,
                                bool preFader,bool enabled) noexcept {
        if(!source.value||!destination.value)return false;
        const auto found=controlIndex_.find(source.value);
        if(found==controlIndex_.end())return false;
        const auto& lane=lanes_[found->second];
        for(std::size_t e=lane.first;e<lane.last;++e){
            const auto& edge=edges_[e];
            if(lanes_[edge.destination].id==destination&&
               edge.pre==preFader&&!edge.primary){
                if(sendTargets_[e].retireRequest.load(std::memory_order_acquire))return false;
                sendTargets_[e].enabled.store(enabled,std::memory_order_release);
                return true;
            }
        }
        return false;
    }
    bool contains(ChannelId id) const noexcept {
        return controlIndex_.find(id.value)!=controlIndex_.end();
    }
    // CONTROL only. Empty unpatched lanes deliberately have no PCM scratch.
    bool channelScheduled(ChannelId id) const noexcept {
        const auto found=controlIndex_.find(id.value);
        return found!=controlIndex_.end()&&
            std::find(renderOrder_.begin(),renderOrder_.end(),found->second)!=renderOrder_.end();
    }

    // CONTROL only: the caller has already verified the ASIO device epoch,
    // sparse physical pins, exclusive MAIN/MONITOR ownership and graph revision.
    // Target is a callback ordinal, NEVER a physical port number.
    struct ExternalTarget final {ChannelId channel{};int left=-1,right=-1;};
    bool setExternalOutput(ChannelId id,int left,int right,int outputCount) noexcept {
        const ExternalTarget target{id,left,right};
        return setExternalOutputs({&target,1},outputCount);
    }
    // One CONTROL writer. Validate the entire batch before the first store.
    // A callback overlapping publication keeps its last coherent block plan;
    // it never waits for this writer or sees half of a shared-port remap.
    bool setExternalOutputs(std::span<const ExternalTarget> targets,int outputCount) noexcept {
        if(!externalSequence_||targets.empty()||targets.size()>512||
           targets.size()>lanes_.size()||outputCount<2||outputCount>256)return false;
        std::array<std::size_t,512> indices;
        std::size_t count=0;
        for(const auto& target:targets){
            const auto it=controlIndex_.find(target.channel.value);
            const int l=target.left,r=target.right;
            if(it==controlIndex_.end()||
               (l==-1?r!=-1:(l<0||r<0||l>=outputCount||r>=outputCount||l==r)))return false;
            const auto role=lanes_[it->second].role;
            if(role!=ChannelRole::input&&role!=ChannelRole::group&&role!=ChannelRole::fxReturn)return false;
            if(std::find(indices.begin(),indices.begin()+count,it->second)!=indices.begin()+count)return false;
            indices[count++]=it->second;
        }
        const auto sequence=externalSequence_->load(std::memory_order_relaxed);
        if((sequence&1u)||sequence>std::numeric_limits<std::uint64_t>::max()-2)return false;
        externalSequence_->store(sequence+1,std::memory_order_release);
        for(std::size_t i=0;i<count;++i)
            externalTargets_[indices[i]].store(encodeExternal(targets[i].left,targets[i].right),
                std::memory_order_release);
        externalSequence_->store(sequence+2,std::memory_order_release);
        return true;
    }
    // AUDIO only. Two preallocated snapshots; no allocation, retry loop or
    // lock. The steady-state path is a single generation read per block.
    void snapshotExternalTargets() noexcept {
        const auto first=externalSequence_->load(std::memory_order_acquire);
        if((first&1u)||first==externalBlockSequence_)return;
        for(const auto i:renderOrder_)
            externalStagedTargets_[i]=externalTargets_[i].load(std::memory_order_acquire);
        if(first!=externalSequence_->load(std::memory_order_acquire))return;
        externalBlockTargets_.swap(externalStagedTargets_);
        externalBlockSequence_=first;
    }
    // Independent installed CONTROL readback. No UI draft can claim LIVE.
    std::pair<int,int> externalOutput(ChannelId id) const noexcept {
        const auto it=controlIndex_.find(id.value);
        if(it==controlIndex_.end())return {-1,-1};
        const auto pair=externalTargets_[it->second].load(std::memory_order_acquire);
        return {externalLeft(pair),externalRight(pair)};
    }

    // Independent audio-callback proof: APPLIED differs from merely
    // requested until the existing hardware render finishes its transition.
    std::pair<int,int> appliedExternalOutput(ChannelId id) const noexcept {
        const auto it=controlIndex_.find(id.value);
        if(it==controlIndex_.end())return {-1,-1};
        const auto pair=externalAppliedTargets_[it->second].load(
            std::memory_order_acquire);
        return {externalLeft(pair),externalRight(pair)};
    }
    // AUDIO only: an attempted native PCM render that fails must revoke
    // callback-APPLIED evidence. Keep the requested CONTROL patch intact:
    // the next valid block can recover it without operator re-ARM/re-WIRE.
    // This is bounded to prepared atomic slots and never builds a graph,
    // reallocates buffers, or touches the control-only ChannelId hash map.
    void invalidateAppliedExternalOutputs() noexcept {
        for(const auto i:renderOrder_)
            externalAppliedTargets_[i].store(noExternal,std::memory_order_release);
    }
    void invalidateAppliedPhysicalSources() noexcept {
        for(const auto i:renderOrder_)
            if(lanes_[i].inputL>=0)sourceAppliedTargets_[i].store(0,std::memory_order_release);
    }

    // Immutable, CONTROL-only evidence from the exact accepted PDC plan.
    // A potential direct tap is not proof that a hardware patch is armed.
    struct LatencyPlanSummary final {
        bool valid=false,hasMonitor=false,retiming=false,mainIndependent=false,monitorIndependent=false;
        bool pathLocal=false; // no shared fan-in/terminal/direct compensation
        MonitorLatencyPolicy monitorPolicy=MonitorLatencyPolicy::aligned;
        int alignedSamples=0,mainBeforeAlignment=0,monitorBeforeAlignment=0;
        int mainEarliestSamples=0,monitorEarliestSamples=0;
        int potentialDirectMaxSamples=0,monitorOutputSamples=0;
        int monitorAlignmentPad() const noexcept {return monitorOutputSamples-monitorBeforeAlignment;}
        int monitorIndependentSaving() const noexcept {
            return hasMonitor?std::max(0,alignedSamples-monitorBeforeAlignment):0;
        }
        int maxOutputSamples() const noexcept {
            return std::max({alignedSamples,monitorOutputSamples,potentialDirectMaxSamples});
        }
        ChannelId potentialDirectMaxChannel{};
        unsigned potentialDirectMaxTies=0;
    };
    LatencyPlanSummary latencyPlanSummary() const noexcept {
        auto summary=latencyPlan_;summary.retiming=retimePending();return summary;
    }
    // CONTROL observes only the release receipt, never AUDIO ring cursors.
    bool retimePending() const noexcept {
        return retimePending_&&retimePending_->load(std::memory_order_acquire);
    }

    // CONTROL-only DAG latency plan. Aligned mode compensates fan-in.
    // Live-first aligns correlated sink feeders. Independent channels sum
    // the available PCM as-is and retain only latency on the signal path.
    // A failure discards the unpublished candidate; the old graph stays live.
    template<class Latency>
    bool prepareLatency(Latency&& latency,std::size_t budget,DynamicGraphError& error,
                        SidechainTimingPolicy sidechainTiming=SidechainTimingPolicy::requireCoincidence,
                        MainLatencyPolicy mainTiming=MainLatencyPolicy::aligned) {
        // An explicitly aligned MAIN/MONITOR pair retains its established
        // fan-in and terminal alignment. Direct taps remain independent.
        const bool independentTaps=mainTiming==MainLatencyPolicy::independentChannels;
        const bool independentChannels=independentTaps&&
            (monitor_==notScheduled||!alignLiveMonitor_);
        const bool alignMonitorOnly=monitorLatencyPolicy_==MonitorLatencyPolicy::monitorOnly;
        if(alignMonitorOnly&&(!independentChannels||monitor_==notScheduled)){
            error.fault=DynamicGraphFault::invalidMonitorLatencyPolicy;return false;
        }
        const auto unreached=std::numeric_limits<int>::max();
        std::vector<int> arrival(lanes_.size(),0),output(lanes_.size(),0);
        std::vector<int> earliest(independentChannels?lanes_.size():0,unreached);
        std::size_t bytes=scratch_.size()*sizeof(float);
        edgeDelays_.resize(edges_.size());physicalDelays_.resize(lanes_.size());
        sinkDelays_.resize(lanes_.size());externalDelays_.resize(lanes_.size());
        insertLatencies_.resize(lanes_.size());
        const auto allocate=[&](armix::dsp::StereoRetimeDelay& delay,int samples) {
            if(samples<0||samples>armix::dsp::StereoLatencyDelay::maximumSamples)return false;
            const auto need=static_cast<std::size_t>(samples)*2*sizeof(float);
            if(bytes>budget||need>budget-bytes)return false;
            bytes+=need;return delay.prepare(samples);
        };
        for(const auto i:renderOrder_) {
            const int own=latency(lanes_[i].id);
            if(own<0||own>armix::dsp::StereoLatencyDelay::maximumSamples||
               arrival[i]>armix::dsp::StereoLatencyDelay::maximumSamples-own) {
                error={DynamicGraphFault::overflow,lanes_[i].id};return false;
            }
            const auto dryBytes=static_cast<std::size_t>(own)*2*sizeof(float);
            if(bytes>budget||dryBytes>budget-bytes) {
                error={DynamicGraphFault::scratchBudget,lanes_[i].id};return false;
            }
            bytes+=dryBytes; // prepared VST bypass delay is part of PDC budget
            insertLatencies_[i]=own;
            output[i]=arrival[i]+own;
            if(independentChannels) {
                const auto& lane=lanes_[i];
                if(earliest[i]==unreached||lane.inputL>=0||lane.playerDeckId!=0)
                    earliest[i]=0;
                earliest[i]+=own;
            }
            for(std::size_t e=lanes_[i].first;e<lanes_[i].last;++e) {
                const auto destination=edges_[e].destination;
                arrival[destination]=std::max(arrival[destination],output[i]);
                if(independentChannels)
                    earliest[destination]=std::min(earliest[destination],earliest[i]);
            }
        }
        // Strict clients retain the original coincidence fence. Native live
        // ducking instead uses actual post-fader PCM from this callback in DAG
        // order; it adds neither program delay nor a previous-block key.
        // A latent source can trigger later (or earlier than a latent target).
        // Audio fan-in/output PDC below is identical in both modes.
        if(sidechainTiming==SidechainTimingPolicy::requireCoincidence)
        for(const auto i:renderOrder_){
            const auto& lane=lanes_[i];
            for(auto k=lane.keyFirst;k<lane.keyLast;++k){
                const auto source=postKeys_[k].laneIndex;
                if(output[source]!=arrival[i]||output[i]!=arrival[i]){
                    error={DynamicGraphFault::sidechainLatency,lane.id};return false;
                }
            }
        }
        LatencyPlanSummary summary;
        summary.pathLocal=independentChannels&&!alignMonitorOnly;
        summary.hasMonitor=monitor_!=notScheduled;
        summary.monitorPolicy=summary.hasMonitor&&independentChannels&&!alignMonitorOnly?
            MonitorLatencyPolicy::independent:monitorLatencyPolicy_;
        summary.mainBeforeAlignment=output[main_];
        if(summary.hasMonitor)summary.monitorBeforeAlignment=output[monitor_];
        const bool independentMain=mainTiming==MainLatencyPolicy::liveFirst &&
           (!summary.hasMonitor || monitorLatencyPolicy_==MonitorLatencyPolicy::independent) &&
           lanes_[main_].keyFirst==lanes_[main_].keyLast;
        const int mainTerminal=(independentMain||independentChannels)?summary.mainBeforeAlignment:
            std::max(summary.mainBeforeAlignment,summary.monitorBeforeAlignment);
        const bool independentMonitor=summary.hasMonitor &&
            mainTiming==MainLatencyPolicy::liveFirst &&
            monitorLatencyPolicy_==MonitorLatencyPolicy::independent &&
            lanes_[monitor_].keyFirst==lanes_[monitor_].keyLast;
        summary.mainIndependent=independentMain||independentChannels;
        summary.monitorIndependent=independentMonitor||(summary.hasMonitor&&independentChannels&&!alignMonitorOnly);
        std::vector<int> liveTargets;
        for(auto& timeline:sourceTimelines_)timeline.clear();
        summary.mainEarliestSamples=independentChannels?earliest[main_]:mainTerminal;
        if(independentMain&&arrival[main_]>0){
            const int earliest=prepareSinkTimelines(main_,arrival[main_],output,liveTargets,sourceTimelines_[0]);
            summary.mainEarliestSamples-=arrival[main_]-earliest;
        }
        for(const auto i:renderOrder_){
            if(lanes_[i].role==ChannelRole::input ||
               lanes_[i].role==ChannelRole::group ||
               lanes_[i].role==ChannelRole::fxReturn) {
                if(output[i]>summary.potentialDirectMaxSamples || summary.potentialDirectMaxTies==0) {
                    summary.potentialDirectMaxSamples=output[i];
                    summary.potentialDirectMaxChannel=lanes_[i].id;
                    summary.potentialDirectMaxTies=1;
                } else if(output[i]==summary.potentialDirectMaxSamples) {
                    ++summary.potentialDirectMaxTies;
                }
            }
        }
        // MAIN/MONITOR pins are reserved and cannot sum with direct taps.
        // Keep the MAIN/MONITOR timing policy and a separate common timeline
        // for direct taps, which can share pins and be repatched live.
        summary.monitorOutputSamples=!summary.hasMonitor?0:
            summary.monitorPolicy!=MonitorLatencyPolicy::aligned?
                summary.monitorBeforeAlignment:mainTerminal;
        summary.monitorEarliestSamples=summary.hasMonitor&&independentChannels&&!alignMonitorOnly?
            earliest[monitor_]:summary.monitorOutputSamples;
        if(independentMonitor&&arrival[monitor_]>0){
            const int earliest=prepareSinkTimelines(monitor_,arrival[monitor_],output,liveTargets,sourceTimelines_[1]);
            summary.monitorEarliestSamples-=arrival[monitor_]-earliest;
        }
        for(const auto i:renderOrder_) {
            const auto& lane=lanes_[i];
            if((lane.inputL>=0 || lane.playerDeckId!=0) &&
               !independentChannels&&!allocate(physicalDelays_[i],arrival[i])) {
                error={DynamicGraphFault::scratchBudget,lane.id};return false;
            }
            for(std::size_t e=lane.first;e<lane.last;++e){
                const auto destination=edges_[e].destination;
                const int target=!liveTargets.empty()&&liveTargets[e]>=0?liveTargets[e]:arrival[destination];
                // MONITOR-only alignment affects its immediate feeder edges.
                // A feeder already containing a spread cannot be corrected by
                // padding it as a unit; reject instead of falsely claiming alignment.
                if(alignMonitorOnly&&destination==monitor_&&earliest[i]!=output[i]){
                    error={DynamicGraphFault::invalidMonitorLatencyPolicy,lane.id};return false;
                }
                if((!independentChannels||(alignMonitorOnly&&destination==monitor_))&&
                   !allocate(edgeDelays_[e],target-output[i])) {
                    error={DynamicGraphFault::scratchBudget,lane.id};return false;
                }
            }
            if((i==main_||i==monitor_)&&!independentChannels&&!allocate(sinkDelays_[i],
                   (i==monitor_?summary.monitorOutputSamples:mainTerminal)-output[i])) {
                error={DynamicGraphFault::scratchBudget,lane.id};return false;
            }
            // Aligned clients prewarm every eligible tap for live repatching.
            // Independent taps leave the prepared delay empty.
            if(!independentTaps&&(lane.role==ChannelRole::input ||
                lane.role==ChannelRole::group ||
                lane.role==ChannelRole::fxReturn) &&
               !allocate(externalDelays_[i],summary.potentialDirectMaxSamples-output[i])) {
                error={DynamicGraphFault::scratchBudget,lane.id};return false;
            }
        }
        latencySamples_=mainTerminal;
        latencyPreparedBytes_=bytes;latencyBudget_=budget;
        summary.alignedSamples=mainTerminal;summary.valid=true;
        latencyPlan_=summary;return true;
    }
    int latencySamples() const noexcept {return latencySamples_;}

    // Optional CONTROL-only witness for a selected earliest/latest route.
    // Each contribution comes from the exact prepared rack or delay ring.
    struct LatencyStep final {
        ChannelId channel{};
        std::uint64_t edge=0;
        int fx=0,pdc=0;
        enum class Kind {rack,wire,terminal,direct} kind=Kind::rack;
    };
    struct PathDelay final {
        int fx=0,pdc=0;
        std::vector<LatencyStep> steps;
        int total() const noexcept {return fx+pdc;}
    };
    struct LatencyPath final {
        ChannelId destination{};
        ChannelRole role{};
        bool direct=false;
        PathDelay earliest{},latest{};
    };
    // CONTROL only. Walk the admitted routes using the existing prepared
    // rings. Reference is the selected strip immediately before its rack.
    std::vector<LatencyPath> latencyPaths(ChannelId source,bool detailed=false) const {
        const auto found=controlIndex_.find(source.value);
        if(!latencyPlan_.valid||retimePending()||found==controlIndex_.end()||
           !channelScheduled(source))return {};
        struct Arrival {bool present=false;PathDelay first{},last{};};
        std::vector<Arrival> arrivals(lanes_.size());
        std::vector<LatencyPath> paths;
        arrivals[found->second].present=true;
        const auto delay=[](const auto& rings,std::size_t i){
            return static_cast<int>(rings[i].samples());
        };
        for(const auto i:renderOrder_){
            auto a=arrivals[i];
            if(!a.present)continue;
            const auto& lane=lanes_[i];
            if(Word::decode(channelTargets_[i].state.load(std::memory_order_acquire)).mute)continue;
            const auto extend=[detailed](PathDelay value,LatencyStep step){
                value.fx+=step.fx;value.pdc+=step.pdc;
                if(detailed)value.steps.push_back(step);
                return value;
            };
            const LatencyStep rack{lane.id,0,insertLatencies_[i],0,LatencyStep::Kind::rack};
            a.first=extend(std::move(a.first),rack);a.last=extend(std::move(a.last),rack);
            if(i==main_||i==monitor_||i!=found->second){
                const LatencyStep pad{lane.id,0,0,delay(sinkDelays_,i),LatencyStep::Kind::terminal};
                paths.push_back({lane.id,lane.role,false,extend(a.first,pad),extend(a.last,pad)});
            }
            const auto direct=appliedExternalOutput(lane.id);
            if(direct.first>=0&&direct==externalOutput(lane.id)){
                const LatencyStep pad{lane.id,0,0,delay(externalDelays_,i),LatencyStep::Kind::direct};
                paths.push_back({lane.id,lane.role,true,extend(a.first,pad),extend(a.last,pad)});
            }
            for(auto e=lane.first;e<lane.last;++e){
                if(!sendTargets_[e].enabled.load(std::memory_order_acquire)||
                   sendTargets_[e].gain.load(std::memory_order_acquire)<=0.f)continue;
                const LatencyStep pad{lanes_[edges_[e].destination].id,edges_[e].id,0,
                    delay(edgeDelays_,e),LatencyStep::Kind::wire};
                const auto first=extend(a.first,pad),last=extend(a.last,pad);
                auto& target=arrivals[edges_[e].destination];
                if(!target.present||first.total()<target.first.total())target.first=first;
                if(!target.present||last.total()>target.last.total())target.last=last;
                target.present=true;
            }
        }
        return paths;
    }

    struct ContinuityPlan final {
        struct LaneCarry final { std::size_t next,prior; bool freshSourcePath=false; };
        std::vector<LaneCarry> lanes;
        std::vector<std::pair<std::size_t,std::size_t>> edges; // new, old
        std::vector<std::size_t> retiringEdges; // old indices, CONTROL only
        int retimeWarmup=0,retimeFrames=0;
        std::size_t retainedDelayBytes=0;
        bool changedDelay=false;
        ChannelId rackJoin{}; // exact lane to de-click after continuity proof
        ChannelId rackMoveDestination{}; // optional second exact lane
        ChannelId sourceJoin{}; // retain the prepared source of this lane
    };
    // CONTROL: ordinary live edits still require identical surviving PDC.
    // The explicit runtime latency-recovery transaction may retime only the
    // same scheduled topology. Aligned modes retain their monotonic
    // floor. A truly independent plan may shorten a single insert
    // timeline only when every graph delay ring is unchanged.
    // Never inherit a half-adopted transition.
    bool prepareContinuity(const DynamicPreparedMixerBlock& old,ChannelId removed,
                           ContinuityPlan& plan,bool dormantRosterEdit=false,bool wireAddition=false,bool wireRemoval=false,
                           bool runtimeLatencyRetime=false,ChannelId sourceEdit={},
                           ChannelId rackMoveSource={},ChannelId rackMoveDestination={}) {
        const bool wireEdit=wireAddition||wireRemoval;
        const bool rackTransfer=rackMoveSource.value&&rackMoveDestination.value;
        if(rackTransfer&&(removed.value||dormantRosterEdit||wireEdit||runtimeLatencyRetime||sourceEdit.value||
           !controlIndex_.contains(rackMoveSource.value)||!controlIndex_.contains(rackMoveDestination.value)))
            return false;
        const auto movedRack=[&](ChannelId id){return id==rackMoveSource||id==rackMoveDestination;};
        if(rackTransfer){
            // Freeze the scheduling order of unrelated strips; a previously
            // silent transfer endpoint may join/leave its old audible schedule.
            std::vector<ChannelId> priorOrder,nextOrder;
            for(auto i:old.renderOrder_)if(!movedRack(old.lanes_[i].id))priorOrder.push_back(old.lanes_[i].id);
            for(auto i:renderOrder_)if(!movedRack(lanes_[i].id))nextOrder.push_back(lanes_[i].id);
            if(priorOrder!=nextOrder)return false;
        }
        std::vector<unsigned char> sourceActivation; // CONTROL only
        if(sourceEdit.value){
            if(removed.value||dormantRosterEdit||wireEdit||runtimeLatencyRetime||
               !controlIndex_.contains(sourceEdit.value)||!old.controlIndex_.contains(sourceEdit.value))
                return false;
            const auto sourceIndex=controlIndex_.at(sourceEdit.value);
            const bool wakingSource=!old.channelScheduled(sourceEdit)&&channelScheduled(sourceEdit);
            sourceActivation.resize(lanes_.size());
            // The only new scheduled lanes may be the selected Input and
            // its previously silent downstream audio dependencies. Keep
            // the complete old order as a subsequence, to preserve sums.
            if(wakingSource)sourceActivation[sourceIndex]=1;
            std::size_t k=0;
            for(const auto i:renderOrder_){
                if(sourceActivation[i]&&!old.channelScheduled(lanes_[i].id)){
                    for(auto e=lanes_[i].first;e<lanes_[i].last;++e)
                        if(lanes_[edges_[e].destination].enabled)
                            sourceActivation[edges_[e].destination]=1;
                    continue;
                }
                sourceActivation[i]=0; // reached a previously active lane
                if(k>=old.renderOrder_.size()||lanes_[i].id!=old.lanes_[old.renderOrder_[k++]].id)
                    return false;
            }
            if(k!=old.renderOrder_.size()||sourceTimelines_!=old.sourceTimelines_)return false;
            plan.sourceJoin=sourceEdit;
        }
        const bool localRetime=runtimeLatencyRetime&&latencyPlan_.pathLocal&&old.latencyPlan_.pathLocal;
        const bool decreasesFloor=latencySamples_<old.latencySamples_||
            latencyPlan_.mainEarliestSamples<old.latencyPlan_.mainEarliestSamples||
            latencyPlan_.monitorOutputSamples<old.latencyPlan_.monitorOutputSamples||
            latencyPlan_.monitorEarliestSamples<old.latencyPlan_.monitorEarliestSamples||
            latencyPlan_.potentialDirectMaxSamples<old.latencyPlan_.potentialDirectMaxSamples;
        if(old.retimePending()||(runtimeLatencyRetime&&(removed.value||dormantRosterEdit||wireEdit||
           (!localRetime&&decreasesFloor)||renderOrder_.size()!=old.renderOrder_.size())))return false;
        if(wireEdit&&(removed.value||dormantRosterEdit||(wireAddition&&wireRemoval)||renderOrder_.size()!=old.renderOrder_.size()))return false;
        if(wireEdit)for(std::size_t i=0;i<old.lanes_.size();++i)
            if(Word::decode(old.channelTargets_[i].state.load(std::memory_order_acquire)).solo)return false;
        if(capacity_!=old.capacity_||physicalInputs_!=old.physicalInputs_||
           mainMonoAfterFx_!=old.mainMonoAfterFx_||
           monitorLatencyPolicy_!=old.monitorLatencyPolicy_||
           alignLiveMonitor_!=old.alignLiveMonitor_||
           (!runtimeLatencyRetime&&latencySamples_!=old.latencySamples_)||
           lanes_.size()+(removed.value?1u:0u)!=old.lanes_.size()+(dormantRosterEdit&&!removed.value?1u:0u))return false;
        // A silent descriptor can change Kahn's tie-breaking through its
        // default MAIN edge even though it has no scheduled PCM. Prove the
        // same scheduled lane set, edges, keys and delays below, then reuse
        // the previous audible order (including floating-point summation).
        if(dormantRosterEdit&&renderOrder_.size()!=old.renderOrder_.size())return false;
        // A live track retirement may keep independent MONITOR and secondary
        // clocks armed ONLY when every surviving scheduled dependency, delay
        // and processing order is unchanged. A downstream dormancy change
        // or a changed post-fader key requires the ordinary gated edit.
        const bool activeRemoval=removed.value&&!dormantRosterEdit;
        if(activeRemoval&&(!old.channelScheduled(removed)||
           renderOrder_.size()+1!=old.renderOrder_.size()))return false;
        if(removed.value){
            const auto found=old.controlIndex_.find(removed.value);
            if(found==old.controlIndex_.end()||controlIndex_.contains(removed.value))return false;
            if(dormantRosterEdit){
                const auto& retired=old.lanes_[found->second];
                if(old.channelScheduled(removed)||retired.inputL>=0||retired.playerDeckId||
                   (retired.role!=ChannelRole::input&&retired.role!=ChannelRole::group)||
                   Word::decode(old.channelTargets_[found->second].state.load()).solo)return false;
            }
            for(std::size_t i=0;i<old.lanes_.size();++i)
                if(Word::decode(old.channelTargets_[i].state.load(std::memory_order_acquire)).solo)
                    return false;
        }
        const auto delayEqual=[&](const auto& a,std::size_t i,const auto& b,std::size_t j){
            if(i>=a.size()||j>=b.size())return false;
            if(a[i].samples()==b[j].samples())return true;
            if(!runtimeLatencyRetime||localRetime)return false;
            // Account for the retained old ring in the same graph budget.
            const auto need=b[j].samples()*2*sizeof(float);
            if(latencyPreparedBytes_>latencyBudget_||
               plan.retainedDelayBytes>latencyBudget_-latencyPreparedBytes_||
               need>latencyBudget_-latencyPreparedBytes_-plan.retainedDelayBytes)return false;
            plan.retainedDelayBytes+=need;
            plan.changedDelay=true;
            plan.retimeWarmup=std::max(plan.retimeWarmup,static_cast<int>(a[i].samples()));
            return true;
        };
        for(std::size_t i=0;i<lanes_.size();++i){
            const auto& n=lanes_[i];const auto found=old.controlIndex_.find(n.id.value);
            if(found==old.controlIndex_.end()){
                if(!dormantRosterEdit||removed.value||channelScheduled(n.id)||n.inputL>=0||n.playerDeckId||
                   (n.role!=ChannelRole::input&&n.role!=ChannelRole::group)||
                   n.first!=n.last||n.keyFirst!=n.keyLast||
                   Word::decode(channelTargets_[i].state.load()).solo)return false;
                continue;
            }
            const auto j=found->second;const auto& o=old.lanes_[j];
            const bool wasScheduled=old.channelScheduled(n.id),nowScheduled=channelScheduled(n.id);
            if(localRetime&&wasScheduled&&nowScheduled&&insertLatencies_[i]!=old.insertLatencies_[j]){
                // A vendor replacement retires exactly one rack owner.
                // De-click only its contribution, before any PRE/POST tap.
                if(plan.rackJoin.value)return false;
                plan.rackJoin=n.id;
            }
            const bool changingSource=sourceEdit.value&&sourceEdit==n.id;
            const bool waking=sourceEdit.value&&sourceActivation[i];
            // A single strip may replace a prepared deck source with capture
            // (or vice versa). Both already supply device-rate stereo blocks;
            // permit the handoff only under the same order/PDC/ring proof.
            if(changingSource&&(n.role!=ChannelRole::input||
               (!waking&&wasScheduled!=nowScheduled)))return false;
            if(n.role!=o.role||n.format!=o.format||
               (!changingSource&&(n.monoPan!=o.monoPan||n.inputStereo!=o.inputStereo||n.playerDeckId!=o.playerDeckId||
                   (n.inputL>=0)!=(o.inputL>=0)))||
               ((wireEdit||runtimeLatencyRetime||sourceEdit.value)&&n.enabled!=o.enabled))return false;
            if(waking){
                // A fresh dependency has no prior PCM, insert or independent
                // source. Do not activate sidechain dependencies here.
                const auto nextWord=channelTargets_[i].state.load();
                const auto oldWord=old.channelTargets_[j].state.load();
                const auto newMix=Word::decode(nextWord),oldMix=Word::decode(oldWord);
                if(wasScheduled||!nowScheduled||o.inputL>=0||o.playerDeckId||
                   (changingSource?(n.inputL<0&&!n.playerDeckId):(n.inputL>=0||n.playerDeckId||
                    (n.role!=ChannelRole::group&&n.role!=ChannelRole::fxReturn)))||
                   !n.enabled||o.first!=o.last||insertLatencies_[i]||old.insertLatencies_[j]||
                   n.keyFirst!=n.keyLast||o.keyFirst!=o.keyLast||
                   !postKeyPublish_[i].empty()||!old.postKeyPublish_[j].empty()||
                   newMix.mute!=oldMix.mute||newMix.solo!=oldMix.solo||
                   (!changingSource&&nextWord!=oldWord)||
                   channelTargets_[i].inputGain.load()!=old.channelTargets_[j].inputGain.load()||
               channelTargets_[i].polarityInverted.load()!=old.channelTargets_[j].polarityInverted.load()||
                   channelTargets_[i].wireSumGain.load()!=old.channelTargets_[j].wireSumGain.load())return false;
                plan.lanes.push_back({i,j,true});
                externalTargets_[i].store(old.externalTargets_[j].load(std::memory_order_acquire));
                continue;
            }
            if(sourceEdit.value&&wasScheduled&&initialAudible_[i]!=old.initialAudible_[j])
                return false; // a newly reachable SOLO closure must not change a healthy lane

            if(rackTransfer){
                if(insertLatencies_[i]!=old.insertLatencies_[j]||
                   n.keyLast-n.keyFirst!=o.keyLast-o.keyFirst)return false;
                for(std::size_t k=0;k<n.keyLast-n.keyFirst;++k)
                    if(postKeys_[n.keyFirst+k].id!=old.postKeys_[o.keyFirst+k].id)return false;
                if(wasScheduled!=nowScheduled){
                    if(!movedRack(n.id)||n.inputL>=0||n.playerDeckId||insertLatencies_[i]||
                       n.keyFirst!=n.keyLast||o.keyFirst!=o.keyLast||
                       !postKeyPublish_[i].empty()||!old.postKeyPublish_[j].empty())return false;
                    externalTargets_[i].store(old.externalTargets_[j].load(std::memory_order_acquire));
                    continue;
                }
            }
            // A fresh zero-latency Compressor may activate an unpatched
            // dormant lane. It has no physical/player input or prior history.
            // A downstream lane which becomes dormant has no physical/player
            // source or FX by compiler construction. Its removed contribution
            // has drained before publication; no live processor tail is lost.
            if(dormantRosterEdit||activeRemoval||wireEdit||runtimeLatencyRetime||sourceEdit.value){
                if(wasScheduled!=nowScheduled||n.keyLast-n.keyFirst!=o.keyLast-o.keyFirst)return false;
                for(std::size_t k=0;k<n.keyLast-n.keyFirst;++k)
                    if(postKeys_[n.keyFirst+k].id!=old.postKeys_[o.keyFirst+k].id)return false;
            }
            if(!wasScheduled&&nowScheduled&&!removed.value&&n.inputL<0&&!n.playerDeckId)continue;
            if(wasScheduled&&!nowScheduled&&removed.value&&n.inputL<0&&!n.playerDeckId)continue;
            if(wasScheduled!=nowScheduled||
               !delayEqual(physicalDelays_,i,old.physicalDelays_,j)||
               !delayEqual(sinkDelays_,i,old.sinkDelays_,j)||
               !delayEqual(externalDelays_,i,old.externalDelays_,j))return false;
            if(changingSource&&o.inputL>=0&&
               old.sourceAppliedTargets_[j].load(std::memory_order_acquire)!=old.sourceTargets_[j].load())
                return false; // do not supersede an in-flight source change
            if(n.inputL>=0&&!changingSource) {
                const auto previous=old.sourceTargets_[j].load();
                if(static_cast<std::uint32_t>(sourceTargets_[i].load())!=
                   static_cast<std::uint32_t>(previous))return false;
                if((runtimeLatencyRetime||wireEdit) &&
                   (hasSelectiveSinkTimelines()||old.hasSelectiveSinkTimelines()) &&
                   old.sourceAppliedTargets_[j].load(std::memory_order_acquire)!=previous)return false;
                sourceTargets_[i].store(previous);
            }
            const auto nextWord=channelTargets_[i].state.load();
            const auto oldWord=old.channelTargets_[j].state.load();
            const auto nextMix=Word::decode(nextWord),oldMix=Word::decode(oldWord);
            // Mono source pan coefficients may legitimately change only on
            // the selected lane. Preserve its previous applied gain slew.
            if((nextWord!=oldWord&&(!changingSource||n.monoPan==o.monoPan||
                nextMix.mute!=oldMix.mute||nextMix.solo!=oldMix.solo))||
               channelTargets_[i].inputGain.load()!=old.channelTargets_[j].inputGain.load()||
               channelTargets_[i].polarityInverted.load()!=old.channelTargets_[j].polarityInverted.load()||
               channelTargets_[i].wireSumGain.load()!=old.channelTargets_[j].wireSumGain.load())return false;
            std::size_t survivingEdges=0;
            for(std::size_t k=o.first;k<o.last;++k)
                if(old.lanes_[old.edges_[k].destination].id!=removed)++survivingEdges;
            if(wireAddition?n.last-n.first<survivingEdges:
               wireRemoval?n.last-n.first>survivingEdges:n.last-n.first!=survivingEdges)return false;
            std::size_t matchedEdges=0;
            plan.lanes.push_back({i,j});
            externalTargets_[i].store(old.externalTargets_[j].load(std::memory_order_acquire));
            for(std::size_t e=n.first;e<n.last;++e){
                const auto& edge=edges_[e];
                const auto prior=std::find_if(old.edges_.begin()+o.first,old.edges_.begin()+o.last,
                    [&](const Edge& x){return x.id==edge.id&&
                        old.lanes_[x.destination].id==lanes_[edge.destination].id;});
                if(prior==old.edges_.begin()+o.last){
                    if(!wireAddition||edge.primary)return false;
                    // New SEND starts silent; its own 64-sample slew and
                    // zero-initialized delay run in the existing renderer.
                    sendTargets_[e].applied.reset(0.f);
                    continue;
                }
                ++matchedEdges;
                const auto k=static_cast<std::size_t>(prior-old.edges_.begin());
                if(edge.pre!=prior->pre||edge.primary!=prior->primary||
                   edge.panL!=prior->panL||edge.panR!=prior->panR||
                   sendTargets_[e].gain.load()!=old.sendTargets_[k].gain.load()||
                   sendTargets_[e].enabled.load()!=old.sendTargets_[k].enabled.load()||
                   !delayEqual(edgeDelays_,e,old.edgeDelays_,k))return false;
                plan.edges.emplace_back(e,k);
            }
            if(wireAddition&&matchedEdges!=survivingEdges)return false;
            if(wireRemoval){
                if(matchedEdges!=n.last-n.first)return false;
                for(auto k=o.first;k<o.last;++k){
                    const auto& prior=old.edges_[k];
                    const auto retained=std::find_if(edges_.begin()+n.first,edges_.begin()+n.last,
                        [&](const Edge& x){return x.id==prior.id&&
                            lanes_[x.destination].id==old.lanes_[prior.destination].id;});
                    if(retained==edges_.begin()+n.last){
                        if(prior.primary)return false;
                        plan.retiringEdges.push_back(k);
                    }
                }
            }
        }
        if(runtimeLatencyRetime){
            // No hidden accumulation-order or sidechain change at retime.
            for(std::size_t k=0;k<renderOrder_.size();++k)
                if(lanes_[renderOrder_[k]].id!=old.lanes_[old.renderOrder_[k]].id)return false;
            if(plan.changedDelay){
                // All rings fill on the old timeline, fade over a common
                // 64-sample interval, then drain transitional PCM through
                // downstream PDC before the recovered vendor is unmuted.
                plan.retimeFrames=plan.retimeWarmup+armix::dsp::StereoRetimeDelay::fadeFrames+
                    latencyPlan_.maxOutputSamples();
                retimePending_=std::make_unique<std::atomic<bool>>(true);
            }
        }else if(wireEdit){
            // Preserve audible accumulation order only if every new edge
            // respects it. Post-fader key identities were verified above.
            std::vector<std::size_t> position(lanes_.size(),lanes_.size());
            for(std::size_t k=0;k<old.renderOrder_.size();++k){
                const auto i=controlIndex_.at(old.lanes_[old.renderOrder_[k]].id.value);
                position[i]=k;renderOrder_[k]=i;
            }
            for(auto i:renderOrder_)for(auto e=lanes_[i].first;e<lanes_[i].last;++e)
                if(position[i]>=position[edges_[e].destination])return false;
        }else if(dormantRosterEdit){
            // All scheduled dependencies are already proven equivalent.
            // Scratch slots and delay state are lane-indexed, not tied to
            // this ordering; only the callback execution order is restored.
            for(std::size_t k=0;k<renderOrder_.size();++k){
                const auto id=old.lanes_[old.renderOrder_[k]].id;
                renderOrder_[k]=controlIndex_.at(id.value);
            }
        }else if(activeRemoval){
            // The old execution order minus the fully faded track is still
            // a valid topological order: surviving edges and keys matched.
            // Avoid reordering floating-point accumulation of unaffected PCM.
            std::size_t k=0;
            for(const auto index:old.renderOrder_){
                const auto id=old.lanes_[index].id;
                if(id==removed)continue;
                if(k>=renderOrder_.size())return false;
                renderOrder_[k++]=controlIndex_.at(id.value);
            }
            if(k!=renderOrder_.size())return false;
        }
        return true;
    }
    // AUDIO only, once, under the existing render permit. Transfer ring
    // ownership by swap (no sample copies, allocations or destruction).
    void adoptContinuity(DynamicPreparedMixerBlock& old,const ContinuityPlan& plan) noexcept {
        for(const auto& [i,j,freshSourcePath]:plan.lanes){
            auto& n=channelTargets_[i];auto& o=old.channelTargets_[j];
            n.appliedL=o.appliedL;n.appliedR=o.appliedR;n.gate=o.gate;
            n.inputApplied=o.inputApplied;n.wireSumApplied=o.wireSumApplied;
            n.auxExtLimiter=o.auxExtLimiter;
            n.retireGain=o.retireGain;n.retireGoal=o.retireGoal;n.retireStep=o.retireStep;
            n.retireRemaining=o.retireRemaining;n.retireDuration=o.retireDuration;
            n.postFxL=o.postFxL;n.postFxR=o.postFxR;
            n.joinL=o.joinL;n.joinR=o.joinR;n.joinRemaining=o.joinRemaining;
            const bool changingSource=plan.sourceJoin.value&&lanes_[i].id==plan.sourceJoin;
            if(changingSource||(plan.rackJoin.value&&lanes_[i].id==plan.rackJoin)||
               (plan.rackMoveDestination.value&&lanes_[i].id==plan.rackMoveDestination)){
                n.joinL=o.postFxL;n.joinR=o.postFxR;
                n.joinRemaining=armix::dsp::RealtimeSlew64::samples;
            }
            if(!changingSource){
                sourceFades_[i]=old.sourceFades_[j];
                sourceBlockTargets_[i]=old.sourceBlockTargets_[j];
                sourceAppliedTargets_[i].store(old.sourceAppliedTargets_[j].load(std::memory_order_acquire),
                                               std::memory_order_release);
            }
            externalFades_[i]=old.externalFades_[j];
            if(i==monitor_&&j==old.monitor_)monitorReturnRemaining_=old.monitorReturnRemaining_;
            // Retain the last coherent audio plan if the first callback of
            // this replacement overlaps a new CONTROL batch.
            externalBlockTargets_[i]=old.externalBlockTargets_[j];
            externalAppliedTargets_[i].store(old.externalAppliedTargets_[j].load(std::memory_order_acquire),
                                             std::memory_order_release);
            if(!freshSourcePath){
                physicalDelays_[i].adoptHistory(old.physicalDelays_[j],plan.retimeWarmup);
                sinkDelays_[i].adoptHistory(old.sinkDelays_[j],plan.retimeWarmup);
                externalDelays_[i].adoptHistory(old.externalDelays_[j],plan.retimeWarmup);
            }
        }
        for(const auto& [i,j]:plan.edges){
            sendTargets_[i].applied=old.sendTargets_[j].applied;
            edgeDelays_[i].adoptHistory(old.edgeDelays_[j],plan.retimeWarmup);
        }
        retimeRemaining_=plan.retimeFrames;
    }
    // CONTROL owns the request generation. AUDIO acknowledges only after
    // this exact request's gain reaches zero and its own delay ring drains.
    std::uint64_t beginWireRetirement(std::span<const std::size_t> edges) noexcept {
        if(edges.empty()||wireRetireSequence_==std::numeric_limits<std::uint64_t>::max())return 0;
        for(auto e:edges)if(e>=edges_.size()||edges_[e].primary||
            sendTargets_[e].retireRequest.load(std::memory_order_acquire))return 0;
        const auto ticket=++wireRetireSequence_;
        for(auto e:edges)sendTargets_[e].retireRequest.store(ticket,std::memory_order_release);
        return ticket;
    }
    bool wireRetirementComplete(std::span<const std::size_t> edges,std::uint64_t ticket) const noexcept {
        if(!ticket)return false;
        for(auto e:edges)if(sendTargets_[e].retireReceipt.load(std::memory_order_acquire)!=ticket)return false;
        return true;
    }
    void cancelWireRetirement(std::span<const std::size_t> edges) noexcept {
        for(auto e:edges)sendTargets_[e].retireRequest.store(0,std::memory_order_release);
    }
    bool beginRetirement(ChannelId id,int frames) noexcept {
        const auto it=controlIndex_.find(id.value);
        if(it==controlIndex_.end()||frames<1||frames>4096)return false;
        auto& t=channelTargets_[it->second];
        if(t.retireRequest.load(std::memory_order_acquire)||
           channelRetireSequence_==(std::numeric_limits<std::uint64_t>::max()>>13))return false;
        const auto ticket=(++channelRetireSequence_<<13)|static_cast<std::uint64_t>(frames);
        t.retireRequest.store(ticket,std::memory_order_release);return true;
    }
    bool retirementComplete(ChannelId id) const noexcept {
        const auto it=controlIndex_.find(id.value);
        if(it==controlIndex_.end())return false;
        const auto& t=channelTargets_[it->second];
        const auto request=t.retireRequest.load(std::memory_order_acquire);
        return request&&t.retireReceipt.load(std::memory_order_acquire)==request;
    }
    void cancelRetirement(ChannelId id) noexcept {
        const auto it=controlIndex_.find(id.value);
        if(it!=controlIndex_.end())channelTargets_[it->second].retireRequest.store(0,std::memory_order_release);
    }


    // Control thread only. Rejection leaves the previous prepared object
    // byte-for-byte usable; caller must publish with epoch/revision MUTE/ACK.
    static bool compile(const DynamicChannelRoster& roster,
                        const DynamicGraphRequest& req,
                        DynamicPreparedMixerBlock& destination,
                        DynamicGraphError& error) {
        error={};
        if(req.maxFrames<=0 || req.maxFrames>8192) {
            error.fault=DynamicGraphFault::invalidFrameCapacity;return false;
        }
        if(req.physicalInputs<0 || req.physicalInputs>256) {
            error.fault=DynamicGraphFault::invalidPhysicalCount;return false;
        }
        if(!validMonitorLatencyPolicy(req.monitorLatencyPolicy)){
            error.fault=DynamicGraphFault::invalidMonitorLatencyPolicy;return false;
        }
        DynamicPreparedMixerBlock next;
        next.monitorLatencyPolicy_=req.monitorLatencyPolicy;
        next.alignLiveMonitor_=req.alignLiveMonitor;
        next.capacity_=req.maxFrames;
        next.physicalInputs_=req.physicalInputs;
        const auto& rows=roster.channels();
        next.lanes_.reserve(rows.size());
        std::unordered_map<std::uint64_t,std::size_t> byId;
        byId.reserve(rows.size());
        std::size_t main=notScheduled,monitor=notScheduled;
        for(std::size_t i=0;i<rows.size();++i) {
            const auto& row=rows[i];
            if(row.id.value==0 || !std::isfinite(row.faderLinear) ||
               row.faderLinear<0.f || row.faderLinear>4.f ||
               !std::isfinite(row.inputGainLinear) || row.inputGainLinear<0.f ||
               row.inputGainLinear>16.f ||
               (row.role!=ChannelRole::input && (row.inputGainLinear!=1.f||row.polarityInverted)) ||
               !std::isfinite(row.wireSumGainLinear) || row.wireSumGainLinear<0.f || row.wireSumGainLinear>2.f ||
               ((row.role!=ChannelRole::input && row.role!=ChannelRole::group && row.role!=ChannelRole::fxReturn) && row.wireSumGainLinear!=1.f) ||
               !std::isfinite(row.pan) || row.pan< -1.f || row.pan>1.f ||
               (row.format!=ProcessingFormat::mono &&
                row.format!=ProcessingFormat::stereo) ||
               !byId.emplace(row.id.value,i).second) {
                error={DynamicGraphFault::invalidChannel,row.id};return false;
            }
            if(row.role==ChannelRole::main) {
                if(main!=notScheduled) {
                    error={DynamicGraphFault::multipleMasters,row.id};return false;
                }
                main=i;
            } else if(row.role==ChannelRole::monitor) {
                if(monitor!=notScheduled) {
                    error={DynamicGraphFault::multipleMonitors,row.id};return false;
                }
                monitor=i;
            } else if(row.role!=ChannelRole::input &&
                      row.role!=ChannelRole::fxReturn &&
                      row.role!=ChannelRole::group) {
                error={DynamicGraphFault::invalidChannel,row.id};return false;
            }
            Lane lane;
            lane.id=row.id;lane.format=row.format;lane.role=row.role;
            lane.enabled=true; // keep prepared FX/tail alive across MUTE/SOLO
            lane.monoPan=row.format==ProcessingFormat::mono;
            next.lanes_.push_back(lane);
        }
        if(main==notScheduled){error.fault=DynamicGraphFault::noMaster;return false;}
        next.main_=main;
        next.monitor_=monitor;
        if(monitor==notScheduled && req.monitorLatencyPolicy!=MonitorLatencyPolicy::aligned){
            error.fault=DynamicGraphFault::invalidMonitorLatencyPolicy;return false;
        }
        next.mainMonoAfterFx_=req.mainMonoAfterFx;
        for(const auto& patch:req.sources) {
            const auto it=byId.find(patch.id.value);
            if(it==byId.end()){error={DynamicGraphFault::missingSource,patch.id};return false;}
            auto& lane=next.lanes_[it->second];
            if(lane.role!=ChannelRole::input || lane.inputL!=-1 ||
               lane.playerDeckId!=0 || !validSourcePatch(req,patch)) {
                error={DynamicGraphFault::invalidSource,patch.id};return false;
            }
            if(patch.kind==DynamicSourceKind::physical) {
                lane.inputL=patch.inputL;lane.inputR=patch.inputR;
            } else {
                lane.playerDeckId=patch.deckId;
            }
            lane.inputStereo=patch.stereo;
            // The channel SOURCE and the INSERT PROCESSING FORMAT are
            // independent. Mono mic -> stereo VST still retains mono PAN.
            if(!patch.stereo)lane.monoPan=true;
        }
        for(std::size_t i=0;i<rows.size();++i) {
            const auto gains=coefficients(next.lanes_[i].monoPan,
                                          rows[i].faderLinear,rows[i].pan);
            next.lanes_[i].gainL=gains.left;
            next.lanes_[i].gainR=gains.right;
        }

        // Stable-ID edges are resolved exactly ONCE; all runtime references
        // are dense ordinals in a CSR adjacency schedule (no RT hash lookups).
        std::vector<std::vector<Edge>> outgoing(rows.size());
        std::vector<std::vector<std::size_t>> parents(rows.size());
        std::vector<std::size_t> indegree(rows.size(),0);
        for(std::size_t i=0;i<rows.size();++i) {
            for(const auto& send:rows[i].sends) {
                const auto it=byId.find(send.destination.value);
                if(it==byId.end() || !std::isfinite(send.gain) ||
                   send.gain<0.f || send.gain>4.f) {
                    error={DynamicGraphFault::invalidSendDestination,rows[i].id};return false;
                }
                const auto to=it->second;
                if(i==main) {error={DynamicGraphFault::mainFeedback,rows[i].id};return false;}
                if(i==monitor) {error={DynamicGraphFault::monitorFeedback,rows[i].id};return false;}
                if(to==i) {error={DynamicGraphFault::cycle,rows[i].id};return false;}
                // WIRE-first MVP admits ONE audible edge per ordered pair.
                // A legacy PRE + POST pair is still duplicate dry PCM,
                // even when the tap flag differs. Reject before publication.
                const bool duplicate=std::any_of(
                    outgoing[i].begin(),outgoing[i].end(),
                    [&](const Edge& existing) {
                        return existing.destination==to;
                    });
                if(duplicate) {
                    error={DynamicGraphFault::duplicateSend,rows[i].id};
                    return false;
                }
                if(!std::isfinite(send.pan)||send.pan< -1.f||send.pan>1.f){
                    error={DynamicGraphFault::invalidSendDestination,rows[i].id};
                    return false;
                }
                const bool monoPre=rows[i].format==ProcessingFormat::mono && send.preFader;
                const float gl=monoPre?std::sqrt(.5f*(1.f-send.pan)):
                    (send.pan>0.f?1.f-send.pan:1.f);
                const float gr=monoPre?std::sqrt(.5f*(1.f+send.pan)):
                    (send.pan<0.f?1.f+send.pan:1.f);
                if(send.primaryOutput&&!send.enabled){
                    error={DynamicGraphFault::invalidSendDestination,rows[i].id};return false;
                }
                outgoing[i].push_back({to,send.edgeId,gl,gr,send.gain,send.preFader,
                                       send.primaryOutput,send.enabled});
                parents[to].push_back(i);
                ++indegree[to];
            }
        }
        // Sidechain order constraints share the audio DAG's cycle check but
        // never enter the audible CSR, solo closure, gain or send fan-out.
        std::vector<std::vector<std::size_t>> sideTo(rows.size()),sideFrom(rows.size());
        for(const auto& dep:req.postFaderSidechains){
            const auto s=byId.find(dep.source.value),t=byId.find(dep.target.value);
            if(s==byId.end()||t==byId.end()||s->second==t->second){
                error={DynamicGraphFault::invalidSidechain,dep.target};return false;
            }
            auto& sources=sideFrom[t->second];
            if(std::find(sources.begin(),sources.end(),s->second)!=sources.end()||
               sources.size()>=8*armix::builtin_fx::AutoDuckerCore::maxSources){
                error={DynamicGraphFault::invalidSidechain,dep.target};return false;
            }
            sources.push_back(s->second);sideTo[s->second].push_back(t->second);
            ++indegree[t->second];
        }
        // Kahn compile O(V+E), no per-callback DAG sort or send scan.
        std::deque<std::size_t> queue;
        for(std::size_t i=0;i<rows.size();++i)
            if(indegree[i]==0)queue.push_back(i);
        std::vector<std::size_t> order;
        order.reserve(rows.size());
        while(!queue.empty()) {
            const auto i=queue.front();queue.pop_front();
            order.push_back(i);
            for(const auto& edge:outgoing[i])
                if(--indegree[edge.destination]==0)queue.push_back(edge.destination);
            for(const auto target:sideTo[i])if(--indegree[target]==0)queue.push_back(target);
        }
        if(order.size()!=rows.size()){
            error.fault=DynamicGraphFault::cycle;return false;
        }
        // Solo closure: include source ancestors and downstream descendants;
        // preserve MUTE supremacy. Everything else must remain silent.
        std::vector<unsigned char> solos(rows.size(),0);
        bool anySolo=false;
        for(std::size_t i=0;i<rows.size();++i)
            if(rows[i].solo && !rows[i].mute){solos[i]=1;anySolo=true;}
        if(anySolo) {
            for(auto k=order.rbegin();k!=order.rend();++k)
                for(const auto& edge:outgoing[*k])
                    if(solos[edge.destination])solos[*k]=1;
            // Forward closure MUST start from original solos, not upstream
            // ancestors (those may feed other unrelated downstream paths).
            std::vector<unsigned char> forward(rows.size(),0);
            for(std::size_t i=0;i<rows.size();++i)
                if(rows[i].solo && !rows[i].mute)forward[i]=1;
            for(const auto i:order)
                if(forward[i])
                    for(const auto& edge:outgoing[i])forward[edge.destination]=1;
            for(std::size_t i=0;i<rows.size();++i)
                solos[i]=static_cast<unsigned char>(solos[i]||forward[i]);
        }
        next.initialAudible_.resize(rows.size());
        for(std::size_t i=0;i<rows.size();++i)
            next.initialAudible_[i]=static_cast<unsigned char>(
                !rows[i].mute && (!anySolo||solos[i]!=0));
        next.topologicalOrder_=order; // control-prepared, never RT sorted

        // Capture/FX lifetime is independent of output routing. SOURCE ONLY
        // must still run inserts and publish its local post-fader meters.
        // Schedule signal roots and descendants even with NO path to a sink;
        // unpatched empty descriptors remain scratch-free. Keep empty sinks
        // so MAIN/MONITOR silence is always rendered deterministically.
        std::vector<unsigned char> hasSignal(rows.size(),0);
        for(std::size_t i=0;i<rows.size();++i)
            hasSignal[i]=static_cast<unsigned char>(
                next.lanes_[i].inputL>=0 ||
                next.lanes_[i].playerDeckId!=0 ||
                !rows[i].insertCatalogIds.empty());
        for(const auto i:order) {
            if(!next.lanes_[i].enabled || !hasSignal[i])continue;
            for(const auto& edge:outgoing[i])
                if(next.lanes_[edge.destination].enabled)
                    hasSignal[edge.destination]=1;
        }
        for(const auto i:order)
            if(hasSignal[i] || i==main || i==monitor)
                next.renderOrder_.push_back(i);
        // Edges must only target retained scratch lanes. This is distinct
        // from "reachable from MAIN": a silent incoming lane has no slot.
        std::vector<unsigned char> scheduled(rows.size(),0);
        for(const auto i:next.renderOrder_)scheduled[i]=1;

        // One target-local sorted key view; source publication indexes are
        // prepared on CONTROL. No scratch copies or scans of unrelated routes.
        next.postKeyPublish_.resize(rows.size());
        for(std::size_t i=0;i<rows.size();++i){
            auto& lane=next.lanes_[i];
            auto& from=sideFrom[i];
            std::sort(from.begin(),from.end(),[&](auto a,auto b){return rows[a].id.value<rows[b].id.value;});
            lane.keyFirst=next.postKeys_.size();
            for(auto source:from){
                next.postKeyPublish_[source].push_back(next.postKeys_.size());
                next.postKeys_.push_back({rows[source].id.value,source,{}});
            }
            lane.keyLast=next.postKeys_.size();
        }
        const auto active=next.renderOrder_.size();
        const std::size_t frame=static_cast<std::size_t>(req.maxFrames);
        if(frame>0 && active>req.maxScratchBytes/(2*sizeof(float)*frame)) {
            error.fault=DynamicGraphFault::scratchBudget;return false;
        }
        // One immutable CSR adjacency over the retained processing lanes.
        for(std::size_t i=0;i<rows.size();++i) {
            auto& lane=next.lanes_[i];
            lane.first=next.edges_.size();
            if(scheduled[i]) {
                for(const auto& edge:outgoing[i])
                    if(scheduled[edge.destination])next.edges_.push_back(edge);
            }
            lane.last=next.edges_.size();
        }
        std::size_t slot=0;
        for(auto i:next.renderOrder_)next.lanes_[i].slot=slot++;
        next.scratch_.assign(active*2*frame,0.f);
        next.sourceTargets_=std::make_unique<std::atomic<std::uint64_t>[]>(rows.size());
        next.sourceAppliedTargets_=std::make_unique<std::atomic<std::uint64_t>[]>(rows.size());
        next.sourceFades_=std::make_unique<SourceFade[]>(rows.size());
        next.sourceBlockTargets_.resize(rows.size());
        next.sourceStagedTargets_.resize(rows.size());
        next.sourceSequence_=std::make_unique<std::atomic<std::uint64_t>>(0);
        for(std::size_t i=0;i<rows.size();++i){
            const auto& lane=next.lanes_[i];
            if(lane.inputL<0)continue;
            const auto initial=packPhysical(lane.inputL,lane.inputR);
            next.sourceTargets_[i].store(initial,std::memory_order_relaxed);
            next.sourceBlockTargets_[i]=initial;
            next.sourceFades_[i].current=next.sourceFades_[i].next=initial;
            if(scheduled[i])next.duckerKeys_.push_back({lane.id.value,i,{}});
        }
        std::sort(next.duckerKeys_.begin(),next.duckerKeys_.end(),
            [](const auto& a,const auto& b){return a.id<b.id;});
        next.channelTargets_=std::make_unique<ChannelTarget[]>(rows.size());
        next.blockTargets_.resize(rows.size());
        next.soloAncestors_.assign(rows.size(),0);
        next.soloDescendants_.assign(rows.size(),0);
        for(std::size_t i=0;i<rows.size();++i) {
            auto& target=next.channelTargets_[i];
            target.state.store(Word::encode(next.lanes_[i].gainL,
                next.lanes_[i].gainR,rows[i].mute,rows[i].solo),
                std::memory_order_relaxed);
            target.appliedL.reset(next.lanes_[i].gainL);
            target.appliedR.reset(next.lanes_[i].gainR);
            target.gate.reset(next.initialAudible_[i]?1.f:0.f);
            target.inputGain.store(rows[i].inputGainLinear,std::memory_order_relaxed);
            target.polarityInverted.store(rows[i].polarityInverted,std::memory_order_relaxed);
            target.auxOutputLimiter.store(rows[i].auxOutputLimiter,std::memory_order_relaxed);
            target.inputApplied.reset(rows[i].polarityInverted?-rows[i].inputGainLinear:rows[i].inputGainLinear);
            target.wireSumGain.store(rows[i].wireSumGainLinear,std::memory_order_relaxed);
            target.wireSumApplied.reset(rows[i].wireSumGainLinear);
        }
        next.externalTargets_=std::make_unique<std::atomic<std::uint32_t>[]>(rows.size());
        next.externalAppliedTargets_=std::make_unique<std::atomic<std::uint32_t>[]>(rows.size());
        next.externalFades_=std::make_unique<ExternalFade[]>(rows.size());
        next.externalBlockTargets_.assign(rows.size(),noExternal);
        next.externalStagedTargets_.assign(rows.size(),noExternal);
        next.externalSequence_=std::make_unique<std::atomic<std::uint64_t>>(0);
        for(std::size_t i=0;i<rows.size();++i) {
            next.externalTargets_[i].store(noExternal,std::memory_order_relaxed);
            next.externalAppliedTargets_[i].store(noExternal,std::memory_order_relaxed);
        }
        next.sendTargets_=std::make_unique<SendTarget[]>(next.edges_.size());
        for(std::size_t e=0;e<next.edges_.size();++e){
            const float initial=next.edges_[e].initialGain;
            next.sendTargets_[e].gain.store(initial,std::memory_order_relaxed);
            next.sendTargets_[e].enabled.store(next.edges_[e].enabled,std::memory_order_relaxed);
            next.sendTargets_[e].applied.reset(next.edges_[e].enabled?initial:0.f);
        }
        // Recycle the CONTROL compiler's verified stable-ID index instead
        // of allocating a second runtime lookup or scanning all channels.
        // This table is NEVER touched from the audio callback.
        next.controlIndex_=std::move(byId);
        destination=std::move(next);
        return true;
    }

    template<class Fx>
    bool process(const float* const* physical,int physicalCount,
                 float* outputL,float* outputR,int frames,Fx&& processFx,
                 float* monitorL=nullptr,float* monitorR=nullptr,
                 std::span<float> channelPeaksL={},
                 std::span<float> channelPeaksR={},
                 std::span<const DynamicPlayerPcmBlock> playerPcm={},
                 float* const* hardwareOutputs=nullptr,
                 int hardwareOutputCount=0,bool allowUnmappedMonitor=false,
                 DynamicPflCapture* pfl=nullptr,
                 DynamicProgrammeTap* programme=nullptr,
                 std::bitset<256>* occupiedOutputs=nullptr,
                 ChannelPostFaderTap endpointTap={},float auxRelease=.000115734f) noexcept {
        if(occupiedOutputs)occupiedOutputs->reset();
        if(pfl)pfl->reset();
        if(programme)programme->reset();
        if(frames<=0 || !outputL || !outputR)return false;
        // The physical 10CH/4AUX callback requests only the stable
        // legacy prefix of an expanded ChannelId roster. Dynamic extra
        // GROUP/FX RETURN lanes still process PCM, but need no JS meter
        // until a native meter UI consumer is explicitly subscribed.
        // Never allocate proportional-to-roster arrays on AUDIO.
        if(channelPeaksL.size()!=channelPeaksR.size())
            return false;
        if(!channelPeaksL.empty()) {
            std::fill_n(channelPeaksL.data(),channelPeaksL.size(),0.f);
            std::fill_n(channelPeaksR.data(),channelPeaksR.size(),0.f);
        }
        if(outputL==outputR || hardwareOutputCount<0 ||
           hardwareOutputCount>256 ||
           (hardwareOutputCount!=0 && !hardwareOutputs) ||
           (monitorL==nullptr)!=(monitorR==nullptr) ||
           (monitor_!=notScheduled && !monitorL && !allowUnmappedMonitor) ||
           (monitorL && (monitorL==monitorR || monitorL==outputL ||
                         monitorL==outputR || monitorR==outputL ||
                         monitorR==outputR)))return false;
        // A JUCE driver can expose input and output backed by the same PCM
        // storage. Failure still clears every output; successful processing
        // must defer that clear until ALL input sources have been read into
        // their own prepared scratch lanes (including independent MONITOR).
        if(frames>capacity_ || physicalCount<0) {
            std::fill_n(outputL,frames,0.f);
            std::fill_n(outputR,frames,0.f);
            if(monitorL){
                std::fill_n(monitorL,frames,0.f);
                std::fill_n(monitorR,frames,0.f);
            }
            return false;
        }
        const auto block=static_cast<std::size_t>(capacity_);
        const bool retiming=retimeRemaining_>0;
        // One canonical 64-bit target per logical channel, read once/block.
        // Realtime SOLO closure reuses CONTROL-prepared order and CSR edges.
        // No allocation, mutex, VST3 lease/reference, sorting or worker on RT.
        bool anySolo=false;
        for(std::size_t i=0;i<lanes_.size();++i) {
            const auto state=Word::decode(
                channelTargets_[i].state.load(std::memory_order_acquire));
            blockTargets_[i]=state;
            const auto root=static_cast<unsigned char>(state.solo&&!state.mute);
            soloAncestors_[i]=root;soloDescendants_[i]=root;
            anySolo|=root!=0;
        }
        if(anySolo) {
            for(auto it=topologicalOrder_.rbegin();it!=topologicalOrder_.rend();++it){
                const auto i=*it;
                for(std::size_t e=lanes_[i].first;e<lanes_[i].last;++e)
                    if(soloAncestors_[edges_[e].destination])soloAncestors_[i]=1;
            }
            // Forward from original SOLO roots, not unrelated upstream sends.
            for(const auto i:topologicalOrder_)
                if(soloDescendants_[i])
                    for(std::size_t e=lanes_[i].first;e<lanes_[i].last;++e)
                        soloDescendants_[edges_[e].destination]=1;
        }
        for(std::size_t i=0;i<lanes_.size();++i) {
            const bool audible=!blockTargets_[i].mute &&
                (!anySolo||soloAncestors_[i]||soloDescendants_[i]);
            channelTargets_[i].gate.retarget(audible?1.f:0.f);
        }
        // Keep the previous complete plan when CONTROL is publishing. The
        // raw sidechain key and program source consume the same snapshot.
        const auto sourceSequence=sourceSequence_->load(std::memory_order_acquire);
        if(!(sourceSequence&1u)&&sourceSequence!=sourceBlockSequence_){
            for(const auto& entry:duckerKeys_)
                sourceStagedTargets_[entry.laneIndex]=sourceTargets_[entry.laneIndex].load(std::memory_order_acquire);
            if(sourceSequence==sourceSequence_->load(std::memory_order_acquire)){
                sourceBlockTargets_.swap(sourceStagedTargets_);
                sourceBlockSequence_=sourceSequence;
            }
        }
        // A raw, pre-trim capture key is independent of strip/render order.
        // Read each physical patch once at the block boundary; use the SAME
        // snapshot for the program source render. A re-patch temporarily
        // invalidates the key instead of triggering from the previous pin.
        for(auto& entry:duckerKeys_){
            const auto i=entry.laneIndex;
            const auto& lane=lanes_[i];
            const auto pair=static_cast<std::uint32_t>(sourceBlockTargets_[i]);
            entry.key={};
            const auto& fade=sourceFades_[i];
            const bool audible=!blockTargets_[i].mute &&
                (!anySolo||soloAncestors_[i]||soloDescendants_[i]);
            if(!audible||!physical||fade.remaining||pair!=fade.current)continue;
            const int a=physicalLeft(pair),b=physicalRight(pair);
            if(a<0||a>=physicalCount||!physical[a])continue;
            if(lane.inputStereo&&(b<0||b>=physicalCount||!physical[b]))continue;
            entry.key={physical[a],lane.inputStereo?physical[b]:nullptr};
        }
        for(auto& entry:postKeys_)entry.key={}; // never reuse a previous callback view
        // Prepared active scratch only; zero-patched lanes cost nothing.
        for(const auto i:renderOrder_){
            auto& lane=lanes_[i];
            float* const l=scratch_.data()+lane.slot*2*block;
            float* const r=l+block;
            std::fill_n(l,frames,0.f);
            std::fill_n(r,frames,0.f);
        }
        // Incoming edges must accumulate AFTER sources have been mixed.
        // This separate clear pass is needed so later nodes keep their sends.
        // Stage a view until the render succeeds. Copy BEFORE channel fader
        // and mute because these scratch lanes are subsequently changed.
        for(const auto i:renderOrder_) {
            const auto& lane=lanes_[i];
            float* const l=scratch_.data()+lane.slot*2*block;
            float* const r=l+block;
            // The scratch buffers contain only accumulated incoming WIREs here.
            // Scale their sum before adding any local physical/player input.
            auto& sum=channelTargets_[i];
            sum.wireSumApplied.retarget(sum.wireSumGain.load(std::memory_order_acquire));
            sum.wireSumApplied.applyStereo(l,r,frames);
            if(lane.inputL>=0) {
                auto& fade=sourceFades_[i];
                const auto desired=static_cast<std::uint32_t>(sourceBlockTargets_[i]);
                if(fade.remaining==0 && desired!=fade.current) {
                    fade.next=desired;fade.remaining=armix::dsp::RealtimeSlew64::samples;
                }
                // Resolve each verified physical pair ONCE per block; the
                // inner sample loop only blends already-addressed PCM.
                const auto resolve=[&](std::uint32_t pair,int side) noexcept
                    ->const float* {
                    const int a=physicalLeft(pair),b=physicalRight(pair);
                    if(!physical||a<0||a>=physicalCount||!physical[a])return nullptr;
                    if(lane.inputStereo){
                        if(b<0||b>=physicalCount||!physical[b])return nullptr;
                        return side==0?physical[a]:physical[b];
                    }
                    return physical[a];
                };
                const float* oldL=resolve(fade.current,0);
                const float* oldR=resolve(fade.current,1);
                const float* newL=fade.remaining?resolve(fade.next,0):oldL;
                const float* newR=fade.remaining?resolve(fade.next,1):oldR;
                if(!oldL&&!newL)fade.returnRemaining=armix::dsp::RealtimeSlew64::samples;
                // A remap from a missing pair already has its own fade from zero.
                else if(!oldL&&newL&&fade.remaining)fade.returnRemaining=0;
                auto* const physicalDelay=!physicalDelays_.empty() && physicalDelays_[i].active()?
                    &physicalDelays_[i]:nullptr;
                // In a settled same-callback capture, leave the transition
                // and alignment branches out of the inner sample loop. Keep
                // the same finite-PCM boundary, including under fast-math.
                if(oldL && fade.remaining==0 && fade.returnRemaining==0 && !physicalDelay) {
                    if(oldL==oldR) {
                        for(int f=0;f<frames;++f) {
                            const auto sample=armix::rt::finitePcmOrZero(oldL[f]);
                            l[f]+=sample;r[f]+=sample;
                        }
                    } else {
                        for(int f=0;f<frames;++f) {
                            l[f]+=armix::rt::finitePcmOrZero(oldL[f]);
                            r[f]+=armix::rt::finitePcmOrZero(oldR[f]);
                        }
                    }
                } else {
                    for(int f=0;f<frames;++f) {
                        float vl=oldL?armix::rt::finitePcmOrZero(oldL[f]):0.f,vr=oldR?armix::rt::finitePcmOrZero(oldR[f]):0.f;
                        if(fade.remaining>0) {
                            const float alpha=1.f-static_cast<float>(fade.remaining-1)/
                                static_cast<float>(armix::dsp::RealtimeSlew64::samples);
                            vl+=((newL?armix::rt::finitePcmOrZero(newL[f]):0.f)-vl)*alpha;
                            vr+=((newR?armix::rt::finitePcmOrZero(newR[f]):0.f)-vr)*alpha;
                            if(--fade.remaining==0){fade.current=fade.next;oldL=newL;oldR=newR;}
                        }
                        if(fade.returnRemaining>0&&(oldL||newL)) {
                            const float gain=1.f-static_cast<float>(--fade.returnRemaining)/
                                armix::dsp::RealtimeSlew64::samples;
                            vl*=gain;vr*=gain;
                        }
                        if(!oldL&&!fade.remaining)fade.returnRemaining=armix::dsp::RealtimeSlew64::samples;
                        if(physicalDelay)physicalDelay->process(vl,vr);
                        l[f]+=vl;r[f]+=vr;
                    }
                }
            }
            // A silent/starved deck never blocks the mixer or microphone.
            // Resolve the bounded source view once per channel/block, not
            // once per sample. Shared decks do NOT advance any producer FIFO.
            if(lane.playerDeckId!=0) {
                const DynamicPlayerPcmBlock* found=nullptr;
                if(lane.playerDeckId!=parkedApplicationPcmSourceId)
                    for(const auto& deck:playerPcm)
                        if(deck.deckId==lane.playerDeckId) {found=&deck;break;}
                const auto* left=found?found->left:nullptr;
                const auto* right=found?found->right:nullptr;
                auto* const delay=!physicalDelays_.empty() && physicalDelays_[i].active()?
                    &physicalDelays_[i]:nullptr;
                if(delay) {
                    // Alignment history must advance even during starvation.
                    // Skipping these silent inputs would replay stale PCM late.
                    for(int f=0;f<frames;++f) {
                        float vl=left?left[f]:0.f,vr=right?right[f]:0.f;
                        delay->process(vl,vr);
                        l[f]+=vl;r[f]+=vr;
                    }
                } else {
                    // No source samples means no work here; still process
                    // incoming WIREs, inserts, and tails on this same lane.
                    if(left) for(int f=0;f<frames;++f)l[f]+=left[f];
                    if(right)for(int f=0;f<frames;++f)r[f]+=right[f];
                }
            }
            if(lane.format==ProcessingFormat::mono)
                for(int f=0;f<frames;++f){
                    const float v=.5f*(l[f]+r[f]);l[f]=v;r[f]=v;
                }
            // Digital input GAIN belongs *before* all channel FX and does
            // not modify either PRE or POST send topology. One bounded pass
            // over existing scratch; no heap, lock, graph rebuild or extra FX.
            if(lane.role==ChannelRole::input){
                auto& trim=channelTargets_[i];
                // Share the existing trim slew. Once settled there is no
                // extra sample pass, callback, latency or graph publication.
                const auto gain=trim.inputGain.load(std::memory_order_acquire);
                trim.inputApplied.retarget(trim.polarityInverted.load(std::memory_order_acquire)?-gain:gain);
                trim.inputApplied.applyStereo(l,r,frames);
            }
            {
                const auto post=std::span<const AutoDuckerKeyEntry>(postKeys_).subspan(lane.keyFirst,lane.keyLast-lane.keyFirst);
                const AutoDuckerKeyScope keyScope(duckerKeys_,lane.id.value,frames,post);
                // The prepared lane owns its role; a MOVE cannot carry an
                // obsolete serial fallback permission into a parallel return.
                if constexpr(std::is_nothrow_invocable_v<Fx,ChannelId,float*,float*,int,ChannelRole>)
                    processFx(lane.id,l,r,frames,lane.role);
                else
                    processFx(lane.id,l,r,frames); // existing portable adapters
            }
            // Same-PDC rack archive swap: join the last old stereo sample to
            // the new rack before any tap. The unaffected lanes do not blend.
            auto& join=channelTargets_[i];
            for(int f=0;f<frames&&join.joinRemaining>0;++f){
                constexpr int span=armix::dsp::RealtimeSlew64::samples;
                const float wet=static_cast<float>(span-join.joinRemaining)/
                                static_cast<float>(span-1);
                l[f]=std::lerp(join.joinL,l[f],wet);r[f]=std::lerp(join.joinR,r[f],wet);
                --join.joinRemaining;
            }
            join.postFxL=armix::rt::finitePcmOrZero(l[frames-1]);
            join.postFxR=armix::rt::finitePcmOrZero(r[frames-1]);
            // PFL listens to the selected strip, including when its own
            // fader or programme gate is closed. For a bus, incoming PCM
            // remains exactly the authored mix; do not bypass upstream gates.
            // Exclude terminal sinks to prevent recursive MONITOR audition.
            if(pfl&&pfl->requested==lane.id&&
               (lane.role==ChannelRole::input||lane.role==ChannelRole::group||
                lane.role==ChannelRole::fxReturn))
                pfl->capture(lane.id,l,r,frames);
            // A MUTE/SOLO transition must silence PRE and POST sends, but
            // keep the original processor alive. Ramp spans 64 real samples.
            auto& gate=channelTargets_[i].gate;
            gate.applyStereo(l,r,frames);
            // Fade after FX and before every PRE/POST/physical tap.
            auto& retirement=channelTargets_[i];
            retirement.retireObserved=retirement.retireRequest.load(std::memory_order_acquire);
            const int retire=static_cast<int>(retirement.retireObserved&8191u);
            const float retireGoal=retire>0?0.f:1.f;
            if(retireGoal!=retirement.retireGoal){
                retirement.retireGoal=retireGoal;
                if(retire>0)retirement.retireDuration=retire;
                retirement.retireRemaining=retirement.retireDuration;
                retirement.retireStep=(retireGoal-retirement.retireGain)/
                    static_cast<float>(retirement.retireRemaining);
                retirement.retireDrain=latencyPlan_.maxOutputSamples();
            }
            const bool alreadySilent=retirement.retireRemaining==0&&retirement.retireGain==0.f;
            if(retirement.retireRemaining||retirement.retireGain!=1.f){
                for(int f=0;f<frames;++f){
                    if(retirement.retireRemaining>0){
                        if(--retirement.retireRemaining==0)retirement.retireGain=retireGoal;
                        else retirement.retireGain+=retirement.retireStep;
                    }
                    l[f]*=retirement.retireGain;r[f]*=retirement.retireGain;
                }
            }
            if(retire>0&&alreadySilent)retirement.retireDrain=std::max(0,retirement.retireDrain-frames);
            for(std::size_t e=lane.first;e<lane.last;++e) {
                const auto& edge=edges_[e];
                if(!edge.pre)continue;
                const auto& receiver=lanes_[edge.destination];
                float* const dl=scratch_.data()+receiver.slot*2*block;
                float* const dr=dl+block;
                renderSend(e,l,r,dl,dr,frames);
            }
            auto& controls=channelTargets_[i];
            const auto& goal=blockTargets_[i];
            const float goalL=goal.left,goalR=goal.right;
            // Left and right use ONE atomically read stereo goal. Ramp state
            // survives variable hardware callback sizes and gesture reversals.
            controls.appliedL.retarget(goalL);
            controls.appliedR.retarget(goalR);
            float observedL=0.f,observedR=0.f;
            if(controls.appliedL.remaining==0 && controls.appliedR.remaining==0){
                const float gainL=controls.appliedL.current,gainR=controls.appliedR.current;
                if(gainL==1.f && gainR==1.f){
                    for(int f=0;f<frames;++f){
                        observedL=std::max(observedL,std::abs(l[f]));
                        observedR=std::max(observedR,std::abs(r[f]));
                    }
                }else{
                    for(int f=0;f<frames;++f){
                        l[f]*=gainL;r[f]*=gainR;
                        observedL=std::max(observedL,std::abs(l[f]));
                        observedR=std::max(observedR,std::abs(r[f]));
                    }
                }
            }else for(int f=0;f<frames;++f){
                l[f]*=controls.appliedL.next();
                r[f]*=controls.appliedR.next();
                observedL=std::max(observedL,std::abs(l[f]));
                observedR=std::max(observedR,std::abs(r[f]));
            }
            // Source is fully processed for THIS callback. Its scratch is
            // retained until all consumers finish; never inject key PCM.
            const bool keyAudible=!goal.mute&&(!anySolo||soloAncestors_[i]||soloDescendants_[i]);
            if(keyAudible){
                for(auto k:postKeyPublish_[i])postKeys_[k].key={l,r};
            }
            if(i<channelPeaksL.size()) {
                channelPeaksL[i]=observedL;
                channelPeaksR[i]=observedR;
            }
            for(std::size_t e=lane.first;e<lane.last;++e) {
                const auto& edge=edges_[e];
                if(edge.pre)continue;
                const auto& receiver=lanes_[edge.destination];
                float* const dl=scratch_.data()+receiver.slot*2*block;
                float* const dr=dl+block;
                renderSend(e,l,r,dl,dr,frames);
            }
        }
        // Physical input PCM has been fully staged and processed into
        // scratch. Only NOW may output buffers be cleared: on supported
        // in-place/aliased hardware buffers an earlier clear would erase the
        // input before the source strips consumed it. This adds no allocation,
        // copy, lock, callback, DSP pass or latency.
        // Each terminal sink is written once, after all aliased input
        // reads: prepared PCM copy OR silence, not redundant clear+copy.
        const auto copySink=[&](std::size_t sink,float* l,float* r) noexcept {
            if(sink==notScheduled || !lanes_[sink].enabled ||
               lanes_[sink].slot>=renderOrder_.size()){
                if(retiming&&sink!=notScheduled&&!sinkDelays_.empty())
                    sinkDelays_[sink].advanceSilence(frames);
                std::fill_n(l,frames,0.f);std::fill_n(r,frames,0.f);return;
            }
            const auto slot=lanes_[sink].slot;
            const float* const source=scratch_.data()+slot*2*block;
            std::copy_n(source,frames,l);
            std::copy_n(source+block,frames,r);
            if(!sinkDelays_.empty() && sinkDelays_[sink].active())
                for(int f=0;f<frames;++f)sinkDelays_[sink].process(l[f],r[f]);
        };
        copySink(main_,outputL,outputR);
        if(mainMonoAfterFx_) {
            // Mirror legacy master: balance+gain happen within MAIN, then
            // true mono folds after the master insert, never before it.
            for(int f=0;f<frames;++f) {
                const float mono=.5f*(outputL[f]+outputR[f]);
                outputL[f]=mono;outputR[f]=mono;
            }
        }
        if(monitorL){
            copySink(monitor_,monitorL,monitorR);
            for(int f=0;f<frames&&monitorReturnRemaining_>0;++f){
                const auto gain=1.f-static_cast<float>(--monitorReturnRemaining_)/
                    armix::dsp::RealtimeSlew64::samples;
                monitorL[f]*=gain;monitorR[f]*=gain;
            }
        }else if(monitor_!=notScheduled){
            monitorReturnRemaining_=armix::dsp::RealtimeSlew64::samples;
            if(!sinkDelays_.empty()){
                auto& delay=sinkDelays_[monitor_];
                if(lanes_[monitor_].enabled&&lanes_[monitor_].slot<renderOrder_.size()){
                    const auto* l=scratch_.data()+lanes_[monitor_].slot*2*block;
                    delay.advanceHistory(l,l+block,frames);
                }else delay.advanceSilence(frames);
            }
        }
        // External hardware taps consume the SAME post-FX/post-fader scratch.
        // All input reads and native plugin calls are already complete. The
        // host must not clear these dedicated output buffers a second time.
        snapshotExternalTargets(); // also supplies coherent retirement evidence
        // Internal edges, MAIN, MONITOR, PFL and meters have already read
        // this scratch. Only the direct external taps receive this limit.
        if(hardwareOutputs||endpointTap)for(const auto i:renderOrder_){
            const auto& lane=lanes_[i];
            if(lane.role!=ChannelRole::group)continue;
            auto& target=channelTargets_[i];
            const bool wanted=target.auxOutputLimiter.load(std::memory_order_acquire);
            if(!target.auxExtLimiter.pending(wanted))continue;
            auto* const l=scratch_.data()+lane.slot*2*block;
            if(programme&&programme->requested==lane.id)programme->capture(lane.id,l,l+block,frames);
            target.auxExtLimiter.process(l,l+block,frames,wanted,auxRelease);
        }
        if(endpointTap)for(const auto i:renderOrder_){
            const auto& lane=lanes_[i];
            const auto& fade=externalFades_[i];
            // The opened WASAPI worker and ASIO pin fade are different
            // clocks. Only hand the channel to WASAPI after the last
            // slice that could carry samples to the old ASIO pair.
            if(!DynamicProgrammeTap::eligible(lane.role)||externalBlockTargets_[i]!=noExternal||
               fade.current!=noExternal||(fade.remaining>0&&fade.next!=noExternal))continue;
            const auto* l=scratch_.data()+lane.slot*2*block;
            endpointTap.consume(endpointTap.context,lane.id.value,l,l+block,frames);
        }
        if(hardwareOutputs && hardwareOutputCount) {
            // A JUCE/ASIO callback ordinal must own a unique physical PCM
            // buffer. Two DIFFERENT EXTERNAL pairs can otherwise alias the
            // same amplifier memory and silently mix unrelated ChannelIds.
            // Previous validation only compared each pair against MAIN,
            // MONITOR, or its own opposite side; it missed cross-pair alias.
            // Compare borrowed pointers, not port labels: non-contiguous
            // enabled ASIO masks are explicitly supported. Bounded O(N²)
            // for the already-verified active callback pins, no allocation,
            // sorting, lock, driver lookup or additional DSP pass on AUDIO.
            for(int c=0;c<hardwareOutputCount;++c) {
                if(!hardwareOutputs[c])continue; // inactive pins cannot receive PCM
                for(int earlier=0;earlier<c;++earlier)
                    if(hardwareOutputs[c]==hardwareOutputs[earlier])
                        {if(pfl)pfl->reset();return false;} // publisher clears ALL physical outputs
            }
            for(int c=0;c<hardwareOutputCount;++c) {
                float* out=hardwareOutputs[c];
                if(occupiedOutputs&&out&&(out==outputL||out==outputR||out==monitorL||out==monitorR))
                    occupiedOutputs->set(static_cast<std::size_t>(c));
                if(out && out!=outputL && out!=outputR &&
                   out!=monitorL && out!=monitorR)
                    std::fill_n(out,frames,0.f);
            }
            const auto physicalOutput=[&](int pin) noexcept -> float* {
                return pin>=0&&pin<hardwareOutputCount?hardwareOutputs[pin]:nullptr;
            };
            const auto reserved=[&](const float* pin) noexcept {
                return pin&&(pin==outputL||pin==outputR||pin==monitorL||pin==monitorR);
            };
            const auto available=[&](std::uint32_t pair) noexcept {
                return physicalOutput(externalLeft(pair))&&physicalOutput(externalRight(pair));
            };
            // Preserve fail-closed behavior for ambiguous output ownership.
            // A missing backing pin, however, affects only its stereo pair.
            for(const auto i:renderOrder_) {
                const auto& fading=externalFades_[i];
                const std::uint32_t targets[3]={externalBlockTargets_[i],fading.current,fading.next};
                for(const auto target:targets) {
                    const int l=externalLeft(target),r=externalRight(target);
                    if(l<0)continue;
                    if(occupiedOutputs){
                        if(l<hardwareOutputCount)occupiedOutputs->set(static_cast<std::size_t>(l));
                        if(r>=0&&r<hardwareOutputCount)occupiedOutputs->set(static_cast<std::size_t>(r));
                    }
                    if(r<0||l==r||reserved(physicalOutput(l))||reserved(physicalOutput(r)))
                        {if(pfl)pfl->reset();return false;}
                }
            }
            // External tap delay advances even while the tap is disconnected,
            // so reconnect cannot spill a stale FX tail into a new amplifier.
            for(const auto i:renderOrder_) {
                const auto& lane=lanes_[i];
                if(lane.role!=ChannelRole::input &&
                   lane.role!=ChannelRole::group &&
                   lane.role!=ChannelRole::fxReturn)continue;
                auto& fade=externalFades_[i];
                const auto assigned=externalBlockTargets_[i];
                const auto wanted=available(assigned)?assigned:noExternal;
                // Drop a missing current pair as a unit. A restored pair
                // fades back from zero with continuously advanced history.
                if(fade.current!=noExternal&&!available(fade.current)) {
                    fade.current=noExternal;fade.next=noExternal;fade.remaining=0;
                }else if(fade.remaining>0&&!available(fade.next)) {
                    fade.next=noExternal;
                }
                if(fade.remaining==0 && fade.current!=wanted) {
                    fade.next=wanted;
                    fade.remaining=armix::dsp::RealtimeSlew64::samples;
                }
                auto* const externalDelay=!externalDelays_.empty() && externalDelays_[i].active()?
                    &externalDelays_[i]:nullptr;
                const auto slot=lane.slot;
                const float* src=scratch_.data()+slot*2*block;
                const float* srcR=src+block;
                // Disconnected taps still retain exact latency history for
                // immediate reconnect, but never read discarded delayed PCM.
                if(fade.remaining==0 && fade.current==noExternal){
                    if(externalDelay)externalDelay->advanceHistory(src,srcR,frames);
                    externalAppliedTargets_[i].store(noExternal,std::memory_order_release);
                    continue;
                }
                if(!externalDelay&&fade.remaining==0){
                    auto* const left=hardwareOutputs[externalLeft(fade.current)];
                    auto* const right=hardwareOutputs[externalRight(fade.current)];
                    for(int f=0;f<frames;++f){
                        left[f]+=src[f];
                        right[f]+=srcR[f];
                    }
                    externalAppliedTargets_[i].store(fade.current,std::memory_order_release);
                    continue;
                }
                for(int f=0;f<frames;++f) {
                    float l=src[f],r=srcR[f];
                    if(externalDelay){
                        externalDelay->process(l,r);
                        // A delay ring can contain pre-toggle samples. Keep
                        // that queued contribution within the enabled ceiling
                        // without resetting history, clock, or peer outputs.
                        if(channelTargets_[i].auxExtLimiter.enabled){
                            const auto peak=std::max(std::abs(l),std::abs(r));
                            if(peak>AuxExtLimiter::ceiling){
                                const auto gain=AuxExtLimiter::ceiling/peak;
                                l=std::clamp(l*gain,-AuxExtLimiter::ceiling,AuxExtLimiter::ceiling);
                                r=std::clamp(r*gain,-AuxExtLimiter::ceiling,AuxExtLimiter::ceiling);
                            }
                        }
                    }
                    float nextWeight=1.f,oldWeight=0.f;
                    if(fade.remaining>0) {
                        nextWeight=1.f-static_cast<float>(fade.remaining-1)/
                           static_cast<float>(armix::dsp::RealtimeSlew64::samples);
                        oldWeight=1.f-nextWeight;
                        if(--fade.remaining==0)fade.current=fade.next;
                    }
                    if(fade.remaining>0 && fade.current!=noExternal) {
                        hardwareOutputs[externalLeft(fade.current)][f]+=l*oldWeight;
                        hardwareOutputs[externalRight(fade.current)][f]+=r*oldWeight;
                    }
                    const auto active=fade.remaining>0?fade.next:fade.current;
                    if(active!=noExternal) {
                        hardwareOutputs[externalLeft(active)][f]+=l*nextWeight;
                        hardwareOutputs[externalRight(active)][f]+=r*nextWeight;
                    }
                }
                externalAppliedTargets_[i].store(
                    fade.remaining==0?fade.current:noExternal,
                    std::memory_order_release);
            }
        }
        if(!hardwareOutputs||!hardwareOutputCount){
            // A disconnected/unmapped hardware tap must not hold a retime
            // receipt hostage or retain stale samples for a later re-arm.
            for(const auto i:renderOrder_){
                externalFades_[i]={};
                externalAppliedTargets_[i].store(noExternal,std::memory_order_release);
                if(externalDelays_.empty())continue;
                auto& delay=externalDelays_[i];
                if(!delay.active())continue;
                const auto* l=scratch_.data()+lanes_[i].slot*2*block;
                delay.advanceHistory(l,l+block,frames);
            }
        }
        // A completion receipt follows successful delivery, including PDC
        // drain and physical taps. A cancelled request never authorizes removal.
        for(const auto i:renderOrder_){
            // Receipt for a completed physical crossfade. An explicit
            // detach is intentional silence, not a failed/missing pin. Same loop as retirement.
            const auto& lane=lanes_[i];
            if(programme&&programme->state()==DynamicProgrammeTap::State::unavailable&&programme->requested==lane.id&&
               DynamicProgrammeTap::eligible(lane.role)){
                const float* const l=scratch_.data()+lane.slot*2*block;
                programme->capture(lane.id,l,l+block,frames);
            }
            if(lane.inputL>=0){
                const auto target=sourceBlockTargets_[i];
                const auto pair=static_cast<std::uint32_t>(target);
                const auto& fade=sourceFades_[i];
                const int a=physicalLeft(pair),b=physicalRight(pair);
                const bool detached=pair==packPhysical(-1,-1);
                const bool hasCapture=physical&&a>=0&&a<physicalCount&&physical[a]&&
                    (!lane.inputStereo||(b>=0&&b<physicalCount&&physical[b]));
                if((detached||(hasCapture&&!fade.returnRemaining))&&
                   !fade.remaining&&fade.current==pair)
                    sourceAppliedTargets_[i].store(target,std::memory_order_release);
                else
                    sourceAppliedTargets_[i].store(0,std::memory_order_release);
            }
            auto& t=channelTargets_[i];
            if(t.retireObserved&&t.retireGain==0.f&&
               t.retireRemaining==0&&t.retireDrain==0&&
               (hardwareOutputs||externalBlockTargets_[i]==noExternal))
                t.retireReceipt.store(t.retireObserved,std::memory_order_release);
        }
        // A dormant descriptor has no scratch slot. Resolve only when
        // explicitly requested and not rendered; no DSP wake or fake PCM.
        if(programme&&programme->requested.value&&
           programme->state()==DynamicProgrammeTap::State::unavailable)
            for(const auto& lane:lanes_)
                if(lane.id==programme->requested&&DynamicProgrammeTap::eligible(lane.role)){
                    programme->silence(lane.id,frames);break;
                }
        if(retiming){
            retimeRemaining_=std::max(0,retimeRemaining_-frames);
            if(retimeRemaining_==0)retimePending_->store(false,std::memory_order_release);
        }
        return true;
    }
private:
    // CONTROL only. At a terminal sink, join feeders with a shared upstream lane or
    // capture/deck identity. A BUS or return already has its own aligned mix.
    // Include dormant SEND targets: enabling an existing SEND must stay RT-safe.
    int prepareSinkTimelines(std::size_t sink,int latest,const std::vector<int>& output,
                             std::vector<int>& targets,std::vector<int>& sourceTimeline) {
        std::vector<std::vector<std::size_t>> parents(lanes_.size());
        std::vector<std::pair<std::size_t,std::size_t>> feeders; // lane, edge
        for(const auto i:renderOrder_)
            for(auto e=lanes_[i].first;e<lanes_[i].last;++e){
                const auto destination=edges_[e].destination;
                if(destination==sink)feeders.emplace_back(i,e);
                else parents[destination].push_back(i);
            }
        if(feeders.size()<2||std::all_of(feeders.begin(),feeders.end(),[&](const auto& f){return output[f.first]==latest;}))return latest;
        std::vector<std::size_t> components(feeders.size());
        std::iota(components.begin(),components.end(),0);
        const auto root=[&](std::size_t group){
            while(group!=components[group]){
                components[group]=components[components[group]];
                group=components[group];
            }
            return group;
        };
        std::vector<std::size_t> owners(lanes_.size(),notScheduled);
        std::vector<std::size_t> pins(physicalInputs_,notScheduled);
        std::unordered_map<std::uint64_t,std::size_t> decks;
        std::vector<std::size_t> pending;
        for(std::size_t group=0;group<feeders.size();++group){
            pending.push_back(feeders[group].first);
            const auto join=[&](std::size_t& owner){
                if(owner==notScheduled){owner=group;return;}
                components[root(group)]=root(owner);
            };
            while(!pending.empty()){
                const auto i=pending.back();pending.pop_back();
                const bool visited=owners[i]!=notScheduled;
                join(owners[i]);
                if(visited)continue;
                const auto& lane=lanes_[i];
                if(lane.inputL>=0){
                    join(pins[lane.inputL]);
                    if(lane.inputR>=0)join(pins[lane.inputR]);
                }
                if(lane.playerDeckId&&lane.playerDeckId!=parkedApplicationPcmSourceId){
                    auto it=decks.try_emplace(lane.playerDeckId,group).first;
                    join(it->second);
                }
                pending.insert(pending.end(),parents[i].begin(),parents[i].end());
            }
        }
        std::vector<int> timeline(feeders.size(),0);
        int earliestFeeder=latest;
        for(std::size_t i=0;i<feeders.size();++i){
            const int delay=output[feeders[i].first];
            auto& target=timeline[root(i)];
            target=std::max(target,delay);
            earliestFeeder=std::min(earliestFeeder,delay);
        }
        int earliest=latest;
        if(targets.empty())targets.assign(edges_.size(),-1);
        for(std::size_t i=0;i<feeders.size();++i){
            const int delay=timeline[root(i)];
            targets[feeders[i].second]=delay;
            earliest=std::min(earliest,delay);
        }
        // Even an entirely aligned sink can be held by an existing capture
        // alias. Removing it must rebuild the plan if the feeders differ.
        if(earliestFeeder<latest){
            sourceTimeline.resize(lanes_.size(),-1);
            for(const auto i:renderOrder_)
                if(lanes_[i].inputL>=0&&owners[i]!=notScheduled)
                    sourceTimeline[i]=timeline[root(owners[i])];
        }
        return earliest;
    }

    // A same-format live patch may reuse the graph only if it cannot put
    // the same capture on two timings. A change that needs new PDC uses the
    // existing prepared source transaction. Unsettled fades also own old pins.
    bool hasSelectiveSinkTimelines() const noexcept {
        return !sourceTimelines_[0].empty()||!sourceTimelines_[1].empty();
    }
    bool canRetargetSource(std::size_t i,int left,int right) const noexcept {
        if(!hasSelectiveSinkTimelines())return true;
        const auto previous=static_cast<std::uint32_t>(sourceTargets_[i].load(std::memory_order_acquire));
        const auto next=packPhysical(left,right);
        if(previous==next)return true;
        const auto overlaps=[](std::uint32_t a,std::uint32_t b){
            const int l=physicalLeft(a),r=physicalRight(a);
            return (l>=0&&(l==physicalLeft(b)||l==physicalRight(b)))||
                (r>=0&&(r==physicalLeft(b)||r==physicalRight(b)));
        };
        for(const auto& timeline:sourceTimelines_){
            if(timeline.empty()||timeline[i]<0)continue;
            for(std::size_t j=0;j<timeline.size();++j){
                if(i==j||timeline[j]<0)continue;
                const auto other=sourceTargets_[j].load(std::memory_order_acquire);
                if(sourceAppliedTargets_[j].load(std::memory_order_acquire)!=other)return false;
                const auto pair=static_cast<std::uint32_t>(other);
                const bool sharesNext=overlaps(next,pair);
                if((sharesNext&&timeline[j]!=timeline[i])||
                   (!sharesNext&&overlaps(previous,pair)))return false;
            }
        }
        return true;
    }
    // Shared PRE/POST send path. One extra lock-free request read per edge,
    // never per sample; the normal steady-state slew remains vectorizable.
    void renderSend(std::size_t e,const float* l,const float* r,float* dl,float* dr,int frames) noexcept {
        const auto& edge=edges_[e];
        auto& target=sendTargets_[e];
        auto* const delay=!edgeDelays_.empty()&&edgeDelays_[e].active()?&edgeDelays_[e]:nullptr;
        const auto ticket=target.retireRequest.load(std::memory_order_acquire);
        if(ticket!=target.audioRetireTicket){
            target.audioRetireTicket=ticket;
            target.retireDrain=ticket&&delay?delay->samples():0;
        }
        const float stored=target.gain.load(std::memory_order_acquire);
        const float goal=!ticket&&target.enabled.load(std::memory_order_acquire)?stored:0.f;
        target.applied.retarget(goal);
        const bool silent=ticket&&target.applied.remaining==0&&target.applied.current==0.f;
        if(!delay)target.applied.accumulateStereo(l,r,dl,dr,frames,edge.panL,edge.panR);
        else for(int f=0;f<frames;++f){
            const float applied=target.applied.next();
            float vl=l[f]*applied*edge.panL,vr=r[f]*applied*edge.panR;
            delay->process(vl,vr);dl[f]+=vl;dr[f]+=vr;
        }
        if(silent){
            target.retireDrain-=std::min(target.retireDrain,static_cast<std::size_t>(frames));
            if(!target.retireDrain)target.retireReceipt.store(ticket,std::memory_order_release);
        }
    }
    std::uint64_t wireRetireSequence_=0,channelRetireSequence_=0; // CONTROL only
    std::vector<Lane> lanes_;
    std::unordered_map<std::uint64_t,std::size_t> controlIndex_; // CONTROL only
    std::vector<Edge> edges_;
    std::vector<std::size_t> renderOrder_,topologicalOrder_;
    std::vector<unsigned char> initialAudible_,soloAncestors_,soloDescendants_;
    std::vector<Word::Snapshot> blockTargets_; // all allocated before RT
    std::vector<float> scratch_;
    std::vector<AutoDuckerKeyEntry> postKeys_;
    std::vector<std::vector<std::size_t>> postKeyPublish_;
    std::vector<AutoDuckerKeyEntry> duckerKeys_; // preallocated, callback-local views
    std::vector<std::uint64_t> sourceBlockTargets_,sourceStagedTargets_; // AUDIO only
    std::unique_ptr<std::atomic<std::uint64_t>> sourceSequence_; // CONTROL publication stamp
    std::uint64_t sourceBlockSequence_=std::numeric_limits<std::uint64_t>::max(); // AUDIO only
    std::vector<armix::dsp::StereoRetimeDelay> edgeDelays_,physicalDelays_,sinkDelays_,externalDelays_;
    std::size_t latencyPreparedBytes_=0,latencyBudget_=0; // immutable CONTROL evidence
    std::unique_ptr<std::atomic<bool>> retimePending_; // allocated only on a retime transaction
    int retimeRemaining_=0; // AUDIO only
    std::vector<std::uint32_t> externalBlockTargets_,externalStagedTargets_; // AUDIO-only writes
    std::unique_ptr<std::atomic<std::uint64_t>> externalSequence_; // CONTROL publication stamp
    std::uint64_t externalBlockSequence_=std::numeric_limits<std::uint64_t>::max(); // AUDIO only
    int latencySamples_=0;
    LatencyPlanSummary latencyPlan_{};
    MonitorLatencyPolicy monitorLatencyPolicy_=MonitorLatencyPolicy::aligned;
    bool alignLiveMonitor_=false;
    std::unique_ptr<ChannelTarget[]> channelTargets_;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    std::unique_ptr<std::atomic<std::uint64_t>[]> sourceTargets_,sourceAppliedTargets_;
    std::unique_ptr<SourceFade[]> sourceFades_;
    std::unique_ptr<SendTarget[]> sendTargets_;
    std::unique_ptr<std::atomic<std::uint32_t>[]> externalTargets_;
    std::unique_ptr<std::atomic<std::uint32_t>[]> externalAppliedTargets_;
    std::unique_ptr<ExternalFade[]> externalFades_;
    int monitorReturnRemaining_=0;
    std::size_t main_=notScheduled,monitor_=notScheduled;
    bool mainMonoAfterFx_=false;
    int capacity_=0,physicalInputs_=0;
    std::array<std::vector<int>,2> sourceTimelines_; // CONTROL-only MAIN/MONITOR retarget fences
    std::vector<int> insertLatencies_; // exact rack delay used by the planner
};
} // namespace armix::mixer
