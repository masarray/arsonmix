// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "AfsPrecisionNotch.h"
#include <cstdint>

namespace armix::lms::afs {
// Device-independent session settings. No route, mode, epoch, or live slots.
struct Options {
    int profile=0,sensitivity=1,range=0,lift=2;
    bool operator==(const Options&) const = default;
    bool valid() const noexcept {return profile>=0&&profile<=2&&sensitivity>=0&&sensitivity<=2&&range>=0&&range<=2&&lift>=0&&lift<=4;}
    unsigned encode() const noexcept {return unsigned(profile)|(unsigned(sensitivity)<<2)|(unsigned(range)<<4)|(unsigned(lift)<<6);}
    static Options decode(unsigned v) noexcept {return {int(v&3),int((v>>2)&3),int((v>>4)&3),int((v>>6)&7)};}
    double lowHz() const noexcept {return range==0?80.:range==1?160.:500.;}
    double highHz() const noexcept {return range==0?16000.:8000.;}
    int liftSeconds() const noexcept {constexpr int values[]{0,30,120,300,600};return values[lift];}
};
struct SavedSettings {
    Options options{};
    std::array<NotchSpec,12> fixed{};
    bool operator==(const SavedSettings&) const = default;
    bool valid(double rate) const noexcept {
        if(!options.valid())return false;
        for(const auto& s:fixed)if(s!=NotchSpec{}&&!prepare(s,rate))return false;
        return true;
    }
};
inline NotchBank::Bank prepareFixed(const SavedSettings& settings,double rate) noexcept {
    NotchBank::Bank out{};
    for(std::size_t i=0;i<settings.fixed.size();++i)
        if(auto n=prepare(settings.fixed[i],rate))out[i]=*n;
    return out;
}
inline std::array<NotchSpec,12> fixedSpecs(const NotchBank::Bank& bank) noexcept {
    std::array<NotchSpec,12> result{};
    for(std::size_t i=0;i<result.size();++i)if(bank[i].enabled)result[i]=bank[i].spec;
    return result;
}
enum class Edit {freeze,remove,clearLive};
// Worker only. A slot generation identifies its occupant, not the row index.
// Fixed filters cannot be evicted by live recovery; freeze promotes to a free
// fixed slot. Explicit clear/remove are the only other destructive edits.
inline bool editBank(NotchBank::Bank& bank,Edit op,int slot) noexcept {
    if(op==Edit::clearLive){
        bool changed=false;
        for(std::size_t i=12;i<bank.size();++i){changed|=bank[i].enabled;bank[i]={};}
        return changed;
    }
    if(slot<0||slot>=int(bank.size())||!bank[std::size_t(slot)].enabled)return false;
    auto& n=bank[std::size_t(slot)];
    if(op==Edit::remove){n={};return true;}
    if(slot<12)return false;
    for(std::size_t i=0;i<12;++i)if(!bank[i].enabled){bank[i]=n;n={};return true;}
    return false;
}
// Conservative live recovery: continuously quiet PRE band, not a wall-clock
// timeout during programme material or suspended/disconnected PCM.
class QuietRecovery final {
    std::array<std::uint64_t,24> quiet_{};
public:
    void reset() noexcept {quiet_={};}
    void reset(std::size_t i) noexcept {quiet_[i]=0;}
    bool observe(std::size_t i,float db,std::uint64_t frames,double rate,int seconds) noexcept {
        if(i<12||i>=quiet_.size()||!seconds)return false;
        if(!std::isfinite(db)||db> -60.f){quiet_[i]=0;return false;}
        const auto limit=static_cast<std::uint64_t>(rate*seconds);
        quiet_[i]=std::min(limit,quiet_[i]+frames);
        return quiet_[i]>=limit;
    }
};
} // namespace armix::lms::afs
