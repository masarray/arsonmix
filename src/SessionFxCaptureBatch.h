// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <utility>

namespace armix::session {
// A file Save targets the mixer workspace, not a transient hardware epoch.
// CONTROL may wait for a device/graph transition and then collect a new,
// exact-generation batch; a genuinely different project must never inherit
// the pending filename or its cached FX bytes.
struct ProjectSaveBinding final {
    enum class Change { same, rebind, differentWorkspace };
    std::uint64_t epoch=0,graph=0,workspace=0;
    bool matchesWorkspace(std::uint64_t current)const noexcept{return workspace==current;}
    Change observe(std::uint64_t currentEpoch,std::uint64_t currentGraph,
                   std::uint64_t currentWorkspace)noexcept {
        if(!matchesWorkspace(currentWorkspace))return Change::differentWorkspace;
        if(epoch==currentEpoch&&graph==currentGraph)return Change::same;
        epoch=currentEpoch;graph=currentGraph;
        return Change::rebind;
    }
};
// One CONTROL-owned snapshot transaction. Each exact live FX lease contributes
// one immutable state. A late/slow slot never consumes another slot's receipt
// twice. This is not a persisted cache: graph/epoch/owner change invalidates it.
template<class State> class SessionFxCaptureBatch final {
public:
    static constexpr std::size_t totalBudget=128u*1024u*1024u;
    static constexpr std::size_t singleBudget=8u*1024u*1024u;
    void bind(std::uint64_t epoch,std::uint64_t revision,const void* bank) {
        if(epoch_!=epoch||revision_!=revision||bank_!=bank){
            clear();epoch_=epoch;revision_=revision;bank_=bank;
            ticket_=++nextTicket_;if(!ticket_)ticket_=++nextTicket_;
        }
    }
    const State* find(const void* lease) const noexcept {
        auto i=states_.find(lease);return i==states_.end()?nullptr:&i->second;
    }
    bool put(const void* lease,State state,std::size_t bytes){
        if(!lease||!bank_||find(lease)||bytes>singleBudget||bytes>totalBudget-bytes_)
            return false;
        states_.emplace(lease,std::move(state));bytes_+=bytes;return true;
    }
    std::size_t size()const noexcept{return states_.size();}
    std::uint64_t ticket()const noexcept{return ticket_;}
    auto take(){auto result=std::move(states_);clear();return result;}
    void clear()noexcept{states_.clear();bytes_=0;epoch_=revision_=ticket_=0;bank_=nullptr;}
private:
    std::map<const void*,State> states_;
    std::size_t bytes_=0;
    inline static std::atomic<std::uint64_t> nextTicket_{0};
    std::uint64_t epoch_=0,revision_=0,ticket_=0;
    const void* bank_=nullptr;
};
}
