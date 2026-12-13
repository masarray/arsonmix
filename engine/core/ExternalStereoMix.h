// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "RealtimeRoutePublisher.h"
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace armix::mixer {
// Borrowed callback-local view; no PCM ownership or repeat render.
struct ChannelPostFaderTap {
    void* context=nullptr;
    void (*consume)(void*,std::uint64_t,const float*,const float*,int) noexcept=nullptr;
    explicit operator bool() const noexcept{return context&&consume;}
};

// One primary graph, one mixed stereo stream per selected endpoint. The
// endpoint reader/fifo has its own clock and receives PCM through finish().
class ExternalStereoMix final {
public:
    static constexpr unsigned maxEndpoints=8,maxRoutes=256,maxFrames=8192;
    struct Route {std::uint64_t channel=0;unsigned endpoint=0;};
    using Tickets=std::array<std::uint64_t,maxEndpoints>;
    using EndpointMask=std::bitset<maxEndpoints>;
private:
    struct Plan {
        std::vector<Route> routes;
        Tickets tickets; // exact per-endpoint worker authorization
        EndpointMask protectedSpeakers;
        std::uint64_t speakerStamp=0, monitorGeneration=0;
        unsigned monitorSlot=maxEndpoints;
    };
    using Store=armix::rt::RealtimeRoutePublisher<Plan>;
    Store plans_;
    struct Stereo {std::array<float,maxFrames> left,right;};
    std::array<Stereo,maxEndpoints> scratch_; // single producer, one callback
public:
    // CONTROL only. Prepare before publication. Invalid retargets never
    // disturb the previous mapping; empty is an explicit disconnect.
    bool install(std::uint64_t epoch, std::span<const Route> routes,const Tickets& tickets,const EndpointMask& protectedSpeakers={},std::uint64_t stamp=0,
                 unsigned monitorSlot=maxEndpoints,std::uint64_t monitorGeneration=0) {
        if(!epoch||routes.size()>maxRoutes||plans_.lastRevision()==std::numeric_limits<std::uint64_t>::max())return false;
        auto draft=std::make_unique<Store::Snapshot>();
        const auto previous=plans_.lastRevision();
        draft->deviceEpoch=epoch;draft->graphRevision=previous+1;
        draft->prepared=std::make_unique<Plan>();
        auto& target=*draft->prepared;
        target.routes.assign(routes.begin(),routes.end());
        std::sort(target.routes.begin(),target.routes.end(),[](const auto& a,const auto& b){return a.channel<b.channel;});
        if(protectedSpeakers.count()>1||(protectedSpeakers.any()!=bool(stamp)))return false; // one graph auxiliary pair
        target.protectedSpeakers=protectedSpeakers;target.speakerStamp=stamp;
        for(unsigned i=0;i<maxEndpoints;++i)if(protectedSpeakers.test(i)){
            if(!tickets[i])return false;
            target.tickets[i]=tickets[i];
        }
        if(monitorGeneration){
            if(monitorSlot>=maxEndpoints||protectedSpeakers.test(monitorSlot)||!tickets[monitorSlot])return false;
            target.monitorSlot=monitorSlot;
            target.monitorGeneration=monitorGeneration;
            target.tickets[monitorSlot]=tickets[monitorSlot];
        }
        std::uint64_t last=0;
        for(const auto& r:target.routes){
            if(!r.channel||r.channel==last||r.endpoint>=maxEndpoints||!tickets[r.endpoint])return false;
            target.tickets[r.endpoint]=tickets[r.endpoint];last=r.channel;
        }
        return plans_.publish(std::move(draft),previous,epoch)==Store::Result::applied;
    }
    void clear() noexcept {plans_.unpublish();} // CONTROL
    void pollRetirement() noexcept {(void)plans_.pollRetirement();} // CONTROL

    class Block final {
        ExternalStereoMix& owner_;
        Store::ReadLease lease_;
        const Plan* plan_=nullptr;
        std::uint64_t epoch_=0;
        int frames_=0,offset_=0,sliceFrames_=0;
        std::bitset<maxEndpoints> touched_;
        bool closed_=false;
        int protectedFrames_=0;
        const float* monitorL_=nullptr;
        const float* monitorR_=nullptr;
        static void capture(void* context,std::uint64_t id,const float* l,const float* r,int count)noexcept{
            auto& self=*static_cast<Block*>(context);
            if(self.closed_||!self.plan_||count!=self.sliceFrames_||!l||!r)return;
            const auto& routes=self.plan_->routes;
            const auto route=std::lower_bound(routes.begin(),routes.end(),id,[](const Route& row,std::uint64_t key){return row.channel<key;});
            if(route==routes.end()||route->channel!=id)return;
            auto& dest=self.owner_.scratch_[route->endpoint];
            auto* const outL=dest.left.data()+self.offset_;
            auto* const outR=dest.right.data()+self.offset_;
            for(int i=0;i<count;++i){
                const auto a=outL[i]+(std::isfinite(l[i])?l[i]:0.f);
                const auto b=outR[i]+(std::isfinite(r[i])?r[i]:0.f);
                outL[i]=std::isfinite(a)?a:0.f;
                outR[i]=std::isfinite(b)?b:0.f;
            }
            self.touched_.set(route->endpoint);
        }
    public:
        Block(ExternalStereoMix& owner,std::uint64_t epoch,int frames)noexcept:owner_(owner),lease_(owner.plans_.acquire(!epoch)),epoch_(epoch),frames_(frames){
            if(frames<=0||frames>static_cast<int>(maxFrames))return;
            if(const auto* s=lease_.get(epoch))if(!s->prepared->routes.empty()||s->prepared->protectedSpeakers.any()||s->prepared->monitorGeneration)plan_=s->prepared.get();
            if(plan_)for(unsigned i=0;i<maxEndpoints;++i)if(plan_->tickets[i]){
                auto& dest=owner_.scratch_[i];
                std::fill_n(dest.left.data(),frames,0.f);std::fill_n(dest.right.data(),frames,0.f);
            }
        }
        // One matching quantum at a time from the same graph callback.
        ChannelPostFaderTap slice(int offset,int count) noexcept{
            if(!plan_||closed_||offset<0||count<=0||offset>frames_||count>frames_-offset)return {};
            offset_=offset;sliceFrames_=count;return {this,&capture};
        }
        // The one DLMS AUX pair is owned by the same endpoint as EXT, but
        // post-fader material is only a private input to the speaker DSP.
        // A missing, muted or stale speaker is silence, never raw EXT.
        std::array<const float*,2> speakerFeed(int offset,int count) const noexcept {
            if(const auto dst=speakerDestination(offset,count))
                return {dst->left.data()+offset,dst->right.data()+offset};
            return {};
        }
        std::uint64_t speakerStamp()const noexcept{return plan_?plan_->speakerStamp:0;}
        void installSpeakerSlice(int offset,int count,const std::array<const float*,2>& processed) noexcept {
            auto* dst=speakerDestination(offset,count);
            if(!dst||offset!=protectedFrames_)return;
            protectedFrames_+=count;
            const auto side=[offset,count](const float* pcm,float* out){
                if(pcm)std::copy_n(pcm,count,out+offset);
                else std::fill_n(out+offset,count,0.f);
            };
            side(processed[0],dst->left.data());side(processed[1],dst->right.data());
            for(unsigned i=0;i<maxEndpoints;++i)if(plan_->protectedSpeakers.test(i))touched_.set(i);
        }
    private:
        Stereo* speakerDestination(int offset,int count) const noexcept {
            if(!plan_||closed_||offset<0||count<=0||offset>frames_||count>frames_-offset)return nullptr;
            for(unsigned i=0;i<maxEndpoints;++i)if(plan_->protectedSpeakers.test(i))return &owner_.scratch_[i];
            return nullptr;
        }
    public:
        // The independent MON permission and the endpoint plan must agree
        // on the same generation. A protected speaker slot cannot accept raw MON.
        bool monitor(std::uint64_t generation,const float* left,const float* right) noexcept{
            if(!plan_||closed_||!generation||generation!=plan_->monitorGeneration||!left||!right)return false;
            monitorL_=left;monitorR_=right;return true;
        }
        void cancelMonitor() noexcept{monitorL_=monitorR_=nullptr;}
        template<class Publish> void finish(bool ok,Publish&& publish) noexcept{
            static_assert(noexcept(publish(unsigned{},std::uint64_t{},std::uint64_t{},nullptr,nullptr,int{})));
            if(closed_)return;
            closed_=true;
            if(!plan_)return;
            for(unsigned i=0;i<maxEndpoints;++i)if(const auto ticket=plan_->tickets[i]){
                auto& dest=owner_.scratch_[i];
                bool readable=ok&&touched_.test(i)&&
                    (!plan_->protectedSpeakers.test(i)||protectedFrames_==frames_);
                if(i==plan_->monitorSlot&&monitorL_&&monitorR_){
                    for(int frame=0;frame<frames_;++frame){
                        const auto merge=[readable,frame](float* dst,const float* monitor) noexcept {
                            const auto m=std::isfinite(monitor[frame])?monitor[frame]:0.f;
                            const auto sum=(readable?dst[frame]:0.f)+m;
                            dst[frame]=std::isfinite(sum)?sum:0.f;
                        };
                        merge(dest.left.data(),monitorL_);merge(dest.right.data(),monitorR_);
                    }
                    readable=true;
                }
                // Worker validates exact epoch and ticket; stale blocks cannot
                // move to another speaker. A silent/failed graph still clocks
                // the accepted ring, never replaying the previous PCM.
                publish(i,epoch_,ticket,readable?dest.left.data():nullptr,
                        readable?dest.right.data():nullptr,frames_);
            }
        }
    };
};
}
