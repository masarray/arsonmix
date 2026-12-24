// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>
#include <optional>

namespace armix::browser {
// The last terminal broker receipt, NOT continuous play-state telemetry.
enum class MediaTransportResult : std::uint8_t {
    idle, pending, playing, paused, rejected, unavailable, blocked, outcomeUnknown
};
struct MediaTransportObservation final {
    std::uint64_t context=0,revision=0,command=0;
    bool ready=false,busy=false;
    MediaTransportResult result=MediaTransportResult::idle;
    bool operator==(const MediaTransportObservation&)const=default;
};
// UI/control-thread only. Monotonic opaque context and command identity:
// never publish page URLs, cookies, or browser content to the helper.
class MediaTransportReceipt final {
public:
    void contextChanged() noexcept {
        if(context_!=UINT64_MAX)++context_;
        touch();
        result_=MediaTransportResult::idle;
    }
    void submitted() noexcept {
        if(command_!=UINT64_MAX)++command_;
        result_=MediaTransportResult::pending;touch();
    }
    void complete(MediaTransportResult result) noexcept {
        if(result_!=MediaTransportResult::pending)return;
        result_=result;touch();
    }
    MediaTransportObservation observe(bool ready,bool busy) noexcept {
        if(ready!=ready_||busy!=busy_){ready_=ready;busy_=busy;touch();}
        return {context_,revision_,command_,ready_&&context_!=UINT64_MAX&&revision_!=UINT64_MAX&&command_!=UINT64_MAX,
                busy_,result_};
    }
private:
    void touch()noexcept{if(revision_!=UINT64_MAX)++revision_;}
    std::uint64_t context_=1,revision_=1,command_=0;
    bool ready_=false,busy_=false;
    MediaTransportResult result_=MediaTransportResult::idle;
};
} // namespace armix::browser
