// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstdint>
#include <string_view>

// Development-only contract for a future pinned Chromium/CEF commit hook.
// Never used by the stock CEF production broker; does not execute scripts.
namespace armix::shields::qualification {
using Token=std::array<std::uint8_t,16>;
using Digest=std::array<std::uint8_t,32>;
constexpr std::uint32_t schemaV1=1;
constexpr std::size_t maxSourceBytes=256*1024;
struct Stamp {
    Token document;              // Chromium browser-issued DocumentToken
    Digest profile;              // verified compiled profile SHA-256, provenance
    std::uint64_t policyEpoch;   // exact browser final-commit snapshot, nonzero
    std::string_view origin;     // canonical url::Origin::Serialize(), not URL
};
struct Plan {
    std::uint32_t schema=schemaV1;
    Stamp stamp{};
    bool enabled{};
    std::string_view defaultScript;
    std::string_view additionalScript;
};
struct Context {
    Stamp commitStamp{};         // trusted immutable document commit metadata
    Token liveDocument{};        // WebDocument::Token()
    std::string_view liveOrigin; // actual DOM security origin, canonical
    bool mainWorld{}, outermost{}, opaque{}, scriptsAllowed{};
};
enum class Result { ready, disabled, wrongWorld, wrongDocument, wrongOrigin,
                    invalidPlan, stalePolicy, profileMismatch, alreadyConsumed };
template<std::size_t N> constexpr bool nonzero(const std::array<std::uint8_t,N>& x) noexcept {
    for(auto b:x)if(b)return true;
    return false;
}
constexpr bool originShape(std::string_view x) noexcept {
    const auto prefix=x.starts_with("https://")?8u:x.starts_with("http://")?7u:0u;
    if(!prefix||x.size()<=prefix||x.size()>2048)return false;
    for(char c:x.substr(prefix))if(c<=32||c>=127||c=='/'||c=='\\'||c=='?'||c=='#'||c=='@')return false;
    return true; // caller must use Chromium's canonical tuple, not parse here
}
constexpr Result admit(const Plan& p,const Context& c,bool consumed) noexcept {
    if(!c.mainWorld||!c.outermost)return Result::wrongWorld;
    if(consumed)return Result::alreadyConsumed;
    if(c.opaque||!originShape(c.liveOrigin)||!originShape(p.stamp.origin)||
       p.stamp.origin!=c.liveOrigin||c.commitStamp.origin!=c.liveOrigin)return Result::wrongOrigin;
    if(!nonzero(c.liveDocument)||p.stamp.document!=c.liveDocument||
       c.commitStamp.document!=c.liveDocument)return Result::wrongDocument;
    if(p.schema!=schemaV1||!nonzero(p.stamp.profile)||!nonzero(c.commitStamp.profile)||
       p.defaultScript.size()>maxSourceBytes||p.additionalScript.size()>maxSourceBytes-p.defaultScript.size()||
       p.defaultScript.find('\0')!=std::string_view::npos||p.additionalScript.find('\0')!=std::string_view::npos)
        return Result::invalidPlan;
    if(p.stamp.profile!=c.commitStamp.profile)return Result::profileMismatch;
    if(!p.stamp.policyEpoch||p.stamp.policyEpoch!=c.commitStamp.policyEpoch)return Result::stalePolicy;
    if(!p.enabled||!c.scriptsAllowed||(p.defaultScript.empty()&&p.additionalScript.empty()))return Result::disabled;
    return Result::ready;
}
// A slot belongs to one DocumentState. Never clone it to replacement documents.
// Mark consumed before execution; parser/context recreation cannot repeat it.
struct Slot {
    bool consumed{};
    constexpr Result take(const Plan& plan,const Context& context) noexcept {
        const auto r=admit(plan,context,consumed);
        if(r==Result::ready||r==Result::disabled)consumed=true;
        return r;
    }
};
}
