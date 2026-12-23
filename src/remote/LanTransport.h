// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/core/RealtimeControl.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <string>
#include <string_view>

namespace armix::remote {
enum class LanPhase : std::uint8_t {
    starting, inviting, awaitingConsent, active, ended, failed
};
struct LanFrame final {
    static constexpr std::size_t limit=16384; // bounded multi-strip state, non-RT only
    std::array<char,limit> bytes{};
    std::uint32_t size=0;
    static bool make(std::string_view s,LanFrame& out) noexcept;
    std::string_view view()const noexcept {return size<=bytes.size()?std::string_view(bytes.data(),size):std::string_view{};}
};
// Ephemeral invitation: show/share privately only; never log or persist.
struct LanInvite final {
    std::string address;
    std::uint16_t port=0;
    std::array<char,64> pin{};   // certificate SHA256 hex, exact native pin
    std::array<char,32> token{}; // 128-bit cryptographic random challenge
    std::string privateLink()const;
    static std::optional<LanInvite> parsePrivateLink(std::string_view text);
};
// State lives entirely outside the mixer callback. No worker references to
// native windows, processors or engine. One CONTROL producer/consumer per
// bounded queue. Worker accepts one authenticated request at a time.
class LanSession final {
public:
    static std::shared_ptr<LanSession> start(std::string address);
    LanPhase phase()const noexcept {return phase_.load(std::memory_order_acquire);}
    bool active()const noexcept {return phase()==LanPhase::active&&
        consent_.load(std::memory_order_acquire)==1&&!stop_.load(std::memory_order_acquire);}
    bool done()const noexcept {return done_.load(std::memory_order_acquire);}
    bool invite(LanInvite&)const;
    std::string helperLabel()const;
    // These calls belong to the local owner only, never the network protocol.
    bool approve()noexcept;
    void decline()noexcept;
    void stop()noexcept;
    bool takeRequest(LanFrame&)noexcept;
    bool respond(const LanFrame&)noexcept;
    ~LanSession()=default;
private:
    explicit LanSession(std::string address):address_(std::move(address)){}
    void run()noexcept;
    std::string address_;
    LanInvite invite_;
    std::array<char,65> label_{};
    std::atomic<bool> inviteReady_{false},labelReady_{false},stop_{false},done_{false};
    std::atomic<LanPhase> phase_{LanPhase::starting};
    std::atomic<int> consent_{0}; // 0 local pending, 1 allow, -1 deny
    armix::rt::SpscQueue<LanFrame,4> incoming_,outgoing_;
};
// Native helper transport. Execute these bounded blocking methods ONLY on a
// client network worker (or the standalone LAN test), never a GUI/audio thread.
class LanClient final {
public:
    LanClient();
    ~LanClient();
    LanClient(const LanClient&)=delete;
    LanClient& operator=(const LanClient&)=delete;
    bool connectPinned(const LanInvite&,std::string_view selfAssertedName,const std::atomic<bool>* stop=nullptr);
    bool awaitApproval(const std::atomic<bool>* stop=nullptr);
    bool exchange(const LanFrame&,LanFrame&,const std::atomic<bool>* stop=nullptr);
    void disconnect()noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
bool privateIpv4(std::string_view)noexcept;
} // namespace armix::remote
