// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <atomic>
#include "Core.h"
#include "LegacyCore.h"
#include <variant>
#include "../FxSpsc.h"
#include <cstdint>
namespace armix::builtin_fx::enhancer {
// Isolated CONTROL/AUDIO transaction seam. One outstanding command; no
// blocking, no retry on audio, no snapshot of mutable filter history.
class Control final {
public:
    struct Command {std::uint64_t epoch,revision; Parameters params;const std::atomic<uint64_t>* fence=nullptr;uint64_t generation=0;};
    struct Ack {std::uint64_t epoch,revision; bool applied;};
    Control()=default;
    Control(const Control&)=delete;
    Control& operator=(const Control&)=delete;
    // Prepare only when unpublished; construct a fresh Control on epoch change.
    bool prepare(double fs,unsigned channels,std::uint64_t epoch,Parameters p={},bool v2=true) noexcept {
        if(ready_||epoch==0)return false;
        if(!v2)core_.emplace<LegacyCore>();
        if(!std::visit([&](auto& core){return core.prepare(fs,channels,p);},core_))return false;
        epoch_=epoch;accepted_=p;ready_=true;return true;
    }
    // CONTROL thread: one pending request, no overwrite of accepted state.
    bool submit(Command c) noexcept {
        if(!ready_||pending_||c.epoch!=epoch_||c.revision<=acceptedRevision_||!c.params.valid())return false;
        PreparedEdit edit{};edit.command=c;
        if(!Core::prepareTargets(c.params,edit.targets)||!LegacyCore::prepareTargets(c.params,edit.legacy)||!edits_.push(edit))return false;
        pendingCommand_=c;pending_=true;return true;
    }
    // AUDIO thread: at most one edit per block, ACK capacity checked first.
    void consume() noexcept {
        if(!ready_||!acks_.canPush())return;
        PreparedEdit edit{};
        if(edits_.pop(edit)){
            const auto& c=edit.command;
            const bool ok=c.epoch==epoch_&&(!c.fence||c.fence->load(std::memory_order_acquire)==c.generation)&&std::visit([&](auto& core){
                if constexpr(std::is_same_v<std::decay_t<decltype(core)>,Core>)return core.applyPrepared(edit.targets);
                else return core.applyPrepared(edit.legacy);},core_);
            (void)acks_.push({c.epoch,c.revision,ok});
        }
    }
    bool process(float* l,float* r,std::size_t n) noexcept {
        consume();return render(l,r,n);
    }
    // Host calls consume exactly once, including its fully bypassed path.
    bool render(float* l,float* r,std::size_t n) noexcept {
        return ready_&&std::visit([&](auto& core){return core.process(l,r,n);},core_);
    }
    // CONTROL thread: publish accepted values only on matching terminal ACK.
    bool poll(Ack& a) noexcept {
        if(!acks_.pop(a))return false;
        if(pending_&&a.epoch==pendingCommand_.epoch&&a.revision==pendingCommand_.revision){
            if(a.applied){accepted_=pendingCommand_.params;acceptedRevision_=a.revision;}
            pending_=false;
        }
        return true;
    }
    float bassPulse() const noexcept {return std::visit([](const auto& core){return core.bassPulse();},core_);}
    bool quiescent() const noexcept {return !pending_;}
    Parameters accepted() const noexcept {return accepted_;}
    std::uint64_t revision() const noexcept {return acceptedRevision_;}
private:
    std::variant<Core,LegacyCore> core_{};
    struct PreparedEdit {Command command;Core::PreparedTargets targets;LegacyCore::PreparedTargets legacy;};
    FxSpsc<PreparedEdit,2> edits_{};
    FxSpsc<Ack,2> acks_{};
    Parameters accepted_{};
    Command pendingCommand_{};
    std::uint64_t epoch_=0,acceptedRevision_=0;
    bool ready_=false,pending_=false;
};
}
