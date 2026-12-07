// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DynamicEqCore.h"
namespace armix::builtin_fx::dynamic_eq {
struct ProgramState {
    std::array<Band,bandCount> bands{};
    MonitorSettings monitor{};
    bool enabled=true;
};
// Versioned LE wire format, not a compiler struct. Solo/Delta are audition
// modes and must never be restored into a live show.
struct StateCodec {
    static constexpr std::size_t size=8+bandCount*60+16;
    using Bytes=std::array<std::uint8_t,size>;
    static bool valid(const ProgramState& p,double rate) noexcept {
        if(!Core::validRate(rate))return false;
        PreparedMonitor monitor;if(!Core::prepareMonitor(p.monitor,monitor))return false;
        for(std::size_t i=0;i<bandCount;++i){
            PreparedBand b;if(!Core::prepareBand(i,p.bands[i],rate,b))return false;
        }
        return true;
    }
    static Bytes encode(const ProgramState& p) noexcept {
        Bytes out{};out[0]='D';out[1]='E';out[2]='Q';out[3]='1';out[4]=p.enabled;
        std::size_t at=8;
        auto put=[&](double v){auto n=std::bit_cast<std::uint64_t>(v);for(unsigned i=0;i<8;++i)out[at++]=std::uint8_t(n>>(8*i));};
        for(const auto& b:p.bands){
            out[at++]=b.present||b.enabled;out[at++]=b.enabled;out[at++]=b.dynamicsEnabled;
            out[at++]=static_cast<std::uint8_t>(b.shape)|(static_cast<std::uint8_t>(b.detector)<<4);
            put(b.frequency);put(b.gain);put(b.q);put(b.range);put(b.threshold);put(b.attackMs);put(b.releaseMs);
        }
        put(p.monitor.amount);put(p.monitor.outputDb);return out;
    }
    static bool decode(const void* data,std::size_t bytes,double rate,ProgramState& out) noexcept {
        if(!data||bytes!=size)return false;
        const auto* in=static_cast<const std::uint8_t*>(data);
        if(in[0]!='D'||in[1]!='E'||in[2]!='Q'||in[3]!='1'||in[4]>1||in[5]||in[6]||in[7])return false;
        ProgramState p;p.enabled=in[4]!=0;std::size_t at=8;
        auto get=[&](){std::uint64_t v=0;for(unsigned i=0;i<8;++i)v|=std::uint64_t(in[at++])<<(8*i);return std::bit_cast<double>(v);};
        for(auto& b:p.bands){
            const auto present=in[at++],enabled=in[at++],dyn=in[at++],shape=in[at++];
            if(present>1||enabled>1||dyn>1||(enabled&&!present)||(shape&0xe0u))return false;
            b.present=present!=0;b.enabled=enabled!=0;b.dynamicsEnabled=dyn!=0;
            b.shape=static_cast<Shape>(shape&15u);b.detector=static_cast<Detector>(shape>>4);
            b.frequency=get();b.gain=get();b.q=get();b.range=get();b.threshold=get();b.attackMs=get();b.releaseMs=get();
        }
        p.monitor.amount=get();p.monitor.outputDb=get();
        if(!valid(p,rate))return false;
        out=p;return true;
    }
};
}
