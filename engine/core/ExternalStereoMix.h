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
    static constexpr unsigned maxEndpoints=8,maxRoutes=256,maxFrames=8192,maxSpeakerLanes=8;
    struct SpeakerLane {unsigned endpoint,side;std::uint64_t stamp;};
    using SpeakerLanes=std::array<SpeakerLane,maxSpeakerLanes>;
    struct Route {std::uint64_t channel=0;unsigned endpoint=0;};
    using Tickets=std::array<std::uint64_t,maxEndpoints>;
    using EndpointMask=std::bitset<maxEndpoints>;
private:
    struct Plan {
        std::vector<Route> routes;
        Tickets tickets; // exact per-endpoint worker authorization
        EndpointMask protectedSpeakers;
        SpeakerLanes lanes;
        std::uint64_t monitorGeneration=0;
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
                 unsigned monitorSlot=maxEndpoints,std::uint64_t monitorGeneration=0,
                 SpeakerLanes lanes={}) {
        if(!epoch||routes.size()>maxRoutes||plans_.lastRevision()==std::numeric_limits<std::uint64_t>::max())return false;
        auto draft=std::make_unique<Store::Snapshot>();
        const auto previous=plans_.lastRevision();
        draft->deviceEpoch=epoch;draft->graphRevision=previous+1;
        draft->prepared=std::make_unique<Plan>();
        auto& target=*draft->prepared;
        target.routes.assign(routes.begin(),routes.end());
        std::sort(target.routes.begin(),target.routes.end(),[](const auto& a,const auto& b){return a.channel<b.channel;});
        if(stamp){
            if(protectedSpeakers.count()!=1)return false;
            for(unsigned i=0;i<maxEndpoints;++i)if(protectedSpeakers.test(i)){
                lanes[0]={i,0,stamp};lanes[1]={i,1,stamp};break;
            }
        }
        EndpointMask mapped;
        for(const auto& lane:lanes)if(lane.stamp){
            if(lane.endpoint>=maxEndpoints||lane.side>1||!tickets[lane.endpoint])return false;
            mapped.set(lane.endpoint);
        }
        if(mapped!=protectedSpeakers)return false;
        target.protectedSpeakers=mapped;target.lanes=lanes;
        for(unsigned i=0;i<maxEndpoints;++i)if(mapped.test(i))target.tickets[i]=tickets[i];
        if(monitorGeneration){
            if(monitorSlot>=maxEndpoints||!tickets[monitorSlot])return false;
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
        bool closed_=false,protectedMonitorMixed_=false,protectedMonitorRevoked_=false;
        int protectedFrames_=0,monitorSpeakerFrames_=0;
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
        bool hasSpeakers()const noexcept{return plan_&&plan_->protectedSpeakers.any();}
        std::uint64_t laneStamp(unsigned lane)const noexcept{
            return plan_&&lane<maxSpeakerLanes?plan_->lanes[lane].stamp:0;
        }
        std::uint64_t speakerStamp()const noexcept{return laneStamp(0);}
        const float* speakerLaneFeed(unsigned lane,int offset,int count)const noexcept{
            if(!laneStamp(lane)||closed_||offset<0||count<=0||offset>frames_||count>frames_-offset)return nullptr;
            const auto route=plan_->lanes[lane];
            const auto& pcm=owner_.scratch_[route.endpoint];
            return (route.side?pcm.right.data():pcm.left.data())+offset;
        }
        bool usesProtectedMonitor(std::uint64_t generation)const noexcept{
            return plan_&&!closed_&&generation&&generation==plan_->monitorGeneration&&
                plan_->protectedSpeakers.test(plan_->monitorSlot);
        }
        // The default monitor is the SAME logical MAIN already entering DLMS;
        // do not add a second correlated copy. Only a distinct, selected
        // programme can be summed into its accepted speaker lanes before DSP.
        void addProtectedMonitor(std::uint64_t generation,int offset,int count,
                                 const float* left,const float* right)noexcept{
            if(!usesProtectedMonitor(generation)||!left||!right||offset<0||count<1||
               offset>frames_||count>frames_-offset)return;
            protectedMonitorMixed_=true;
            auto& dest=owner_.scratch_[plan_->monitorSlot];
            for(int i=0;i<count;++i){
                const auto sum=[](float a,float b)noexcept{
                    const auto v=a+(std::isfinite(b)?b:0.f);
                    return std::isfinite(v)?v:0.f;
                };
                dest.left[offset+i]=sum(dest.left[offset+i],left[i]);
                dest.right[offset+i]=sum(dest.right[offset+i],right[i]);
            }
        }
        bool protectedMonitorRendered(std::uint64_t generation)const noexcept{
            return usesProtectedMonitor(generation)&&monitorSpeakerFrames_==frames_;
        }
        std::array<const float*,2> speakerFeed(int offset,int count)const noexcept{
            return {speakerLaneFeed(0,offset,count),speakerLaneFeed(1,offset,count)};
        }
        void installSpeakerLanes(int offset,int count,const std::array<const float*,maxSpeakerLanes>& processed) noexcept {
            if(!hasSpeakers()||closed_||offset!=protectedFrames_||count<=0||count>frames_-offset)return;
            protectedFrames_+=count;
            bool monitorRendered=false;
            // The stage has already consumed all private EXT feeds for this slice.
            // Replace raw PCM, then sum only processed lanes in their output side.
            for(unsigned i=0;i<maxEndpoints;++i)if(plan_->protectedSpeakers.test(i)){
                auto& dst=owner_.scratch_[i];
                std::fill_n(dst.left.data()+offset,count,0.f);
                std::fill_n(dst.right.data()+offset,count,0.f);
                touched_.set(i);
            }
            for(unsigned lane=0;lane<maxSpeakerLanes;++lane){
                const auto route=plan_->lanes[lane];
                const auto* src=processed[lane];
                if(!route.stamp||!src)continue;
                if(route.endpoint==plan_->monitorSlot)monitorRendered=true;
                auto& dst=owner_.scratch_[route.endpoint];
                auto* out=(route.side?dst.right.data():dst.left.data())+offset;
                for(int i=0;i<count;++i){
                    const auto sum=out[i]+(std::isfinite(src[i])?src[i]:0.f);
                    out[i]=std::isfinite(sum)?sum:0.f;
                }
            }
            if(monitorRendered&&monitorSpeakerFrames_==offset)monitorSpeakerFrames_+=count;
        }
        void installSpeakerSlice(int offset,int count,const std::array<const float*,2>& processed) noexcept {
            installSpeakerLanes(offset,count,{processed[0],processed[1]});
        }
        // The independent MON permission and the endpoint plan must agree
        // on the same generation. A protected speaker slot cannot accept raw MON.
        bool monitor(std::uint64_t generation,const float* left,const float* right) noexcept{
            if(!plan_||closed_||!generation||generation!=plan_->monitorGeneration||usesProtectedMonitor(generation)||!left||!right)return false;
            monitorL_=left;monitorR_=right;return true;
        }
        void cancelMonitor() noexcept{
            monitorL_=monitorR_=nullptr;
            protectedMonitorRevoked_=protectedMonitorMixed_;
        }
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
                if(i==plan_->monitorSlot&&protectedMonitorRevoked_)readable=false;
                publish(i,epoch_,ticket,readable?dest.left.data():nullptr,
                        readable?dest.right.data():nullptr,frames_);
            }
        }
    };
};
}
