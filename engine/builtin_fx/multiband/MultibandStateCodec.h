// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MultibandCore.h"
#include <bit>
#include <cstddef>
#include <cstdint>
namespace armix::builtin_fx::multiband {
// Fixed LE schema, independent of ABI. Host owns bypass; solo is transient.
struct StateCodec {
    static constexpr std::size_t legacyBytes=8+6*8+bands*(2*(6*8+1)+3*8+3);
    static constexpr std::size_t bytes=legacyBytes+bands+4+2*8;
    using Payload=std::array<std::uint8_t,bytes>;
    static Payload encode(const Settings& s) noexcept {
        Payload a{};std::size_t i=0;
        const auto u=[&](std::uint64_t v,unsigned n){for(unsigned j=0;j<n;++j)a[i++]=static_cast<std::uint8_t>(v>>(8*j));};
        const auto d=[&](double v){u(std::bit_cast<std::uint64_t>(v),8);};
        const auto stage=[&](const Stage& v){d(v.threshold);d(v.ratio);d(v.knee);d(v.range);d(v.attackMs);d(v.releaseMs);u(v.enabled?1:0,1);};
        u(0x4d424441u,4);u(2,4);
        for(double f:s.crossover)d(f);
        d(s.inputDb);d(s.outputDb);d(s.mix);
        for(const auto& b:s.band){stage(b.compressor);stage(b.limiter);d(b.makeupDb);d(b.mix);d(b.stereoLink);
            u(static_cast<unsigned>(b.detector),1);u(b.bypass?1:0,1);u(b.adaptive?1:0,1);}
        for(const auto& b:s.band)u(b.autoMakeup?1:0,1);
        u(s.midSide?1:0,1);u(s.inputLinked?1:0,1);u(s.outputLinked?1:0,1);d(s.inputRightDb);d(s.outputRightDb);u(s.splitMask,1);
        return a;
    }
    static bool decode(const void* data,std::size_t size,double rate,Settings& out) noexcept {
        if(!data||(size!=bytes&&size!=legacyBytes))return false;
        const auto* a=static_cast<const std::uint8_t*>(data);std::size_t i=0;bool valid=true;
        const auto u=[&](unsigned n){std::uint64_t v=0;for(unsigned j=0;j<n;++j)v|=std::uint64_t(a[i++])<<(8*j);return v;};
        const auto d=[&](){return std::bit_cast<double>(u(8));};
        const auto b=[&](){const auto v=u(1);if(v>1)valid=false;return v==1;};
        const auto stage=[&](Stage& v){v.threshold=d();v.ratio=d();v.knee=d();v.range=d();v.attackMs=d();v.releaseMs=d();v.enabled=b();};
        if(u(4)!=0x4d424441u)return false;
        const auto version=u(4);if(!((version==1&&size==legacyBytes)||(version==2&&size==bytes)))return false;
        Settings s;for(auto& f:s.crossover)f=d();s.inputDb=d();s.outputDb=d();s.mix=d();
        for(auto& v:s.band){stage(v.compressor);stage(v.limiter);v.makeupDb=d();v.mix=d();v.stereoLink=d();
            v.detector=static_cast<Detector>(u(1));v.bypass=b();v.adaptive=b();}
        if(version==2){for(auto& v:s.band)v.autoMakeup=b();s.midSide=b();s.inputLinked=b();s.outputLinked=b();s.inputRightDb=d();s.outputRightDb=d();s.splitMask=static_cast<std::uint8_t>(u(1));}
        else {s.inputRightDb=s.inputDb;s.outputRightDb=s.outputDb;for(const auto& v:s.band)if(v.detector==Detector::envelope)return false;}
        Prepared p;if(!valid||i!=size||!Core::prepareSettings(s,rate,1,p))return false;
        out=s;return true;
    }
};
}
