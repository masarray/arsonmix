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
// Single audio-owner writer; independent message-thread cursors. Each slot
// is coherently published and independently verified. A stalled UI cannot
// block audio or silently concatenate observations across an overrun.
class MeterMailbox final {
public:
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    static constexpr std::uint32_t capacity=64;
    void publish(MeterFrame m)noexcept{
        const auto serial=published_.load()+1u;
        auto& slot=slots_[serial%capacity];
        slot.tag.store(~serial);
        const std::array<float,10> v{m.hz,m.correction,m.input,m.output,static_cast<float>(m.note),
            static_cast<float>(m.step),m.voiced?1.f:0.f,m.limited?1.f:0.f,m.active?1.f:0.f,m.correctionEnabled?1.f:0.f};
        for(unsigned i=0;i<v.size();++i)slot.words[i].store(std::bit_cast<std::uint32_t>(v[i]));
        slot.tag.store(serial);
        published_.store(serial);
    }
    // Retain latest-snapshot contract for host/model callers.
    bool read(MeterFrame& m,std::uint32_t& revision)const noexcept{
        const auto newest=published_.load();
        return newest!=revision&&readSlot(newest,m,revision);
    }
    bool readNext(MeterFrame& m,std::uint32_t& revision,bool& overrun)const noexcept{
        const auto newest=published_.load(),delta=newest-revision;
        if(!delta)return false;
        const bool lost=delta>capacity;
        const auto serial=lost?newest-capacity+1u:revision+1u;
        if(!readSlot(serial,m,revision))return false;
        overrun=lost;return true;
    }
private:
    struct Slot {
        std::atomic<std::uint32_t> tag{0};
        std::array<std::atomic<std::uint32_t>,10> words{};
    };
    bool readSlot(std::uint32_t serial,MeterFrame& m,std::uint32_t& revision)const noexcept{
        const auto& slot=slots_[serial%capacity];
        if(slot.tag.load()!=serial)return false;
        std::array<float,10> v{};for(unsigned i=0;i<v.size();++i)v[i]=std::bit_cast<float>(slot.words[i].load());
        if(slot.tag.load()!=serial)return false;
        m={v[0],v[1],v[2],v[3],static_cast<int>(v[4]),static_cast<unsigned>(v[5]),v[6]>.5f,v[7]>.5f,v[8]>.5f,v[9]>.5f};
        revision=serial;return true;
    }
    std::atomic<std::uint32_t> published_{0};
    std::array<Slot,capacity> slots_{};
};
}
