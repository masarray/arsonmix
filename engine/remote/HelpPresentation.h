// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>

namespace armix::remote {
// Message-thread-only presentation reducer. These are snapshots from the
// authenticated local session owner, never packets from the helper. This
// owns neither the lease, audio engine, GUI peer nor any transport. It returns
// view effects; closing a panel must NEVER revoke a session.
enum class HelpPhase : std::uint8_t {
    idle, inviting, awaitingApproval, connecting, active, disconnected,
    reconnecting, ending, ended, declined, expired, failed
};
enum class HelpScope : std::uint8_t { none, view, limitedTest, fullMixer };
enum class ViewAction : std::uint8_t { none, present, hide };
struct HelpFace final {
    HelpPhase phase=HelpPhase::idle;
    HelpScope scope=HelpScope::none;
    // Revisions of accepted *visible* content, not clocks/heartbeats.
    // Zero peer means no approved/requesting peer identity yet; no secrets.
    std::uint64_t peerLabelRevision=0, detailRevision=0;
    friend bool operator==(HelpFace,HelpFace)=default;
};
struct HelpSnapshot final {
    // Owner-created nonzero monotonic generation; revision monotonic within
    // session. A new session can only begin explicitly through begin().
    std::uint64_t session=0, revision=0;
    HelpFace face{};
};
struct StopTicket final {
    std::uint64_t session=0, serial=0;
    constexpr explicit operator bool() const noexcept {return session!=0&&serial!=0;}
    friend bool operator==(StopTicket,StopTicket)=default;
};
struct HelpInvalidation final {
    bool toolbar=false, panel=false;
    constexpr explicit operator bool() const noexcept {return toolbar||panel;}
};

constexpr bool terminal(HelpPhase phase) noexcept {
    return phase==HelpPhase::ended||phase==HelpPhase::declined||
        phase==HelpPhase::expired||phase==HelpPhase::failed;
}
constexpr bool preApproval(HelpPhase phase) noexcept {
    return phase==HelpPhase::inviting||phase==HelpPhase::awaitingApproval;
}
constexpr bool granted(HelpPhase phase) noexcept {
    return phase==HelpPhase::connecting||phase==HelpPhase::active||
        phase==HelpPhase::disconnected||phase==HelpPhase::reconnecting;
}
constexpr bool validFace(const HelpFace& face) noexcept {
    if(face.phase==HelpPhase::idle)return face.scope==HelpScope::none&&
        face.peerLabelRevision==0&&face.detailRevision==0;
    if(face.phase==HelpPhase::inviting)return face.scope==HelpScope::none;
    if(face.phase==HelpPhase::awaitingApproval)return face.scope==HelpScope::none&&face.peerLabelRevision!=0;
    if(granted(face.phase))return face.peerLabelRevision!=0&&
        (face.scope==HelpScope::view||face.scope==HelpScope::limitedTest||
         face.scope==HelpScope::fullMixer);
    return (face.phase==HelpPhase::ending||terminal(face.phase))&&face.scope==HelpScope::none;
}
// Can skip intermediate accepted states when a slow UI consumes a coalesced
// snapshot; cannot move backwards into invitation or reopen a terminal or
// ending session on delayed connection results.
constexpr bool transitionAllowed(HelpPhase from,HelpPhase to) noexcept {
    if(from==HelpPhase::idle||to==HelpPhase::idle)return false;
    // Post-session save/undo receipts may update the identical terminal
    // face; no other phase or reopening this session is permitted.
    if(terminal(from))return from==to;
    if(from==HelpPhase::ending)return to==HelpPhase::ending||terminal(to);
    if(terminal(to)||to==HelpPhase::ending)return true;
    if(from==HelpPhase::inviting)return preApproval(to)||granted(to);
    if(from==HelpPhase::awaitingApproval)return to==HelpPhase::awaitingApproval||granted(to);
    if(granted(from))return granted(to)&&
        (from==HelpPhase::connecting||to!=HelpPhase::connecting);
    return false;
}

class HelpPresentation final {
public:
    // Only explicit local user intent opens/hides the *same* modeless peer.
    // The caller lazily creates it once and retains it across these effects.
    constexpr ViewAction open() noexcept {
        if(visible_)return ViewAction::none;
        visible_=true;
        panelDirty_=false; // initial present reads the latest accepted face
        panelPainted_=key();
        return ViewAction::present;
    }
    constexpr ViewAction close() noexcept {
        if(!visible_)return ViewAction::none;
        visible_=false;panelDirty_=false;
        return ViewAction::hide;
    }
    // The actual owned JUCE present() is synchronous and can fail. Revert
    // view visibility only, so the next user click can retry. Never retry
    // on heartbeat/status or clear the active session here.
    constexpr void presentationFailed() noexcept {
        visible_=false;panelDirty_=false;
    }
    // Explicit new invitation/session started by owner, not a network event.
    // Keep the terminal generation as a tombstone even while hidden.
    constexpr bool begin(const HelpSnapshot& s) noexcept {
        if(!s.session||s.session<=session_||!s.revision||
           !(face_.phase==HelpPhase::idle||terminal(face_.phase))||
           !preApproval(s.face.phase)||!validFace(s.face))return false;
        session_=s.session;revision_=s.revision;face_=s.face;pendingStop_={};
        changed(); // new identity even if visible face is coincidentally equal
        return true;
    }
    constexpr bool observe(const HelpSnapshot& s) noexcept {
        if(!session_||s.session!=session_||s.revision<=revision_||
           !validFace(s.face)||!transitionAllowed(face_.phase,s.face.phase)||
           (terminal(face_.phase)&&s.face.peerLabelRevision!=face_.peerLabelRevision))return false;
        revision_=s.revision;
        const bool same=face_==s.face;
        const bool toolbarChanged=face_.phase!=s.face.phase||face_.scope!=s.face.scope||
            face_.peerLabelRevision!=s.face.peerLabelRevision;
        const bool clearStop=(s.face.phase==HelpPhase::ending||terminal(s.face.phase))&&
            static_cast<bool>(pendingStop_);
        face_=s.face;
        if(clearStop)pendingStop_={};
        if(!same||clearStop){ // advancing metadata revision is not a paint
            toolbarDirty_=toolbarDirty_||toolbarChanged||clearStop;
            panelDirty_=visible_;
        }
        return true;
    }
    // Stop is a user command ticket to the local authority, not a network
    // wait, modal or optimistic terminal phase. Parent dispatches it first
    // on the same CONTROL owner; access revocation cannot wait for a peer.
    constexpr StopTicket requestStop() noexcept {
        if(!session_||face_.phase==HelpPhase::idle||terminal(face_.phase)||
           face_.phase==HelpPhase::ending||pendingStop_||stopSerial_==UINT64_MAX)return {};
        pendingStop_={session_,++stopSerial_};
        changed();
        return pendingStop_;
    }
    // If local dispatch definitely failed before revocation, allow a new
    // explicit retry. An old result cannot clear another in-flight ticket.
    constexpr bool stopNotDispatched(StopTicket ticket) noexcept {
        if(!ticket||ticket!=pendingStop_)return false;
        pendingStop_={};changed();return true;
    }
    // Latest-only UI invalidation, one bounded repaint tick (20 Hz maximum)
    // regardless of transport frequency. The owner remains fully responsive.
    // Meter cells have their own existing cadence; heartbeats aren't faces.
    constexpr HelpInvalidation flush(std::uint64_t monotonicMs) noexcept {
        if(!toolbarDirty_&&!panelDirty_)return {};
        if(flushed_&&(monotonicMs<lastFlush_||monotonicMs-lastFlush_<50))return {};
        const auto current=key();
        const auto toolbar=toolbarKey(current);
        // A burst may transition away from a face and back before the next
        // paint. Compare the final visible projection to the last paint;
        // avoid even a redundant redraw of a zero-net-change burst.
        const HelpInvalidation out{toolbarDirty_&&toolbar!=toolbarPainted_,
            visible_&&panelDirty_&&current!=panelPainted_};
        toolbarDirty_=false;panelDirty_=false;
        if(out){
            if(out.toolbar)toolbarPainted_=toolbar;
            if(out.panel)panelPainted_=current;
            lastFlush_=monotonicMs;flushed_=true;
        }
        return out;
    }
    constexpr bool hasPendingInvalidation()const noexcept{return toolbarDirty_||panelDirty_;}
    constexpr const HelpFace& face() const noexcept {return face_;}
    constexpr std::uint64_t session() const noexcept {return session_;}
    constexpr std::uint64_t revision() const noexcept {return revision_;}
    constexpr bool visible() const noexcept {return visible_;}
    constexpr bool stopPending() const noexcept {return static_cast<bool>(pendingStop_);}
private:
    struct PaintKey final {
        std::uint64_t session=0;
        HelpFace face{};
        bool stopPending=false;
        friend bool operator==(PaintKey,PaintKey)=default;
    };
    constexpr PaintKey key()const noexcept {return {session_,face_,stopPending()};}
    static constexpr PaintKey toolbarKey(PaintKey k)noexcept {k.face.detailRevision=0;return k;}
    constexpr void changed() noexcept {toolbarDirty_=true;panelDirty_=visible_;}
    HelpFace face_{};
    PaintKey toolbarPainted_{},panelPainted_{};
    StopTicket pendingStop_{};
    std::uint64_t session_=0,revision_=0,stopSerial_=0,lastFlush_=0;
    bool visible_=false,toolbarDirty_=false,panelDirty_=false,flushed_=false;
};
} // namespace armix::remote
