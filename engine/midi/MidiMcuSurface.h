// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MidiControlCore.h"
// Explicitly paired touch-reporting MCU short-message subset, no SysEx.
namespace armix::midi {
enum class McuKind { touch, fader, pan, mute, solo, bank };
struct McuCommand {McuKind kind;uint8_t strip=0;double value=0;};
inline uint32_t mcuFaderWord(uint8_t strip,double value)noexcept{
    if(strip>8||!std::isfinite(value))return 0;
    const auto n=static_cast<uint32_t>(std::lround(std::clamp(value,0.,1.)*16383.));
    return uint32_t(0xe0|strip)|((n&127)<<8)|((n>>7)<<16);
}
inline uint32_t mcuRingWord(uint8_t strip,double value)noexcept{
    if(strip>7||!std::isfinite(value))return 0;
    const auto n=static_cast<uint32_t>(std::lround(std::clamp(value,0.,1.)*10.))+1;
    return 0xb0u|(uint32_t(0x30+strip)<<8)|((0x10u|n)<<16);
}
inline uint32_t mcuLedWord(uint8_t strip,Param p,bool on)noexcept{
    if(strip>7||(p!=Param::mute&&p!=Param::solo))return 0;
    return 0x90u|(uint32_t((p==Param::mute?0x10:8)+strip)<<8)|(uint32_t(on?127:0)<<16);
}
class McuSurface {
    uint64_t binding_=0,generation_=0,last_=0,floor_=0;
    std::array<bool,9> touched_{},armed_{};
    std::array<bool,128> pressed_{};
public:
    void attach(uint64_t binding,uint64_t generation,uint64_t floor)noexcept{
        binding_=binding;generation_=generation;last_=floor;floor_=floor;
        touched_.fill(false);armed_.fill(false);pressed_.fill(false);
    }
    void fence(uint64_t floor)noexcept{
        // Keep physical touch information even across a bank switch.
        // Old motion cannot target the new bank until release/re-touch.
        // Preserve held buttons: a repeated Note On across a bank/context
        // change must not become a new rising edge.
        floor_=std::max(floor_,floor);armed_.fill(false);
    }
    bool motorAllowed(uint8_t strip)const noexcept{return strip<9&&!touched_[strip];}
    std::optional<McuCommand> receive(Packet p)noexcept{
        if(!binding_||p.binding!=binding_||p.generation!=generation_||p.sequence<=last_||p.a>127||p.b>127)return {};
        last_=p.sequence;
        const auto kind=p.status&0xf0,channel=p.status&15;
        const bool note=(kind==0x90||kind==0x80)&&channel==0;
        const bool down=kind==0x90&&p.b!=0;
        // Process touch state even for pre-switch packets; do not arm
        // performance from them. No motor command while physically touched.
        if(note&&p.a>=0x68&&p.a<=0x70){
            const auto i=uint8_t(p.a-0x68);
            if(touched_[i]==down)return {};
            touched_[i]=down;armed_[i]=down&&p.sequence>floor_;
            return McuCommand{McuKind::touch,i,down?1.:0.};
        }
        // Consume pre-fence button levels without dispatching their actions.
        // In particular, a queued release must clear a held button.
        bool rising=false;
        if(note){rising=down&&!pressed_[p.a];pressed_[p.a]=down;}
        if(p.sequence<=floor_)return {};
        if(kind==0xe0&&channel<=8&&touched_[channel]&&armed_[channel])
            return McuCommand{McuKind::fader,uint8_t(channel),double(p.a|(uint16_t(p.b)<<7))/16383.};
        if(channel!=0)return {};
        if(kind==0xb0&&p.a>=0x10&&p.a<=0x17){
            const auto delta=relativeDelta(Mode::relativeSignMagnitude,p.b);
            if(delta)return McuCommand{McuKind::pan,uint8_t(p.a-0x10),double(delta)/64.};
            return {};
        }
        if(!note)return {};
        if(!rising)return {};
        if(p.a>=8&&p.a<=15)return McuCommand{McuKind::solo,uint8_t(p.a-8)};
        if(p.a>=16&&p.a<=23)return McuCommand{McuKind::mute,uint8_t(p.a-16)};
        if(p.a==0x2e||p.a==0x2f)return McuCommand{McuKind::bank,0,p.a==0x2e?-1.:1.};
        return {};
    }
};
} // namespace armix::midi
