// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DynamicChannelRoster.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace armix::mixer {

// On-demand observation of the one accepted PCM render. It never injects
// audio or changes the graph. Only the callback holding a block may write.
class GraphLatencyObservation final {
public:
    static constexpr int trials=5, window=256, maximumDelay=8192;
    enum class State {idle,armed,reading,complete,cancelled};
    static_assert(std::atomic<State>::is_always_lock_free);
    struct Capture {
        int rate=0,search=0;
        std::array<std::vector<float>,4> pcm;
    };
    struct Result {
        int accepted=0,median=0,minimum=0,maximum=0;
        const char* quality="Inconclusive";
    };
    bool start(std::uint64_t epoch,std::uint64_t revision,ChannelId source,
               bool monitor,int rate,int latest,int returnInput=-1) {
        if(state()!=State::idle||!epoch||!revision||!source.value||rate<44100||rate>192000||
           latest<0||latest>maximumDelay-256||returnInput < -1||returnInput>=256)return false;
        Capture prepared;
        prepared.rate=rate;
        prepared.search=std::max(512,latest+256);
        const auto frames=static_cast<std::size_t>(trials*(rate/4)+prepared.search+window);
        for(auto& lane:prepared.pcm)lane.resize(frames);
        capture_=std::move(prepared);
        epoch_=epoch;revision_=revision;source_=source;monitor_=monitor;returnInput_=returnInput;
        cursor_=0;seen_=false;
        cancelled_.store(false,std::memory_order_relaxed);
        state_.store(State::armed,std::memory_order_release);
        return true;
    }
    State state() const noexcept {return state_.load(std::memory_order_acquire);}
    void cancel() noexcept {
        cancelled_.store(true,std::memory_order_release);
        auto expected=State::armed;
        state_.compare_exchange_strong(expected,State::cancelled,std::memory_order_acq_rel);
    }
    bool begin(std::uint64_t epoch,std::uint64_t revision,int frames,
               const float* const* physical,int physicalCount,bool hardwareMain) noexcept {
        if(state()!=State::armed)return false;
        auto expected=State::armed;
        if(!state_.compare_exchange_strong(expected,State::reading,std::memory_order_acq_rel))return false;
        if(epoch!=epoch_||revision!=revision_||cancelled_.load(std::memory_order_acquire)){
            state_.store(State::cancelled,std::memory_order_release);
            return false;
        }
        count_=std::min(frames,static_cast<int>(capture_.pcm[0].size())-cursor_);
        if(returnInput_>=0){
            if(!hardwareMain||!physical||returnInput_>=physicalCount||!physical[returnInput_]){
                state_.store(State::cancelled,std::memory_order_release);
                return false;
            }
            // Capture before the render because a driver may alias buffers.
            for(int side=2;side<4;++side)
                std::copy_n(physical[returnInput_],count_,capture_.pcm[side].data()+cursor_);
        }
        seen_=false;
        return true;
    }
    void reference(ChannelId id,const float* left,const float* right) noexcept {
        if(id!=source_)return;
        std::copy_n(left,count_,capture_.pcm[0].data()+cursor_);
        std::copy_n(right,count_,capture_.pcm[1].data()+cursor_);
        seen_=true;
    }
    void finish(bool ok,const float* mainL,const float* mainR,
                const float* monitorL,const float* monitorR) noexcept {
        const auto* left=monitor_?monitorL:mainL;
        const auto* right=monitor_?monitorR:mainR;
        if(!ok||!seen_||(returnInput_<0&&(!left||!right))||cancelled_.load(std::memory_order_acquire)){
            state_.store(State::cancelled,std::memory_order_release);
            return;
        }
        if(returnInput_<0){
            std::copy_n(left,count_,capture_.pcm[2].data()+cursor_);
            std::copy_n(right,count_,capture_.pcm[3].data()+cursor_);
        }
        cursor_+=count_;
        state_.store(cursor_==static_cast<int>(capture_.pcm[0].size())?
                     State::complete:State::armed,std::memory_order_release);
    }
    // CONTROL only, after the terminal receipt.
    Capture take() {
        auto value=std::move(capture_);
        state_.store(State::idle,std::memory_order_release);
        return value;
    }
    static Result analyse(const Capture& c) {
        Result result;
        if(c.rate<44100||c.rate>192000||c.search<0||c.search>maximumDelay)return result;
        const int step=c.rate/4;
        for(const auto& lane:c.pcm){
            if(lane.size()<static_cast<std::size_t>(trials*step+c.search+window))return result;
            for(const auto sample:lane)
                if(!std::isfinite(sample)||std::abs(sample)>=0.995f){
                    result.quality="Clipped or invalid PCM";return result;
                }
        }
        std::array<int,trials> offsets{};
        bool signal=false;
        std::vector<double> scores(static_cast<std::size_t>(c.search+1));
        for(int trial=0;trial<trials;++trial){
            const int start=trial*step;
            int from=start,side=0;
            double strongest=0;
            for(int i=start;i+window<start+step;i+=window)
                for(int ch=0;ch<2;++ch){
                    const auto [sum,energy]=moments(c.pcm[ch].data()+i);
                    const double variance=energy-sum*sum/window;
                    if(variance>strongest){strongest=variance;side=ch;from=i;}
                }
            if(strongest<window*1.e-7)continue;
            signal=true;
            const auto* reference=c.pcm[side].data()+from;
            const double mean=moments(reference).first/window;
            int best=0;
            for(int offset=0;offset<=c.search;++offset){
                double score=0;
                for(int ch=2;ch<4;++ch){
                    const auto* received=c.pcm[ch].data()+from+offset;
                    const auto [sum,energy]=moments(received);
                    const double variance=energy-sum*sum/window;
                    if(variance<window*1.e-8)continue;
                    double dot=0;
                    for(int i=0;i<window;++i)dot+=(reference[i]-mean)*received[i];
                    score=std::max(score,std::abs(dot)/std::sqrt(strongest*variance));
                }
                scores[offset]=score;
                if(score>scores[best])best=offset;
            }
            double alternative=0;
            for(int offset=0;offset<=c.search;++offset)
                if(std::abs(offset-best)>2)alternative=std::max(alternative,scores[offset]);
            if(scores[best]>=.82&&scores[best]-alternative>=.05)
                offsets[result.accepted++]=best;
        }
        if(!signal){result.quality="No signal";return result;}
        if(result.accepted<3)return result;
        std::sort(offsets.begin(),offsets.begin()+result.accepted);
        result.minimum=offsets.front();result.maximum=offsets[result.accepted-1];
        result.median=offsets[result.accepted/2];
        result.quality=result.maximum-result.minimum<=2?"Valid":"Unstable";
        return result;
    }
private:
    static std::pair<double,double> moments(const float* data) noexcept {
        double sum=0,energy=0;
        for(int i=0;i<window;++i){const double x=data[i];sum+=x;energy+=x*x;}
        return {sum,energy};
    }
    std::atomic<State> state_{State::idle};
    std::atomic<bool> cancelled_{false};
    Capture capture_;
    ChannelId source_{};
    std::uint64_t epoch_=0,revision_=0;
    int cursor_=0,count_=0,returnInput_=-1;
    bool monitor_=false,seen_=false;
};
} // namespace armix::mixer
