// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../src/ArSonFloatingCloseButton.h"
#include "../../src/FxCaptionPower.h"
#include <array>
#include <cstdint>

namespace armix::builtin_fx::antivals_caption {
// Actual shared JUCE button artwork, rendered into a small immutable ARGB
// sprite per state on the message thread. GDI+ consumes the same artwork in
// AntiVals' native child HWND; no sibling HWND overlay or second titlebar.
inline constexpr int spriteExtent=48;
inline const std::uint32_t* pixels(bool close,int state,bool hover,bool down){
    constexpr int pointerStates=3,powerStates=4;
    struct Sprite {std::array<std::uint32_t,spriteExtent*spriteExtent> argb{};bool made=false;};
    // Shared across instances. First use and all reads are message-thread only.
    static std::array<Sprite,pointerStates*(powerStates+1)> cache{};
    state=juce::jlimit(-1,2,state);
    if(!close&&state!=0&&state!=1)hover=down=false;
    const int pointer=down?2:hover?1:0;
    auto& s=cache[std::size_t((close?powerStates:state+1)*pointerStates+pointer)];
    if(!s.made){
        juce::Image image(juce::Image::ARGB,spriteExtent,spriteExtent,true);
        {
            juce::Graphics g(image);g.addTransform(juce::AffineTransform::scale(2.f));
            if(close){
                armix::ui::FloatingCloseButton button("Close AntiVals");
                button.setSize(24,24);button.paintButton(g,hover,down);
            }else{
                using P=armix::ui::FxCaptionPower;
                const auto readback=state==0?P::active:state==1?P::bypassed:state==2?P::inheritedBypass:P::unavailable;
                armix::ui::paintFxCaptionPower(g,{0.f,0.f,24.f,24.f},readback,hover,down,false);
            }
        }
        for(int y=0;y<spriteExtent;++y)for(int x=0;x<spriteExtent;++x)
            s.argb[std::size_t(y*spriteExtent+x)]=image.getPixelAt(x,y).getARGB();
        s.made=true;
    }
    return s.argb.data();
}
}

