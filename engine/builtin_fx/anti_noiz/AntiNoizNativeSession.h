// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "AntiNoizNativeState.h"
#include <memory>
namespace armix::builtin_fx::anti_noiz {
// Native lifetime seam. CONTROL owns construction, restore, submit/poll and
// accepted settings. AUDIO alone owns histories and bypass. Host lease fences
// ChannelId/instance/epoch; a published session is never re-prepared in place.
class NativeSession final {
public:
    enum class LearnStatus { Idle, Learning, Accepted, Rejected, Cancelled };
    struct Snapshot : Control::Snapshot {
        LearnStatus learnStatus=LearnStatus::Idle;
        bool rackBypassed=false;
        std::uint64_t serial=0;
        Core::Spectrum spectrum{};
    };
    // Immediate pause cleanup and a bounded spectral starter for microphone roles.
    static constexpr Core::Settings roomStarter() noexcept {
        Core::Settings s{};
        s.silenceDb=0.f; // one pause path, not two gates in series
        s.manual.enabled=true;
        s.manual.thresholdDb=-50.f;s.manual.ratio=2.5f;s.manual.rangeDb=18.f;
        s.manual.attackMs=3.f;s.manual.holdMs=145.f;s.manual.releaseMs=220.f;
        s.manual.kneeDb=8.f;s.vocalProtection=.72f;
        return s;
    }
    explicit NativeSession(bool startWithRoomProfile=false) noexcept
        : accepted_(startWithRoomProfile?roomStarter():Core::Settings{}),
          freshRoomStarter_(startWithRoomProfile),useFactory_(startWithRoomProfile) {}
    bool prepare(double rate,int channels,Core::SourceRole role=Core::SourceRole::Unknown) {
        if(sealed_||pending_)return false;
        ready_=false;
        auto next=std::make_unique<Control>();
        if(!next->prepare(rate,channels,role)||!next->stageUnpublished(accepted_))return false;
        next->useUnpublishedFactoryProfile(useFactory_);
        Snapshot stale;while(telemetry_.pop(stale)){}
        fx_=std::move(next);rate_=rate;channels_=channels;
        status_=LearnStatus::Idle;rackBypassed_=fully_=preConsumed_=false;
        interval_=static_cast<int>(rate/20.);remaining_=1;serial_=0;
        autoRemaining_=freshRoomStarter_&&(role==Core::SourceRole::Unknown||role==Core::SourceRole::SpeechMic)
            ? static_cast<int>(rate*12.) : 0;
        autoQuiet_=autoWindowCount_=0;autoPower_={};autoLearning_=false;
        observed_=nativeSnapshot();ready_=true;return true;
    }
    void release() noexcept {ready_=false;}
    bool ready() const noexcept {return ready_;}
    int latency() const noexcept {return ready_?(rate_>48000.?512:256):0;}
    double rate() const noexcept {return rate_;}
    int channels() const noexcept {return channels_;}
    void seal() noexcept {sealed_=true;}
    bool quiescent() const noexcept {return pending_==0;}
    Core::Settings acceptedSettings() const noexcept {return accepted_;}
    bool savesFactoryProfile() const noexcept {return useFactory_;}
    bool restore(std::span<const std::uint8_t> bytes) noexcept {
        if(sealed_||pending_)return false;
        Core::Settings s;
        bool factory=false;
        if(!NativeState::decode(bytes,s,&factory))return false;
        if(ready_&&!fx_->stageUnpublished(s))return false;
        if(ready_)fx_->useUnpublishedFactoryProfile(factory);
        useFactory_=factory;accepted_=s;freshRoomStarter_=false;autoRemaining_=autoQuiet_=0;autoLearning_=false;
        if(ready_)observed_=nativeSnapshot();
        return true;
    }
    bool submit(Control::Command c) noexcept {
        if(!ready_||pending_||!c.id||!fx_->submit(c))return false;
        pending_=c.id;pendingKind_=c.kind;return true;
    }
    bool poll(Control::Completion& ack) noexcept {
        if(!fx_||!fx_->poll(ack))return false;
        if(ack.id==pending_){if(ack.applied){accepted_=ack.state.settings;if(pendingKind_==Control::Kind::clearProfile)useFactory_=false;}pending_=0;}
        return true;
    }
    bool pollTelemetry(Snapshot& s) noexcept {
        if(!telemetry_.pop(s))return false;
        observed_=s;return true;
    }
    // CONTROL-only last observation; ACK is the durable parameter authority.
    Snapshot observed() const noexcept {return observed_;}
    void onBypass(bool requested,bool fully) noexcept {
        if(!ready_)return;
        if(requested&&!rackBypassed_){fx_->cancelAudition();autoRemaining_=0;autoLearning_=false;}
        if(requested&&!rackBypassed_&&fx_->learning()){
            fx_->cancelNativeLearn();status_=LearnStatus::Cancelled;
        }
        rackBypassed_=requested;fully_=fully;preConsumed_=fully;
    }
    void consume() noexcept {
        if(!ready_)return;
        const bool before=fx_->learning(),hadProfile=fx_->hasProfile();
        if(rackBypassed_)fx_->consumeWhileRackBypassed();
        else if(fx_->consume(autoLearning_)){
            // Accepted user commands own the profile decision from here on.
            autoLearning_=false;autoRemaining_=0;
        }
        const bool after=fx_->learning();
        if(!before&&after)status_=LearnStatus::Learning;
        if(before&&!after)status_=LearnStatus::Cancelled;
        if(hadProfile&&!fx_->hasProfile()&&!after)status_=LearnStatus::Idle;
    }
    void process(float* l,float* r,int n) noexcept {
        if(!ready_||n<=0)return;
        const bool consumed=preConsumed_;preConsumed_=false;
        if(!consumed)consume();
        serviceAutoProfile(l,r,n);
        const bool before=fx_->learning();
        // Fully bypassed: reuse the existing delayed-unity WOLA fast path.
        // During the host fade, keep normal wet DSP; the host owns crossfade.
        fx_->processNativeAudio(l,r,n,fully_);
        if(before&&!fx_->learning()){
            status_=fx_->lastNativeLearnQualified()?LearnStatus::Accepted:LearnStatus::Rejected;
            if(autoLearning_){autoLearning_=false;autoRemaining_=0;}
        }
        if(n>=remaining_){
            remaining_=interval_-(n-remaining_)%interval_;
            ++serial_;
            if(telemetry_.canPush())(void)telemetry_.push(nativeSnapshot());
        }else remaining_-=n;
    }
private:
    void serviceAutoProfile(const float* l,const float* r,int n) noexcept {
        if(!autoRemaining_||rackBypassed_||!l||(channels_==2&&!r))return;
        autoRemaining_-=std::min(autoRemaining_,n);
        constexpr float maxPeak=.01122f; // -39 dBFS
        constexpr float maxPower=1.e-5f; // -50 dBFS over a 50 ms window
        constexpr float minPower=1.5849e-8f; // -78 dBFS: not a muted input
        const int window=static_cast<int>(rate_*.05);
        bool usable=autoRemaining_!=0;
        for(int i=0;i<n&&usable;++i){
            const float left=l[i],right=channels_==2?r[i]:left;
            usable=std::abs(left)<=maxPeak&&std::abs(right)<=maxPeak;
            autoPower_[0]+=double(left)*left;autoPower_[1]+=double(right)*right;
            if(++autoWindowCount_==window){
                const auto power=std::max(autoPower_[0],autoPower_[1])/double(window);
                usable=usable&&power>=minPower&&power<=maxPower;
                autoPower_={};autoWindowCount_=0;
                if(usable&&!autoLearning_)autoQuiet_+=window;
            }
        }
        if(!usable){
            autoQuiet_=autoWindowCount_=0;autoPower_={};
            if(autoLearning_){
                fx_->cancelNativeLearn();
                autoLearning_=false;status_=LearnStatus::Idle;
            }
            return;
        }
        if(autoLearning_)return;
        if(autoQuiet_>=static_cast<int>(rate_*.5)&&fx_->beginNativeLearn()){
            autoLearning_=true;status_=LearnStatus::Learning;
        }
    }
    Snapshot nativeSnapshot() const noexcept {
        return {fx_->snapshot(),status_,rackBypassed_,serial_,fx_->spectrum()};
    }
    std::unique_ptr<Control> fx_;
    Core::Settings accepted_{};
    bool freshRoomStarter_=false,autoLearning_=false,useFactory_=false;
    Control::Kind pendingKind_=Control::Kind::settings;
    int autoRemaining_=0,autoQuiet_=0,autoWindowCount_=0;
    std::array<double,2> autoPower_{};
    Snapshot observed_{};
    // Native path uses this extended telemetry queue instead of Control's
    // standalone queue; no duplicate publication or readback authority.
    FxSpsc<Snapshot,2> telemetry_{};
    std::uint64_t pending_=0,serial_=0;
    double rate_=0.;
    int channels_=0,interval_=2400,remaining_=1;
    LearnStatus status_=LearnStatus::Idle;
    bool ready_=false,sealed_=false,preConsumed_=false,rackBypassed_=false,fully_=false;
};
}
