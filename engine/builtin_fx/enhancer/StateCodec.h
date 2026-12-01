// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Parameters.h"
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
namespace armix::builtin_fx::enhancer {
// Stable little-endian state. No native padding, pointers, DSP history,
// preset IDs, transient UI state or graph bypass flag in the payload.
struct StateCodec final {
    using Bytes=std::array<std::uint8_t,32>;
    static_assert(sizeof(float)==4&&std::numeric_limits<float>::is_iec559);
    static bool encode(Parameters p,Bytes& out) noexcept {
        if(!p.valid())return false;
        Bytes b{};b[0]='A';b[1]='E';b[2]='N';b[3]='H';b[4]=1;b[5]=p.smart?1:0;
        const std::array<float,6> values{p.amount,p.bass,p.body,p.detail,p.width,p.trimDb};
        for(std::size_t i=0;i<values.size();++i){
            const auto u=std::bit_cast<std::uint32_t>(values[i]);
            for(unsigned j=0;j<4;++j)b[8+4*i+j]=static_cast<std::uint8_t>(u>>(8*j));
        }
        out=b;return true;
    }
    static bool decode(const void* data,std::size_t size,Parameters& out) noexcept {
        if(!data||size!=Bytes{}.size())return false;
        Bytes b{};std::memcpy(b.data(),data,b.size());
        if(b[0]!='A'||b[1]!='E'||b[2]!='N'||b[3]!='H'||b[4]!=1||b[5]>1||b[6]||b[7])return false;
        std::array<float,6> v{};
        for(std::size_t i=0;i<v.size();++i){
            std::uint32_t u=0;for(unsigned j=0;j<4;++j)u|=std::uint32_t(b[8+4*i+j])<<(8*j);
            v[i]=std::bit_cast<float>(u);
        }
        Parameters p{v[0],v[1],v[2],v[3],v[4],v[5],b[5]!=0};
        if(!p.valid())return false;
        out=p;return true;
    }
};
}
