// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>

namespace armix::session {
// CONTROL-only hint, separate from native graph identity and PCM admission.
struct CheckpointStamp {
    std::uint64_t epoch=0,graph=0,live=0,logicalIn=0,logicalOut=0;
    float masterGain=0;
    bool masterMute=false,masterMono=false,resumeMain=false;
    std::uint64_t dlmsDesign=0; // detached speaker settings, not physical route authority
    std::uint64_t wasapiExternalIntent=0; // CONTROL-only durable output selection
    std::uint64_t opaqueFxRevision=0; // auto-checkpoint hint only; not graph authority
    bool operator==(const CheckpointStamp&) const noexcept = default;
};
class SessionCheckpointCadence final {
public:
    static constexpr std::uint64_t quietMs=2000, retryMs=5000, refreshMs=60000;
    // Single existing control timer. No I/O, allocation, callback or vendor calls.
    bool observe(std::uint64_t now,bool disarmed,bool ready,CheckpointStamp stamp,
                 std::uint64_t maxDirtyAge=0) noexcept {
        if(!disarmed) {wasDisarmed_=false;return false;}
        if(!wasDisarmed_||stamp!=stamp_) {
            if(!wasDisarmed_||!dirty_)dirtySince_=now;
            wasDisarmed_=true;stamp_=stamp;dirty_=true;quietSince_=now;
        }
        if(!ready){quietSince_=now;return false;}
        const bool overdue=dirty_&&maxDirtyAge&&now>=dirtySince_&&now-dirtySince_>=maxDirtyAge;
        if(now<retryAt_||(!inFlight_&&!overdue&&(now<quietSince_||now-quietSince_<quietMs)))return false;
        if(!dirty_&&(now<lastAttempt_||now-lastAttempt_<refreshMs))return false;
        // Per-FX project snapshots can span several CONTROL polls. A
        // revision observed after the first slot was captured is NOT covered
        // by the completed batch; schedule another checkpoint even if the
        // final poll itself sees a stable stamp.
        const bool changedDuringCapture=inFlight_&&stamp!=attemptStamp_;
        if(!inFlight_)attemptStamp_=stamp;
        dirty_=changedDuringCapture;
        if(changedDuringCapture)dirtySince_=now;
        inFlight_=false;lastAttempt_=now;
        return true;
    }
    // Separate instance: eligible while live, metadata only, even during a
    // continuous fader drag after 10 seconds. Full vendor capture uses observe.
    bool observeLive(std::uint64_t now,bool live,bool ready,CheckpointStamp stamp) noexcept {
        return observe(now,live,ready,stamp,10000);
    }
    // An asynchronous isolated receipt is progress, not a failed save.
    // Poll on the existing timer (4 Hz max), while worker health and state
    // revision fences retain authority. Never introduce a new audio wait.
    void pending(std::uint64_t now) noexcept {
        constexpr std::uint64_t pollMs=250;
        dirty_=true;inFlight_=true;retryAt_=now>UINT64_MAX-pollMs?UINT64_MAX:now+pollMs;
    }
    void failed(std::uint64_t now) noexcept {
        dirty_=true;inFlight_=false;retryAt_=now>UINT64_MAX-retryMs?UINT64_MAX:now+retryMs;
    }
private:
    CheckpointStamp stamp_{},attemptStamp_{};
    bool wasDisarmed_=false,dirty_=true,inFlight_=false;
    std::uint64_t quietSince_=0,lastAttempt_=0,retryAt_=0,dirtySince_=0;
};
// Pure, CONTROL-only close lifecycle shared by the native quit entry point
// and deterministic regression. Only the caller performs a capture or IO;
// observing a pending state/receipt can never sleep or run vendor code.
class GracefulCheckpointLifecycle final {
public:
    enum class Action { idle,capture,finish,fail };
    static constexpr std::uint64_t retryMs=250,noticeMs=300,deadlineMs=12000;
    explicit GracefulCheckpointLifecycle(std::uint64_t now) noexcept :started_(now),nextPoll_(now),progressAt_(now){}
    bool noticeDue(std::uint64_t now) noexcept {
        if(announced_||now<started_||now-started_<noticeMs)return false;
        announced_=true;return true;
    }
    Action observe(std::uint64_t now,bool blocked,CheckpointStamp current,std::uint64_t workspace) noexcept {
        if(completed_){
            if(!accepted_)return Action::fail;
            if(!blocked&&current==savedStamp_&&workspace==savedWorkspace_)return Action::finish;
            submitted_=false;completed_=false;captureStarted_=false;
            // Earlier slots or IO may precede an edit; capture again within
            // the existing stall deadline, not an unbounded quit loop.
        }
        // A submitted immutable commit must finish; its completion is the
        // authority, and the GUI remains responsive past the receipt deadline.
        if(submitted_)return Action::idle;
        if(now>=progressAt_&&now-progressAt_>=deadlineMs)return Action::fail;
        if(blocked||now<nextPoll_)return Action::idle;
        nextPoll_=now>UINT64_MAX-retryMs?UINT64_MAX:now+retryMs;
        return Action::capture;
    }
    void beginCapture(CheckpointStamp stamp,std::uint64_t workspace) noexcept {
        // Retain the first admitted stamp across pending per-FX receipts.
        // Comparing only the last poll would falsely declare the earlier
        // immutable slots current and quit after a partial-generation save.
        if(!captureStarted_){
            savedStamp_=stamp;savedWorkspace_=workspace;captureStarted_=true;
        }
        submitted_=true;completed_=false;accepted_=false;
    }
    void pending() noexcept {submitted_=false;completed_=false;}
    void progress(std::uint64_t now)noexcept{if(now>progressAt_)progressAt_=now;}
    void complete(bool accepted) noexcept {
        if(submitted_){completed_=true;accepted_=accepted;}
    }
private:
    std::uint64_t started_,nextPoll_,progressAt_,savedWorkspace_=0;
    CheckpointStamp savedStamp_{};
    bool submitted_=false,completed_=false,accepted_=false,announced_=false,captureStarted_=false;
};
} // namespace armix::session
