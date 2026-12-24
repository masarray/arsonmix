// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Control.h"
#include "StateCodec.h"
#include <atomic>
#include <optional>
namespace armix::builtin_fx::enhancer {
// Prepared native lease seam; one CONTROL producer, one existing AUDIO owner.
// Lifecycle methods require unpublished/quiescent ownership. No callback
// allocation or locks. Telemetry is request-driven, never a GUI-rate loop.
class Insert final {
public:
    struct Observation {
        std::uint64_t epoch=0,frames=0;
        float peakL=0,peakR=0;
        bool bypassed=false;
        float bassPulse=0;
    };
    static_assert(std::atomic<bool>::is_always_lock_free);
    bool prepare(double fs,unsigned channels,std::uint64_t epoch,Parameters p={},bool v2=true) noexcept {
        if(sealed_||control_||!epoch||!p.valid())return false;
        control_.emplace();
        if(!control_->prepare(fs,channels,epoch,p,v2)){control_.reset();return false;}
        fs_=fs;channels_=channels;epoch_=epoch;v2_=v2;
        observationBudget_=static_cast<std::size_t>(fs*.2);return true;
    }
    bool restore(const void* data,std::size_t size) noexcept {
        Parameters p;
        if(sealed_||!control_||!control_->quiescent()||!StateCodec::decode(data,size,p))return false;
        control_.reset();control_.emplace();
        if(!control_->prepare(fs_,channels_,epoch_,p,v2_)){control_.reset();return false;}
        return true;
    }
    bool ready() const noexcept {return control_.has_value();}
    void seal() noexcept {sealed_=true;}
    bool submit(Control::Command c) noexcept {return control_&&control_->submit(c);}
    bool poll(Control::Ack& a) noexcept {return control_&&control_->poll(a);}
    bool quiescent() const noexcept {return control_&&control_->quiescent();}
    Parameters accepted() const noexcept {return control_?control_->accepted():Parameters{};}
    std::uint64_t epoch() const noexcept {return epoch_;}
    std::uint64_t revision() const noexcept {return control_?control_->revision():0;}
    bool save(StateCodec::Bytes& out) const noexcept {return quiescent()&&StateCodec::encode(accepted(),out);}
    void consume() noexcept {if(control_)control_->consume();}
    void onBypass(bool requested,bool fully) noexcept {
        const bool next=requested||fully;
        if(next!=bypassed_)peakL_=peakR_=0;
        bypassed_=next;fullyBypassed_=fully;
    }
    void requestObservation() noexcept {requested_.store(true,std::memory_order_release);}
    bool pollObservation(Observation& out) noexcept {
        Observation v;bool ok=false;
        // Fixed queue capacity; bound drain even if AUDIO publishes concurrently.
        for(unsigned i=0;i<2&&observations_.pop(v);++i){out=v;ok=true;}
        return ok;
    }
    bool process(float* l,float* r,std::size_t n) noexcept {
        if(!control_||!n)return false;
        if(!fullyBypassed_)consume(); // host already drains when fully bypassed
        if(!control_->render(l,r,n))return false;
        frames_+=static_cast<std::uint64_t>(n);
        // Peak over the entire subscribed interval, not just one sampled
        // callback. Auto-expire after 200 ms without GUI requests, so closed
        // editors have no per-sample meter scan cost. No added PCM latency.
        const bool publish=observations_.canPush()&&requested_.exchange(false,std::memory_order_acq_rel);
        if(publish)observationRemaining_=observationBudget_;
        if(observationRemaining_){
            if(!bypassed_){
                for(std::size_t i=0;i<n;++i){
                    peakL_=std::max(peakL_,std::abs(l[i]));
                    peakR_=std::max(peakR_,std::abs(channels_==2?r[i]:l[i]));
                }
            }
            observationRemaining_-=std::min(n,observationRemaining_);
        }
        if(publish){
            (void)observations_.push({epoch_,frames_,peakL_,peakR_,bypassed_,bypassed_?0.f:control_->bassPulse()});
            peakL_=peakR_=0;
        }else if(!observationRemaining_)peakL_=peakR_=0;
        return true;
    }
private:
    std::optional<Control> control_;
    FxSpsc<Observation,2> observations_{};
    std::atomic<bool> requested_{false};
    double fs_=0;unsigned channels_=0;std::uint64_t epoch_=0,frames_=0;
    std::size_t observationBudget_=0,observationRemaining_=0;
    float peakL_=0,peakR_=0;
    bool v2_=true,sealed_=false,bypassed_=false,fullyBypassed_=false;
};
}
