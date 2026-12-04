// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace armix::rt
{
// Approximate callback budget distribution. Exactly one audio producer.
// Relaxed atomics permit a nonblocking, slightly non-transactional UI snapshot.
// Bucket upper bounds are fractions of the negotiated callback deadline.
class RealtimeHealthHistogram final
{
public:
    static constexpr std::array<double, 12> bounds {
        0.01,0.02,0.04,0.08,0.12,0.20,0.30,0.40,0.55,0.70,0.85,1.0
    };
    struct Snapshot
    {
        std::array<std::uint64_t,13> counts {};
        std::uint64_t total = 0;
        double p95Ceiling = 0.0, p99Ceiling = 0.0;
        std::array<std::uint64_t,4> phaseObserved{},phaseOverBudget{};
    };
    // CONTROL only: compare two cumulative readbacks from the same externally
    // validated render scope. Bucket counts are approximate at snapshot edges.
    static bool interval(const Snapshot& first,const Snapshot& last,Snapshot& result) noexcept
    {
        Snapshot delta;
        for(unsigned i=0;i<delta.counts.size();++i){
            if(last.counts[i]<first.counts[i])return false;
            delta.counts[i]=last.counts[i]-first.counts[i];
            delta.total+=delta.counts[i];
        }
        if(!delta.total)return false;
        for(unsigned p=0;p<4;++p){
            if(last.phaseObserved[p]<first.phaseObserved[p]||
               last.phaseOverBudget[p]<first.phaseOverBudget[p])return false;
            delta.phaseObserved[p]=last.phaseObserved[p]-first.phaseObserved[p];
            delta.phaseOverBudget[p]=last.phaseOverBudget[p]-first.phaseOverBudget[p];
            if(delta.phaseOverBudget[p]>delta.phaseObserved[p])return false;
        }
        const auto percentile=[&](unsigned pct){
            const auto rank=delta.total/100*pct+(delta.total%100*pct+99)/100;
            std::uint64_t cumulative=0;
            for(unsigned i=0;i<delta.counts.size();++i){
                cumulative+=delta.counts[i];
                if(cumulative>=rank)return i<bounds.size()?bounds[i]:-1.;
            }
            return -1.;
        };
        delta.p95Ceiling=percentile(95);delta.p99Ceiling=percentile(99);
        result=delta;return true;
    }
    void observe (std::uint64_t elapsedMicroseconds, double periodMicroseconds) noexcept
    {
        if (!(periodMicroseconds > 0.0) || !std::isfinite (periodMicroseconds)) return;
        const double fraction = elapsedMicroseconds / periodMicroseconds;
        unsigned i = 0;
        for (; i < bounds.size() && fraction > bounds[i]; ++i) {}
        counts_[i].fetch_add (1, std::memory_order_relaxed);
        // Sequence of measured renders, not driver callbacks. Publish every
        // 64 observations; no extra locked increment per render. Cumulative
        // phase deltas help test every-fourth workload hypotheses.
        const auto phase=sequence_++&3u;
        ++phaseObserved_[phase];
        if(i==bounds.size())++phaseOverBudget_[phase];
        if((sequence_&63u)==0)
            for(unsigned p=0;p<4;++p){
                observedPublished_[p].store(phaseObserved_[p],std::memory_order_relaxed);
                overPublished_[p].store(phaseOverBudget_[p],std::memory_order_relaxed);
            }
    }
    Snapshot snapshot() const noexcept
    {
        Snapshot v;
        for (unsigned i = 0; i < v.counts.size(); ++i)
        {
            v.counts[i] = counts_[i].load (std::memory_order_relaxed);
            v.total += v.counts[i];
        }
        for(unsigned p=0;p<4;++p){
            v.phaseObserved[p]=observedPublished_[p].load(std::memory_order_relaxed);
            v.phaseOverBudget[p]=overPublished_[p].load(std::memory_order_relaxed);
        }
        auto percentile = [&](std::uint64_t numerator) noexcept {
            if (!v.total) return 0.0;
            const auto target = (v.total * numerator + 99) / 100;
            std::uint64_t acc = 0;
            for (unsigned i = 0; i < v.counts.size(); ++i)
            {
                acc += v.counts[i];
                if (acc >= target) return i < bounds.size() ? bounds[i] : -1.0; // sentinel: unbounded > 100%
            }
            return -1.0;
        };
        v.p95Ceiling = percentile(95);
        v.p99Ceiling = percentile(99);
        return v;
    }
private:
    std::array<std::atomic<std::uint64_t>,13> counts_ {};
    std::uint64_t sequence_=0; // single audio writer, lifetime of engine
    std::array<std::uint64_t,4> phaseObserved_{},phaseOverBudget_{};
    std::array<std::atomic<std::uint64_t>,4> observedPublished_{},overPublished_{};
};
} // namespace armix::rt
