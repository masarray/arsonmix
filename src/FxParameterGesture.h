// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
#include <optional>

namespace armix::ui {
// Message-thread only. Keep one host write in flight and coalesce unsubmitted
// values per control. Assemble each write from the latest accepted FX settings.
template<std::size_t Count>
class FxParameterGesture {
public:
    struct Edit { std::size_t index; float value; };
    void begin(std::size_t i) noexcept { dragging_[i]=true; }
    void end(std::size_t i) noexcept { dragging_[i]=false; }
    void queue(std::size_t i,float value) noexcept { queued_[i]=value; }
    std::optional<Edit> take() noexcept {
        if(inFlight_)return {};
        for(std::size_t offset=0;offset<Count;++offset) {
            const auto i=(next_+offset)%Count;
            if(!queued_[i])continue;
            const Edit edit{i,*queued_[i]};
            inFlight_=i;queued_[i].reset();next_=(i+1)%Count;
            return edit;
        }
        return {};
    }
    void complete() noexcept { inFlight_.reset(); }
    void reset() noexcept { *this={}; }
    bool owns(std::size_t i) const noexcept {
        return dragging_[i]||queued_[i].has_value()||(inFlight_&&*inFlight_==i);
    }
    bool active() const noexcept {
        for(std::size_t i=0;i<Count;++i)if(owns(i))return true;
        return false;
    }
private:
    static_assert(Count>0);
    std::array<bool,Count> dragging_{};
    std::array<std::optional<float>,Count> queued_{};
    std::optional<std::size_t> inFlight_;
    std::size_t next_=0;
};
}
