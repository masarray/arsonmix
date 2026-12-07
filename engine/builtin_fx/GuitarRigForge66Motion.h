// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace armix::builtin_fx::forge66 {
// Pure presentation state: no processor writes, allocations or wall-clock dependency.
inline constexpr std::uint32_t transitionMs=140;
inline float targetStrength(bool selected,bool hover,bool down) noexcept {
    // Selection illumination is exclusive; a hover cannot masquerade as selection.
    (void)hover;
    return selected?(down?.80f:1.f):0.f;
}
inline constexpr bool selectedDevice(unsigned module,unsigned focus) noexcept {return module==focus;}
inline constexpr float navX(float tab) noexcept {return 25.f+181.f*tab;}
struct OpticalTransition {
    float from=0.f,to=0.f;
    std::uint32_t started=0;
    void reset(float value) noexcept {from=to=value;}
    float value(std::uint32_t now) const noexcept {
        if(from==to)return to;
        const auto elapsed=now-started;
        if(elapsed>=transitionMs)return to;
        const float u=float(elapsed)/float(transitionMs);
        const float inv=1.f-u;
        return from+(to-from)*(1.f-inv*inv*inv);
    }
    bool active(std::uint32_t now) const noexcept {return from!=to&&now-started<transitionMs;}
    bool retarget(float next,std::uint32_t now) noexcept {
        if(to==next)return false;
        from=value(now);to=next;started=now;return true;
    }
};
inline double detent(double proposed,double neutral,bool dragging,bool fine) noexcept {
    // Snap only ordinary gestures near the *actual parameter default*.
    // Fine mode and non-drag updates never change the supplied value.
    return dragging&&!fine&&std::abs(proposed-neutral)<=.0075?neutral:proposed;
}
inline int endpointLevel(int segments,bool live,bool hostWet) noexcept {
    return live&&hostWet?std::clamp(segments,0,16):0;
}
}
