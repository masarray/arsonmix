// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace armix::lms::ui::afs {
// Read-only presentation of real analyzer data. UI thread only.
// Source generation/sequence supplied by the host, not fabricated here.
enum class SpectrumSource { pre, post, off };
class SpectrumPresentation final {
public:
    static constexpr std::size_t bins=128;
    using Values=std::array<float,bins>;
    struct Frame {
        Values dbfs{};
        SpectrumSource source=SpectrumSource::pre;
        std::uint64_t generation{},sequence{};
        double receivedSeconds{};
    };
private:
    Values target_{},display_{};
    SpectrumSource source_=SpectrumSource::pre;
    std::uint64_t generation_{},sequence_{};
    double received_=-1.,last_=-1.;
public:
    SpectrumPresentation(){target_.fill(-90.f);display_=target_;}
    void select(SpectrumSource source,std::uint64_t generation) noexcept {
        if(source==source_&&generation==generation_)return;
        source_=source;generation_=generation;sequence_=0;received_=-1.;last_=-1.;
        target_.fill(-90.f);display_=target_;
    }
    bool accept(const Frame& f) noexcept {
        if(source_==SpectrumSource::off||f.source!=source_||f.generation!=generation_||
           !f.sequence||f.sequence<=sequence_||!std::isfinite(f.receivedSeconds)||
           f.receivedSeconds<0.||f.receivedSeconds<received_)return false;
        for(auto v:f.dbfs)if(!std::isfinite(v))return false;
        for(std::size_t i=0;i<bins;++i)target_[i]=std::clamp(f.dbfs[i],-90.f,0.f);
        received_=f.receivedSeconds;sequence_=f.sequence;return true;
    }
    bool fresh(double now) const noexcept {
        return source_!=SpectrumSource::off&&received_>=0.&&now>=received_&&now-received_<=.5;
    }
    bool advance(double now) noexcept {
        if(!std::isfinite(now)||now<0.||now<last_)return false;
        const auto dt=last_<0.?0.:std::min(now-last_,.25);last_=now;
        if(source_==SpectrumSource::off)return false;
        const bool good=fresh(now);
        const float attack=float(-std::expm1(-dt/.060)),release=float(-std::expm1(-dt/.240));
        bool changed=false;
        for(std::size_t i=0;i<bins;++i){
            const float value=good?target_[i]:-90.f;
            const float next=display_[i]+(value-display_[i])*(value>display_[i]?attack:release);
            changed|=std::abs(next-display_[i])>.01f;display_[i]=next;
        }
        return changed;
    }
    // Shape-preserving Hermite tangent (one interval in sample coordinates).
    // Never overshoot a measured local extremum or manufacture a spectral peak.
    static float tangent(const Values& v,std::size_t i) noexcept {
        if(i==0)return v[1]-v[0];
        if(i+1==bins)return v[i]-v[i-1];
        const float a=v[i]-v[i-1],b=v[i+1]-v[i];
        return a*b>0.f?2.f*a*b/(a+b):0.f;
    }
    const Values& values()const noexcept{return display_;}
    SpectrumSource source()const noexcept{return source_;}
};
} // namespace armix::lms::ui::afs
