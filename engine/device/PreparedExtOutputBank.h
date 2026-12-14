// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../core/ExternalStereoMix.h"
#include <utility>

namespace armix::device {
// CONTROL owns selection and can observe errors. Each active named endpoint
// gets one existing async render-only worker, shared by all routed channels.
// No method changes the primary ASIO/WASAPI manager or the STREAM sink.
template<class Sink> class PreparedExtOutputBank final {
public:
    using Mix=mixer::ExternalStereoMix;
    using Device=typename Sink::Device;
    using Name=decltype(std::declval<typename Sink::Result>().error);
    struct Choice {
        unsigned slot=Mix::maxEndpoints;
        std::uint64_t request=0;
        explicit operator bool() const noexcept{return request!=0;}
    };
    struct State {
        Device device;
        std::uint64_t epoch=0,request=0; // CONTROL serial, not an audio ticket
        bool opening=false;
        bool speakerProtected=false;
        std::uint64_t speakerStamp=0;
        Name error;
    };
private:
    Mix mix_;
    std::array<Sink,Mix::maxEndpoints> sinks_;
    std::array<State,Mix::maxEndpoints> state_{};
    std::uint64_t speakerSequence_=0;
public:
    void scan(){sinks_[0].scan();}
    auto inventory()const{return sinks_[0].inventory();}
    // CONTROL: retain/reuse the verified same endpoint; do not allow two
    // open workers for one endpoint. Caller fences primary/STREAM
    // reservations separately. Promotion rekeys the existing worker/PCM ticket,
    // purging all previously queued raw EXT before any DLMS PCM is emitted.
    Choice open(Device device,const Name& primary,std::uint64_t epoch,double rate,int period,bool speaker=false){
        if(!device.valid()||!epoch||!std::isfinite(rate)||rate<8000.||rate>384000.||period<=0||period>8192)return {};
        unsigned free=Mix::maxEndpoints;
        bool promoteInPlace=false;
        for(unsigned i=0;i<Mix::maxEndpoints;++i){
            auto& s=state_[i];
            if(s.request&&s.device.id==device.id){
                if(s.epoch!=epoch){close(i);free=i;break;}
                const bool promote=speaker&&!s.speakerProtected;
                speaker|=s.speakerProtected;
                if(!promote&&(s.opening||sinks_[i].ready(epoch)))return {i,s.request};
                // Keep the already verified stream open for a routing-only edit.
                promoteInPlace=promote&&!s.opening&&s.error.isEmpty()&&sinks_[i].ready(epoch);
                free=i;break;
            }
            if(!s.request&&free==Mix::maxEndpoints)free=i;
        }
        if(free==Mix::maxEndpoints)return {};
        const auto serial=sinks_[free].connect(device,primary,epoch,rate,period,promoteInPlace);
        if(serial)state_[free]={std::move(device),epoch,serial,true,speaker,speaker?++speakerSequence_:0,{}};
        return serial?Choice{free,serial}:Choice{};
    }
    bool owns(const Device& d)const noexcept{
        return std::any_of(state_.begin(),state_.end(),[&](const auto& s){
            return s.request&&s.error.isEmpty()&&(!d.id.empty()?s.device.id==d.id:
                (!d.name.empty()&&s.device.name==d.name));
        });
    }
    // Select only a ready, plain endpoint by its verified MMDevice ID.
    // Exact identity only: no friendly-name fallback.
    Choice plainReady(const Device& d,std::uint64_t epoch,bool includeProtected=false) const noexcept{
        for(unsigned i=0;i<Mix::maxEndpoints;++i){
            const auto& s=state_[i];
            if(s.request&&s.epoch==epoch&&s.device.id==d.id&&s.device.name==d.name&&
               (!s.speakerProtected||includeProtected)&&!s.opening&&s.error.isEmpty()&&sinks_[i].ready(epoch))
                return {i,s.request};
        }
        return {};
    }
    void poll(){
        mix_.pollRetirement();
        for(unsigned i=0;i<Mix::maxEndpoints;++i){
            auto& s=state_[i];
            if(auto result=sinks_[i].takeResult();result&&result->serial==s.request&&result->epoch==s.epoch){
                s.opening=false;s.error=std::move(result->error);
            }
            if(s.request&&!s.opening&&s.error.isEmpty()&&!sinks_[i].ready(s.epoch))
                s.error="Selected playback endpoint is no longer available";
        }
    }
    const State* state(Choice c)const noexcept{
        return c.slot<Mix::maxEndpoints&&state_[c.slot].request==c.request&&c.request?&state_[c.slot]:nullptr;
    }
    // CONTROL commits a complete accepted ChannelId -> endpoint mapping
    // after the worker has ACKed; newly opened destinations cannot steal
    // PCM while pending (old accepted mapping remains intact).
    bool install(std::uint64_t epoch,std::span<const Mix::Route> routes,Choice speaker={},Choice monitor={},std::uint64_t monitorGeneration=0,
                 const std::array<std::pair<Choice,unsigned>,Mix::maxSpeakerLanes>& speakerRoutes={}){
        Mix::Tickets tickets{};
        Mix::EndpointMask protectedSpeakers;
        std::uint64_t speakerStamp=0;
        if(speaker){
            const auto* s=state(speaker);
            if(!s||!s->speakerProtected||s->opening||s->epoch!=epoch||s->error.isNotEmpty())return false;
            tickets[speaker.slot]=sinks_[speaker.slot].capture(epoch);
            if(!tickets[speaker.slot])return false;
            protectedSpeakers.set(speaker.slot);speakerStamp=s->speakerStamp;
        }
        Mix::SpeakerLanes lanes{};
        for(unsigned i=0;i<speakerRoutes.size();++i)if(const auto choice=speakerRoutes[i].first){
            const auto* s=state(choice);
            if(!s||!s->speakerProtected||s->opening||s->epoch!=epoch||s->error.isNotEmpty()||speakerRoutes[i].second>1)return false;
            if(!tickets[choice.slot])tickets[choice.slot]=sinks_[choice.slot].capture(epoch);
            if(!tickets[choice.slot])return false;
            protectedSpeakers.set(choice.slot);
            lanes[i]={choice.slot,speakerRoutes[i].second,s->speakerStamp};
        }
        if(monitorGeneration){
            const auto* s=state(monitor);
            if(!s||s->epoch!=epoch||(s->speakerProtected&&!protectedSpeakers.test(monitor.slot))||s->opening||s->error.isNotEmpty())return false;
            tickets[monitor.slot]=sinks_[monitor.slot].capture(epoch);
            if(!tickets[monitor.slot])return false;
        }
        for(auto r:routes){
            if(r.endpoint>=Mix::maxEndpoints)return false;
            if(tickets[r.endpoint])continue;
            const auto& s=state_[r.endpoint];
            if(s.epoch!=epoch||!s.request||s.opening||s.error.isNotEmpty()||s.speakerProtected)return false;
            tickets[r.endpoint]=sinks_[r.endpoint].capture(epoch);
            if(!tickets[r.endpoint])return false;
        }
        return mix_.install(epoch,routes,tickets,protectedSpeakers,speakerStamp,monitor.slot,monitorGeneration,lanes);
    }
    // Optional worker readback; CONTROL only, no device enumeration or reset.
    auto playbackReceipt(Choice c) const noexcept
        requires requires(const Sink& s) { s.playbackReceipt(std::uint64_t{}); }
    {
        const auto* s=state(c);
        using Receipt=decltype(std::declval<const Sink&>().playbackReceipt(std::uint64_t{}));
        return s&&!s->opening&&s->error.isEmpty()?sinks_[c.slot].playbackReceipt(s->epoch):Receipt{};
    }
    void close(unsigned i){
        if(i>=Mix::maxEndpoints||!state_[i].request)return;
        sinks_[i].clear();state_[i]={};
    }
    void clear(){
        mix_.clear();
        for(unsigned i=0;i<Mix::maxEndpoints;++i)close(i);
    }
    // RT revoke only; later CONTROL decides reconnect; no driver stop/open.
    void invalidateSource()noexcept{for(auto& sink:sinks_)sink.invalidateSource();}
    auto begin(std::uint64_t epoch,int frames)noexcept{return Mix::Block(mix_,epoch,frames);}
    void finish(Mix::Block& block,bool ok)noexcept{
        block.finish(ok,[this](unsigned index,std::uint64_t epoch,std::uint64_t ticket,
                const float* l,const float* r,int frames)noexcept{
            sinks_[index].publish(epoch,ticket,l,r,frames);
        });
    }
};
}
