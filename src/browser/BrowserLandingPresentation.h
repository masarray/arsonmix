// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace armix::browser {
// The existing OSR mailbox may label an all-background paint with the new
// HTTP URL. Sample only candidate first frames, before allocating/copying.
inline bool hasVisibleWebsiteContent(const std::uint32_t* bgra, int w, int h) noexcept {
    if(!bgra||w<2||h<2)return false;
    const int dx=std::max(1,w/64),dy=std::max(1,h/48);
    std::uint32_t reference{};
    bool seeded=false;
    unsigned contrast=0;
    const auto channelDistance=[](std::uint32_t a,std::uint32_t b,int shift) {
        const int x=int((a>>shift)&255),y=int((b>>shift)&255);
        return x>=y?x-y:y-x;
    };
    for(int y=dy/2;y<h;y+=dy)for(int x=dx/2;x<w;x+=dx){
        const auto pixel=bgra[std::size_t(y)*std::size_t(w)+std::size_t(x)];
        if((pixel>>24)<128)continue;
        if(!seeded){reference=pixel;seeded=true;continue;}
        if((channelDistance(pixel,reference,0)>=14||channelDistance(pixel,reference,8)>=14||
            channelDistance(pixel,reference,16)>=14)&&++contrast>=3)return true;
    }
    return false;
}
inline constexpr std::uint32_t landingDissolveMs=1000;
inline float landingWebsiteOpacity(std::uint32_t elapsed,bool motion) noexcept {
    if(!motion||elapsed>=landingDissolveMs)return 1.f;
    const float t=float(elapsed)/float(landingDissolveMs);
    return t*t*(3.f-2.f*t);
}
} // namespace armix::browser
