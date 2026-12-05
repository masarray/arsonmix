// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
namespace rappson {
struct MeterFrame {
    float hz=0,correction=0,input=0,output=0;
    int note=-1;unsigned step=0;bool voiced=false,limited=false,active=false,correctionEnabled=false;
};
class MeterMailbox final {
public:
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    void publish(MeterFrame m)noexcept{
        seq_.fetch_add(1);
        const std::array<float,10> v{m.hz,m.correction,m.input,m.output,static_cast<float>(m.note),
            static_cast<float>(m.step),m.voiced?1.f:0.f,m.limited?1.f:0.f,m.active?1.f:0.f,m.correctionEnabled?1.f:0.f};
        for(unsigned i=0;i<v.size();++i)words_[i].store(std::bit_cast<std::uint32_t>(v[i]));
        seq_.fetch_add(1);
    }
    bool read(MeterFrame& m,std::uint32_t& revision)const noexcept{
        const auto before=seq_.load();if((before&1u)||before==revision)return false;
        std::array<float,10> v{};for(unsigned i=0;i<v.size();++i)v[i]=std::bit_cast<float>(words_[i].load());
        if(seq_.load()!=before)return false;
        m={v[0],v[1],v[2],v[3],static_cast<int>(v[4]),static_cast<unsigned>(v[5]),v[6]>.5f,v[7]>.5f,v[8]>.5f,v[9]>.5f};
        revision=before;return true;
    }
private:
    std::atomic<std::uint32_t> seq_{0};
    std::array<std::atomic<std::uint32_t>,10> words_{};
};
}
