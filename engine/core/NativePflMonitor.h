// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DynamicPreparedMixerBlock.h"

namespace armix::mixer {
// One transient last-cue selection. Logical intent survives temporary output
// suspension and is rebound by CONTROL to a surviving ChannelId on graph commit.
// A nonzero route remains an exact physical lease; only AUDIO can
// admit an actual isolated physical destination. CONTROL publishes; AUDIO owns
// capture and transition state. No persistent WIRE or session mutation.
class NativePflMonitor final {
public:
    struct Key {
        std::uint64_t epoch=0,revision=0,route=0;
        ChannelId channel{};
    };
    struct State {ChannelId requested{},applied{};bool settled=true;};
    // Physical MON uses packed primary pins; a separately armed Windows
    // MON uses its existing producer ticket. Never audition a split MAIN.
    static constexpr std::uint64_t secondaryRoute(std::uint64_t ticket,bool secondaryMain) noexcept {
        constexpr auto tag=std::uint64_t{1}<<63;
        return ticket&&!(ticket&tag)&&!secondaryMain?tag|ticket:0;
    }
    bool hasBlock() const noexcept {return block_.ticket!=0;}
    ChannelId blockChannel() const noexcept {return block_.key.channel;}
    bool append(const DynamicPflCapture& slice,int offset,int frames) noexcept {
        return !blockChannel().value||capture_.append(slice,offset,frames);
    }
    bool select(Key key) noexcept {
        if(!key.epoch||!key.revision||
           nextTicket_==std::numeric_limits<std::uint64_t>::max())return false;
        // Invalidate the old ticket BEFORE writing the payload. Sequentially
        // consistent atomics + a never-reused ticket give a bounded coherent
        // snapshot without waiting for a preempted CONTROL writer.
        const auto generation=invalidation_.load();
        active_.store(0);
        epoch_.store(key.epoch);revision_.store(key.revision);
        route_.store(key.route);channel_.store(key.channel.value);
        const auto ticket=++nextTicket_;
        active_.store(ticket);
        // A device/output revocation racing publication must not leave a
        // latent cue that can reappear after the output gate is restored.
        if(key.route&&invalidation_.load()!=generation){revoke(ticket);return false;}
        return true;
    }
    void cancel() noexcept {active_.store(0);}
    // Output suspension invalidates the receipt, not the operator's logical key.
    // Explicit physical leases retain their fail-closed cancellation behavior.
    void revokePublished() noexcept {
        invalidation_.fetch_add(1);
        Request r;if(read(r)&&r.key.route)revoke(r.ticket);
        applied_.store(0);appliedRoute_.store(0);
    }
    ChannelId logicalSelection() const noexcept {
        Request r;return read(r)&&!r.key.route?r.key.channel:ChannelId{};
    }
    State state(std::uint64_t epoch,std::uint64_t revision,std::uint64_t route) const noexcept {
        Request r;
        if(!read(r)||r.key.epoch!=epoch||r.key.revision!=revision||
           (r.key.route&&r.key.route!=route))return {};
        const bool settled=(!route&&!r.key.channel.value)||
            (route&&applied_.load()==r.ticket&&appliedRoute_.load()==route&&applied_.load()==r.ticket);
        return {r.key.channel,settled?r.key.channel:ChannelId{},settled};
    }
    DynamicPflCapture* begin(std::uint64_t epoch,std::uint64_t revision,
                            std::uint64_t route,int frames) noexcept {
        block_={};blockRoute_=0;capture_.reset();
        Request r;
        if(!read(r)){if(lastTicket_)resetAudio();return nullptr;}
        if(r.key.epoch!=epoch||r.key.revision!=revision||
           (r.key.route&&r.key.route!=route)||frames<1||frames>DynamicPflCapture::capacity){
            if(r.key.route)revoke(r.ticket);
            resetAudio();return nullptr;
        }
        // A selected logical MONITOR may be temporarily unavailable. No
        // physical buffer is touched and no old audition PCM survives.
        if(!route){resetAudio();return nullptr;}
        block_=r;blockRoute_=route;
        if(!r.key.channel.value)return nullptr; // explicit OFF can fade back
        capture_.requested=r.key.channel;
        return &capture_;
    }
    // Exactly once, AFTER a successful native render of a distinct MONITOR
    // pair. A failed, superseded or aliased render must not touch any output.
    bool finish(bool ok,float* l,float* r,int frames) noexcept {
        if(!block_.ticket)return false;
        Request current;
        if(!ok||!l||!r||l==r||frames<1||
           !read(current)||current.ticket!=block_.ticket){
            if(block_.key.route)revoke(block_.ticket);
            resetAudio();return false;
        }
        const auto& key=block_.key;
        const bool listening=key.channel.value!=0;
        const bool dormant=listening&&!key.route&&!capture_.captured().value;
        if(listening&&!dormant&&(capture_.captured()!=key.channel||
                       capture_.left().size()!=static_cast<std::size_t>(frames))){
            if(key.route)revoke(block_.ticket);
            resetAudio();return false;
        }
        const bool sameRoute=matches(lastKey_,key.epoch,key.revision,blockRoute_);
        if(!sameRoute)resetAudio(); // no stale samples across a device/graph boundary
        if(!listening&&!lastTicket_){revoke(block_.ticket);resetAudio();return false;}
        if(lastTicket_!=block_.ticket){
            // Start from the last emitted sample only on the same verified
            // route. Selection changes and explicit OFF use a bounded ramp.
            fromL_=lastTicket_?lastL_:l[0];fromR_=lastTicket_?lastR_:r[0];
            remaining_=64;
            lastTicket_=block_.ticket;lastKey_=key;lastKey_.route=blockRoute_;
        }
        const auto left=capture_.left(),right=capture_.right();
        for(int i=0;i<frames;++i){
            float wantedL=listening?(dormant?0.f:safeCue(left[static_cast<std::size_t>(i)])):l[i];
            float wantedR=listening?(dormant?0.f:safeCue(right[static_cast<std::size_t>(i)])):r[i];
            if(remaining_>0){
                const float blend=1.f-static_cast<float>(--remaining_)/64.f;
                wantedL=fromL_+(wantedL-fromL_)*blend;
                wantedR=fromR_+(wantedR-fromR_)*blend;
            }
            l[i]=lastL_=wantedL;r[i]=lastR_=wantedR;
        }
        appliedRoute_.store(blockRoute_);applied_.store(block_.ticket);
        if(!listening&&!remaining_){revoke(block_.ticket);resetAudio();}
        return true;
    }
private:
    struct Request {Key key{};std::uint64_t ticket=0;};
    static bool matches(const Key& k,std::uint64_t e,std::uint64_t v,std::uint64_t p) noexcept {
        return p&&k.epoch==e&&k.revision==v&&k.route==p;
    }
    static float safeCue(float v) noexcept {
        // Conservative fixed audition trim, independent of MAIN volume.
        return std::isfinite(v)?std::clamp(v*.25f,-.5f,.5f):0.f;
    }
    bool read(Request& r) const noexcept {
        const auto ticket=active_.load();if(!ticket)return false;
        const Key k{epoch_.load(),revision_.load(),route_.load(),ChannelId{channel_.load()}};
        if(active_.load()!=ticket)return false;
        r={k,ticket};return true;
    }
    void revoke(std::uint64_t ticket) noexcept {
        if(ticket)active_.compare_exchange_strong(ticket,0);
    }
    void resetAudio() noexcept {
        lastKey_={};lastTicket_=0;remaining_=0;
        lastL_=lastR_=fromL_=fromR_=0;applied_.store(0);appliedRoute_.store(0);
    }
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    std::uint64_t nextTicket_=0; // CONTROL only
    std::atomic<std::uint64_t> active_{0},epoch_{0},revision_{0},route_{0},channel_{0},applied_{0},appliedRoute_{0},invalidation_{0};
    Request block_{};Key lastKey_{};
    std::uint64_t blockRoute_=0;
    std::uint64_t lastTicket_=0;
    int remaining_=0;
    float lastL_=0,lastR_=0,fromL_=0,fromR_=0;
    DynamicPflCapture capture_{};
};
} // namespace armix::mixer
