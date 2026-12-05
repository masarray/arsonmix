// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PresetState.h"
#include <atomic>

namespace rappson {
// Stable session IDs, not host automation parameters. Index zero is the
// exact legacy session behavior. Sound presets intentionally exclude this.
struct SessionProfile {
    unsigned latency=32;
    bool advanced=false;
};
inline constexpr std::array<SessionProfile,8> sessionProfiles{{
    {32,false},{32,true},{20,false},{20,true},{12,false},{12,true},{48,false},{48,true}
}};
inline constexpr std::array<const char*,8> sessionProfileNames{{
    "32ms Legacy","32ms Advanced","20ms Legacy","20ms Advanced",
    "12ms Legacy","12ms Advanced","48ms Legacy","48ms Advanced"
}};
inline constexpr bool validProfile(unsigned id) noexcept {return id<sessionProfiles.size();}
class ProfileSelection final {
public:
    unsigned requested() const noexcept {return requested_.load();}
    int active() const noexcept {return active_.load();}
    bool request(unsigned id) noexcept {
        if(!validProfile(id))return false;
        return requested_.exchange(id)!=id;
    }
    void applied(unsigned id) noexcept {active_.store(validProfile(id)?static_cast<int>(id):-1);}
    void inactive() noexcept {active_.store(-1);}
private:
    static_assert(std::atomic<unsigned>::is_always_lock_free && std::atomic<int>::is_always_lock_free);
    std::atomic<unsigned> requested_{0};
    std::atomic<int> active_{-1};
};
inline std::string encodeSession(const Snapshot& s,unsigned profile){
    if(!validProfile(profile))return {};
    auto body=encodeSnapshot(s);
    if(body.empty()||profile==0)return body;
    return "RAPPSON_SESSION_2\nprofile="+std::to_string(profile)+"\n"+body;
}
inline bool decodeSession(std::string_view text,Snapshot& s,unsigned& profile){
    constexpr std::string_view prefix="RAPPSON_SESSION_2\nprofile=";
    if(text.size()>16384)return false;
    unsigned id=0;
    if(text.starts_with(prefix)){
        text.remove_prefix(prefix.size());
        if(text.size()<2||text[0]<'0'||text[0]>'7'||text[1]!='\n')return false;
        id=static_cast<unsigned>(text[0]-'0');text.remove_prefix(2);
    }
    Snapshot candidate{};
    if(!decodeSnapshot(text,candidate))return false;
    s=candidate;profile=id;return true;
}
}
