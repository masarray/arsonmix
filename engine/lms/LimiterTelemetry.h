// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
namespace armix::lms {
// Coherent 28-bit sequence, three 12-bit 0.05 dB fields. One selected
// stage, peak aggregation at 20 Hz, no new PCM scan.
struct LimiterBucket {
    int period=2400,elapsed=0;float in=0.f,out=0.f,minGain=1.f;std::uint32_t seq=0;bool active=false;
    void prepare(double rate)noexcept{period=std::max(1,int(rate/20.));}
    void clear()noexcept{elapsed=0;in=out=0.f;minGain=1.f;active=false;}
    static float db(float v)noexcept{return 20.f*std::log10(std::max(1.e-6f,v));}
    static std::uint64_t field(float v)noexcept{return static_cast<std::uint64_t>(std::lround(std::clamp(v,0.f,204.75f)*20.f));}
    std::uint64_t push(float a,float b,float gain,int n)noexcept{
        if(n<=0)return 0;
        active=true;in=std::max(in,a);out=std::max(out,b);minGain=std::min(minGain,gain);
        const auto total=std::uint64_t(elapsed)+std::uint64_t(n);
        if(total<std::uint64_t(period)){elapsed=int(total);return 0;}
        elapsed=int(total%std::uint64_t(period));seq=(seq+std::uint32_t(total/std::uint64_t(period)))&0x0fffffffU;if(!seq)seq=1;
        const auto packet=(std::uint64_t(seq)<<36)|(field(db(in)+120.f)<<24)|(field(db(out)+120.f)<<12)|field(-db(minGain));
        in=out=0.f;minGain=1.f;return packet;
    }
};
class LimiterHistory {
public:
    static constexpr std::size_t capacity=120;
    struct Sample {float in=-120.f,out=-120.f,gr=0.f;bool valid=false;};
    static std::uint32_t sequence(std::uint64_t v)noexcept{return std::uint32_t(v>>36);}
    static Sample decode(std::uint64_t v)noexcept{
        const auto x=[](std::uint64_t a){return float(a&4095U)*.05f;};
        return {x(v>>24)-120.f,x(v>>12)-120.f,x(v),sequence(v)!=0};
    }
    // Retain the consumed sequence across stale/invalid display intervals.
    void expire()noexcept{samples_={};next_=0;}
    void reset()noexcept{expire();seq_=0;}
    bool observe(std::uint64_t v)noexcept{
        const auto s=sequence(v);if(!s||s==seq_)return false;if(s<seq_)reset();
        if(seq_)for(std::uint32_t n=0;n<std::min<std::uint32_t>(s-seq_-1,capacity-1);++n)append({});
        append(decode(v));seq_=s;return true;
    }
    Sample at(std::size_t i)const noexcept{return samples_[(next_+i)%capacity];}
    Sample latest()const noexcept{return at(capacity-1);}
private:
    std::array<Sample,capacity> samples_{};std::size_t next_=0;std::uint32_t seq_=0;
    void append(Sample s)noexcept{samples_[next_]=s;next_=(next_+1)%capacity;}
};
}
