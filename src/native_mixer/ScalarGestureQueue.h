// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
namespace armix::native_mixer {
enum class ScalarOp { fader,pan,inputGain,wireSumGain,wireGain,mute,solo,polarity };
struct ScalarContext {
    std::uint64_t epoch=0,workspace=0,roster=0;
    bool operator==(const ScalarContext&)const=default;
};
struct ScalarTarget {
    std::uint64_t channel=0,edge=0;
    ScalarOp op=ScalarOp::fader;
    bool operator==(const ScalarTarget&)const=default;
};
struct ScalarGesture {ScalarContext context;ScalarTarget target;double value=0;bool final=false;};
// Bounded message-thread mailbox: latest value per exact identity, FIFO across
// targets. No allocation, background timer, or mutation of the accepted graph.
class ScalarGestureQueue {
public:
    static constexpr std::size_t capacity=64;
    static constexpr double intervalMs=32.0;
    bool push(ScalarGesture next) noexcept {
        if(!next.context.epoch||!next.target.channel||!std::isfinite(next.value))return false;
        for(std::size_t i=0;i<count;++i)if(items[i].context==next.context&&items[i].target==next.target){
            items[i]=next;return true;
        }
        if(count==capacity)return false;
        items[count++]=next;return true;
    }
    void retain(ScalarContext context) noexcept {
        std::size_t n=0;for(std::size_t i=0;i<count;++i)if(items[i].context==context)items[n++]=items[i];count=n;
    }
    void dropUnfinished() noexcept {
        std::size_t n=0;for(std::size_t i=0;i<count;++i)if(items[i].final)items[n++]=items[i];count=n;
    }
    void clear() noexcept {count=0;}
    std::size_t size()const noexcept{return count;}
    bool hasFinal(ScalarContext context,ScalarTarget target)const noexcept {
        for(std::size_t i=0;i<count;++i)
            if(items[i].context==context&&items[i].target==target&&items[i].final)return true;
        return false;
    }
    std::optional<ScalarGesture> take(double now,double previous) noexcept {
        if(!count||(!items[0].final&&now-previous<intervalMs))return {};
        const auto next=items[0];for(std::size_t i=1;i<count;++i)items[i-1]=items[i];--count;return next;
    }
private:
    std::array<ScalarGesture,capacity> items{};std::size_t count=0;
};
}
