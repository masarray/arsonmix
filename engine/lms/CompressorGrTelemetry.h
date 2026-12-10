// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace armix::lms {
// AUDIO-owned scalar accumulator: one input per processed block; no extra PCM
// scan. Bucket boundaries are quantized to blocks; peak is never averaged.
struct CompressorGrBucket {
    int period=2400, elapsed=0;
    float peak=0.f;
    std::uint32_t sequence=0;
    void prepare(double rate) noexcept {period=std::max(1,int(rate/20.));elapsed=0;peak=0.f;sequence=0;}
    std::uint64_t push(float gr,int frames) noexcept {
        if(frames<=0)return 0;
        if(std::isfinite(gr))peak=std::max(peak,std::max(0.f,gr));
        const auto total=std::uint64_t(elapsed)+std::uint64_t(frames);
        if(total<std::uint64_t(period)){elapsed=int(total);return 0;}
        elapsed=int(total%std::uint64_t(period));
        sequence+=std::uint32_t(total/std::uint64_t(period));
        if(sequence==0)sequence=1;
        const auto value=(std::uint64_t(sequence)<<32)|std::bit_cast<std::uint32_t>(peak);
        peak=0.f;
        return value;
    }
};
inline std::uint32_t compressorGrSequence(std::uint64_t packet) noexcept {return std::uint32_t(packet>>32);}
inline float compressorGrValue(std::uint64_t packet) noexcept {return std::bit_cast<float>(std::uint32_t(packet));}

// Message-thread presentation only. Missing buckets are gaps, never invented
// zeroes. Source changes reset history outside this class.
class CompressorGrHistory {
public:
    static constexpr std::size_t capacity=120;
    struct Sample {float db=0.f;bool valid=false;};
    // Expiry clears the display but retains the last consumed packet identity.
    // Otherwise a stopped producer's last packet becomes new on the next tick.
    void expire() noexcept {samples_={};next_=0;}
    void reset() noexcept {expire();sequence_=0;}
    bool observe(std::uint64_t packet) noexcept {
        const auto seq=compressorGrSequence(packet);
        if(!seq||seq==sequence_)return false;
        if(sequence_&&seq<sequence_)reset();
        if(sequence_){
            const auto gap=std::min<std::uint32_t>(seq-sequence_-1,std::uint32_t(capacity-1));
            for(std::uint32_t i=0;i<gap;++i)append({});
        }
        const float v=compressorGrValue(packet);
        append({std::isfinite(v)?std::max(0.f,v):0.f,std::isfinite(v)});
        sequence_=seq;return true;
    }
    Sample at(std::size_t i) const noexcept {return samples_[(next_+i)%capacity];}
    Sample latest() const noexcept {return at(capacity-1);}
private:
    std::array<Sample,capacity> samples_{};
    std::size_t next_=0;
    std::uint32_t sequence_=0;
    void append(Sample s) noexcept {samples_[next_]=s;next_=(next_+1)%capacity;}
};
}
