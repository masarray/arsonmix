// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DynamicEqState.h"
#include "DynamicEqAnalyzer.h"
#include "../FxSpsc.h"
#include <atomic>

namespace armix::builtin_fx::dynamic_eq {
// One serialized non-RT control owner and one exclusive audio owner.
// UI keeps only selection, pending intent and accepted readback; DSP owns
// canonical accepted settings. No GUI callback on audio thread.
class Session final {
    struct Command {
        PreparedBand band{};
        std::uint64_t revision=0;
        bool global=false,enabled=true;
        bool monitorCommand=false;
        PreparedMonitor monitor{};
    };
public:
    struct Readback {
        Snapshot state{};
        std::array<std::uint64_t,bandCount> accepted{};
        std::uint64_t fxRevision=0,monitorRevision=0;
    };
    bool prepare(double rate) noexcept {
        // Stopped/unpublished lifecycle only.
        if(!core_.prepare(rate))return false;
        rate_=rate;pending_={};dirty_={};globalDirty_=false;
        revision_=0;accepted_={};fxRevision_=monitorRevision_=0;elapsed_=0;cursor_=0;monitorDirty_=false;
        analyzer_.reset();telemetry_.store(false,std::memory_order_relaxed);
        desired_={};queued_=0;applied_.store(0,std::memory_order_relaxed);
        Command c;while(commands_.pop(c)){}
        Readback r;while(readbacks_.pop(r)){}
        return true;
    }
    // CONTROL. A valid new intent replaces a not-yet-enqueued one for the
    // same slot. A full queue is not a rejection or a blocking spin.
    bool submitBand(std::size_t slot,const Band& value,std::uint64_t* ticket=nullptr) noexcept {
        PreparedBand p;
        if(!Core::prepareBand(slot,value,rate_,p))return false;
        pending_[slot]={p,++revision_,false,true};dirty_[slot]=true;
        desired_.bands[slot]=value;desired_.bands[slot].present=value.present||value.enabled;
        if(ticket)*ticket=revision_;
        return true;
    }
    void submitFxEnabled(bool enabled,std::uint64_t* ticket=nullptr) noexcept {
        global_={PreparedBand{},++revision_,true,enabled};globalDirty_=true;desired_.enabled=enabled;
        if(ticket)*ticket=revision_;
    }
    bool submitMonitor(const MonitorSettings& value,std::uint64_t* ticket=nullptr) noexcept {
        PreparedMonitor p;if(!Core::validRate(rate_)||!Core::prepareMonitor(value,p))return false;
        monitorPending_={};monitorPending_.revision=++revision_;
        monitorPending_.monitorCommand=true;monitorPending_.monitor=p;monitorDirty_=true;desired_.monitor=value;
        if(ticket)*ticket=revision_;
        return true;
    }
    // CONTROL scheduler / gesture completion. Retry pending at next tick.
    // Round robin prevents a continuously edited low slot starving others.
    void flush() noexcept {
        if(globalDirty_&&enqueue(global_))globalDirty_=false;
        if(monitorDirty_&&enqueue(monitorPending_))monitorDirty_=false;
        for(std::size_t n=0;n<bandCount;++n) {
            const auto i=(cursor_+n)%bandCount;
            if(!dirty_[i])continue;
            if(!enqueue(pending_[i])){cursor_=i;return;}
            dirty_[i]=false;
        }
        cursor_=(cursor_+1)%bandCount;
    }
    bool hasUnqueued() const noexcept {
        return globalDirty_||monitorDirty_||std::any_of(dirty_.begin(),dirty_.end(),[](bool v){return v;});
    }
    bool quiescent() const noexcept {
        return !hasUnqueued()&&queued_==applied_.load(std::memory_order_acquire);
    }
    const ProgramState& desired() const noexcept {return desired_;}
    double rate() const noexcept {return rate_;}
    // Exclusive unpublished lifecycle: validate before any mutation.
    bool restoreUnpublished(const ProgramState& p) noexcept {
        if(!StateCodec::valid(p,rate_)||!quiescent())return false;
        for(std::size_t i=0;i<bandCount;++i)submitBand(i,p.bands[i]);
        submitFxEnabled(p.enabled);
        auto monitor=p.monitor;monitor.delta=false;monitor.solo=-1;
        submitMonitor(monitor);flush();consume();return quiescent();
    }
    void setTelemetryEnabled(bool v) noexcept {
        telemetry_.store(v,std::memory_order_relaxed);
    }
    void setAnalyzerEnabled(bool v) noexcept {analyzer_.enable(v);}
    bool readSpectrum(SpectrumFrame& f) noexcept {return analyzer_.latest(f);}
    void setSpectrumEnabled(bool v) noexcept {analyzer_.spectrumEnabled(v);}
    bool readMeter(MeterFrame& f) noexcept {return analyzer_.latestMeter(f);}
    bool readLatest(Readback& r) noexcept {
        bool changed=false;Readback next;
        for(unsigned n=0;n<4&&readbacks_.pop(next);++n){r=next;changed=true;}
        return changed;
    }
    // AUDIO, including host parked-bypass callback. Bounded drain.
    void consume() noexcept {
        Command c;unsigned n=0;
        for(;n<32&&commands_.pop(c);++n) {
            if(c.monitorCommand){core_.applyMonitor(c.monitor);monitorRevision_=c.revision;}
            else if(c.global){core_.setFxEnabled(c.enabled);fxRevision_=c.revision;}
            else {
                // Prepared edit contains its slot privately; retain explicit
                // slot in the command via a separately transported index.
                // Index is obtained below through a friend-free access API.
                const auto slot=slotOf(c);
                if(slot<bandCount&&core_.apply(c.band))accepted_[slot]=c.revision;
            }
        }
        if(n)applied_.fetch_add(n,std::memory_order_release);
    }
    void processStereo(float* l,float* r,std::size_t frames,
                       const float* scL=nullptr,const float* scR=nullptr) noexcept {
        consume();
        analyzer_.before(l,r,frames,rate_);
        core_.processStereo(l,r,frames,scL,scR);
        analyzer_.after(l,r);
        if(!telemetry_.load(std::memory_order_relaxed)){elapsed_=0;return;}
        const auto interval=static_cast<std::size_t>(std::max(1.,rate_/30.));
        elapsed_=std::min(interval,elapsed_+std::min(interval,frames));
        if(elapsed_>=interval&&readbacks_.canPush()){
            const Readback v{core_.snapshot(),accepted_,fxRevision_,monitorRevision_};
            if(readbacks_.push(v))elapsed_=0;
        }
    }
private:
    bool enqueue(const Command& c) noexcept {
        if(!commands_.push(c))return false;
        ++queued_;return true;
    }
    ProgramState desired_{};
    std::uint32_t queued_=0;
    std::atomic<std::uint32_t> applied_{0};
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    static std::size_t slotOf(const Command& c) noexcept {return c.band.index();}
    static_assert(std::atomic<bool>::is_always_lock_free);
    Core core_{};
    AnalyzerTap analyzer_{};
    double rate_=0.;
    std::uint64_t revision_=0,fxRevision_=0,monitorRevision_=0;
    std::array<std::uint64_t,bandCount> accepted_{};
    std::array<Command,bandCount> pending_{};
    std::array<bool,bandCount> dirty_{};
    Command global_{},monitorPending_{};
    bool globalDirty_=false,monitorDirty_=false;
    std::size_t cursor_=0,elapsed_=0;
    std::atomic<bool> telemetry_{false};
    armix::builtin_fx::FxSpsc<Command,32> commands_{};
    armix::builtin_fx::FxSpsc<Readback,4> readbacks_{};
};
struct ViewModel {
    int selected=-1;
    bool detailsOpen=false;
    Session::Readback accepted{};
    void refresh(Session& s) noexcept {s.readLatest(accepted);}
    void select(int slot) noexcept {
        selected=slot>=0&&slot<static_cast<int>(bandCount)?slot:-1;
        if(selected<0)detailsOpen=false;
    }
};
} // namespace armix::builtin_fx::dynamic_eq
