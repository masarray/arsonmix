// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LmsOfflineDraft.h"
#include "AfsRuntime.h"
#include "PreparedInputPeq.h"
#include "../core/RealtimeRoutePublisher.h"
#include <bitset>

namespace armix::lms {
// Single DLMS render over leased MAIN PCM; no device ownership.
// Optional separately clocked playback is supplied as two bounded producer buffers.
// CONTROL submits validated pin identities, AUDIO uses the leased MAIN PCM.
// MAIN/MONITOR retain exclusive pins. Explicit speaker-owned EXT feeds are processed here.
class LiveSpeakerOutputStage final {
public:
    static constexpr int maxPins=256,maxRoutes=32,fadeSamples=128;
    static constexpr int extraChannels=8;
    static constexpr int destinationCount(int physical) noexcept {
        return physical>0&&physical<=maxPins?std::min(maxPins,physical+extraChannels):physical;
    }
    using LaneStamps=std::array<std::uint64_t,extraChannels>;
    using Occupied=std::bitset<maxPins>;
    struct Route {std::string outputId,identity;int ordinal=-1;bool mute=false;std::uint64_t speakerStamp=0;};
    enum class Status:int {pending,live,occupied,missing,muted};
    struct Readback {
        std::uint64_t epoch=0,revision=0,appliedRevision=0,preparedRevision=0,frames=0;
        double sampleRate=0.;
        bool pending=false,failed=false;
        std::array<Status,maxPins> status{};
        std::array<float,maxPins> peak{};
        std::array<std::uint64_t,maxPins> compressorGr{},limiterMeter{};
    };
private:
    struct Intent {
        std::uint64_t epoch=0,revision=0;
        double rate=0.;int capacity=0,count=0,physicalCount=0;
        OfflineSpeakerDraft design;std::vector<Route> routes;
        std::array<std::uint64_t,maxPins> token{};
    };
    struct Plan {
        std::uint64_t epoch=0,revision=0;int capacity=0,count=0,physicalCount=0,historyFrames=0;
        std::array<std::uint64_t,maxPins> token{};
        std::array<float*,maxPins> buffers{};
        std::array<int,maxPins> destinationIndex{};
        std::array<std::uint64_t,extraChannels> speakerStamps{};
        std::size_t destinationCount=0;
        std::vector<float> scratch;
        std::unique_ptr<PreparedSpeakerSystem> dsp;
        bool render(const float* l,const float* r,int n,int tapIndex=-1,float* tap=nullptr,int limiter=-1,
                    float* const* hardware=nullptr,const Occupied& shared={},
                    const std::array<const float*,extraChannels>& auxiliaryFeed={},
                    const LaneStamps& stamps={}) noexcept {
            std::array<const float*,maxRoutes> feed{};
            if(hardware&&shared.any())for(int pin=0;pin<physicalCount;++pin){
                const int index=destinationIndex[static_cast<std::size_t>(pin)];
                if(index>=0&&shared.test(static_cast<std::size_t>(pin)))
                    feed[static_cast<std::size_t>(index)]=hardware[pin];
            }
            bool hasFeed=shared.any();
            for(int pin=physicalCount;pin<count;++pin){
                const auto* pcm=auxiliaryFeed[static_cast<std::size_t>(pin-physicalCount)];
                const int index=destinationIndex[static_cast<std::size_t>(pin)];
                if(pcm&&index>=0&&speakerStamps[static_cast<std::size_t>(pin-physicalCount)]==stamps[static_cast<std::size_t>(pin-physicalCount)]){
                    feed[static_cast<std::size_t>(index)]=pcm;hasFeed=true;
                }
            }
            return dsp->process(epoch,revision,l,r,buffers.data(),count,n,true,tapIndex,tap,limiter,
                hasFeed?std::span<const float* const>(feed.data(),destinationCount):std::span<const float* const>{});
        }
    };
    struct Transition {
        std::shared_ptr<Plan> old,next; // no refcount traffic on AUDIO
        std::shared_ptr<afs::Runtime> afsRuntime; // leased by the transition; shared across plan edits
        std::array<float,8192> afsL{},afsR{},peqOutput{}; // private source and one selected output tap
        std::shared_ptr<PreparedInputPeq> inputNext,inputPrevious;
        int inputFade=fadeSamples;
        // Warm replacement delay history while the old authorized path plays.
        int elapsed=0,warmup=0;
        std::array<int,maxPins> ramp{};
        std::atomic<bool> settled{false};
        std::atomic<std::uint64_t> frames{0};
        // One coherent bounded batch. CONTROL writes atomics between odd/even
        // sequence values; AUDIO tries once per slice and keeps the old targets
        // on contention. No spinning, locks, allocation or ownership traffic.
        mutable std::atomic<std::uint64_t> gainSequence{0};
        mutable std::array<std::atomic<float>,maxRoutes> gainTargets{};
        std::size_t gainCount=0;
        std::uint64_t audioGainRevision=0;
        std::atomic<std::uint64_t> appliedIntent{0};
        std::array<std::atomic<int>,maxPins> status{};
        std::array<std::atomic<float>,maxPins> peak{};
    };
    using Publisher=armix::rt::RealtimeRoutePublisher<Transition>;
    Publisher publisher_;
    std::optional<Intent> desired_;
    std::shared_ptr<Plan> current_;
    std::shared_ptr<afs::Runtime> afsRuntime_;
    std::uint64_t afsEpoch_=0;
    double afsRate_=0.;
    std::uint64_t afsScope_=1;
    afs::Runtime::Source afsSource_=afs::Runtime::Source::off;
    unsigned peqTapCode_=0;
    std::atomic<int> limiterPin_{-1};
    std::array<std::atomic<std::uint64_t>,maxPins> authority_{};
    // Once a physical EXT pin is explicitly shared with a speaker, never
    // fall back to unfiltered audio on that pin during the same device lease.
    std::array<std::atomic<std::uint64_t>,maxPins> externalProtectionEpoch_{};
    std::array<std::atomic<std::uint64_t>,maxPins> externalShareEpoch_{};
    std::atomic<std::uint64_t> hasProtectedExternalEpoch_{0};
    std::uint64_t revision_=0,token_=0;
    bool dirty_=false,failed_=false;
    static const OutputPatch* output(const OfflineSpeakerDraft& d,const std::string& id) noexcept {
        for(const auto& p:d.outputs)if(p.outputId==id)return &p;
        return nullptr;
    }
    static bool sameRoute(const Intent& a,const Intent& b,const Route& r) noexcept {
        for(const auto& old:a.routes)if(old.ordinal==r.ordinal&&old.outputId==r.outputId&&
            old.identity==r.identity&&old.mute==r.mute&&old.speakerStamp==r.speakerStamp){
            const auto* x=output(a.design,r.outputId);const auto* y=output(b.design,r.outputId);
            return x&&y&&x->section==y->section&&x->sourceSide==y->sourceSide;
        }
        return false;
    }
    static bool sameDspExceptGain(const Intent& a,const Intent& b) noexcept {
        if(a.epoch!=b.epoch||a.rate!=b.rate||a.count!=b.count||a.physicalCount!=b.physicalCount||a.capacity!=b.capacity||
           a.design.ways!=b.design.ways||a.design.stereo!=b.design.stereo||
           a.design.crossoverHz!=b.design.crossoverHz||a.design.inputPeq!=b.design.inputPeq||a.routes.size()!=b.routes.size())return false;
        for(std::size_t i=0;i<a.routes.size();++i){
            const auto& x=a.routes[i];const auto& y=b.routes[i];
            if(x.outputId!=y.outputId||x.identity!=y.identity||x.ordinal!=y.ordinal||x.mute!=y.mute||x.speakerStamp!=y.speakerStamp)return false;
            const auto* p=output(a.design,x.outputId);const auto* q=output(b.design,y.outputId);
            if(!p||!q||p->section!=q->section||p->sourceSide!=q->sourceSide||p->delayMs!=q->delayMs||
               p->polarityInverted!=q->polarityInverted||p->limiterEnabled!=q->limiterEnabled||
               p->ceilingDbfs!=q->ceilingDbfs||p->compressor!=q->compressor||p->peq.size()!=q->peq.size())return false;
            for(std::size_t j=0;j<p->peq.size();++j){const auto& e=p->peq[j];const auto& f=q->peq[j];
                if(e.frequencyHz!=f.frequencyHz||e.q!=f.q||e.gainDb!=f.gainDb||e.enabled!=f.enabled)return false;}
        }
        return true;
    }
    static void publishGains(const Transition& t,const Intent& w) noexcept {
        // seq_cst is confined to bounded per-edit/per-block mailbox traffic.
        // No individual control writes can be observed as an accepted batch.
        const auto seq=w.revision*2;
        t.gainSequence.store(seq-1,std::memory_order_seq_cst);
        for(std::size_t i=0;i<w.routes.size();++i)
            t.gainTargets[i].store(static_cast<float>(std::pow(10.,output(w.design,w.routes[i].outputId)->gainDb/20.)),std::memory_order_seq_cst);
        t.gainSequence.store(seq,std::memory_order_seq_cst);
    }
    static std::shared_ptr<Plan> prepare(const Intent& w){
        auto p=std::make_shared<Plan>();
        p->epoch=w.epoch;p->revision=w.revision;p->capacity=w.capacity;p->count=w.count;p->physicalCount=w.physicalCount;p->token=w.token;p->destinationIndex.fill(-1);
        SpeakerSystemRequest req;
        req.deviceEpoch=w.epoch;req.graphRevision=w.revision;req.sampleRate=w.rate;
        req.maxFrames=w.capacity;req.activeOutputChannels=w.count;req.ways=w.design.ways;
        req.stereo=w.design.stereo;req.digitalOutputOnly=true;req.crossoverHz=w.design.crossoverHz;
        const auto samples=w.routes.size()*static_cast<std::size_t>(w.capacity);
        if(samples>req.scratchBudgetBytes/sizeof(float))return {};
        req.scratchBudgetBytes-=samples*sizeof(float);p->scratch.resize(samples);
        for(std::size_t i=0;i<w.routes.size();++i){
            const auto& r=w.routes[i];auto patch=*output(w.design,r.outputId);
            patch.portIdentity=r.identity;patch.mute=r.mute;
            patch.prepareAdditionalInput=r.ordinal<w.physicalCount||r.speakerStamp!=0;
            if(!r.mute)p->historyFrames=std::max(p->historyFrames,static_cast<int>(std::ceil((patch.delayMs+(patch.compressor.enabled?4.*double(patch.compressor.settings.attackMs):0.))*w.rate/1000.)));
            req.outputs.push_back(std::move(patch));req.verifiedPorts.push_back({r.identity,r.ordinal});
            p->buffers[static_cast<std::size_t>(r.ordinal)]=p->scratch.data()+i*static_cast<std::size_t>(w.capacity);
            p->destinationIndex[static_cast<std::size_t>(r.ordinal)]=static_cast<int>(i);
            if(r.ordinal>=w.physicalCount)p->speakerStamps[static_cast<std::size_t>(r.ordinal-w.physicalCount)]=r.speakerStamp;
        }
        p->destinationCount=w.routes.size();
        // Delayed samples must also contain settled crossover history. Bound
        // the extra pre-roll to four cycles of the lowest validated split.
        if(p->historyFrames&&!w.design.crossoverHz.empty())
            p->historyFrames+=static_cast<int>(std::ceil(4.*w.rate/w.design.crossoverHz.front()));
        if(!PreparedSpeakerSystem::prepare(req,p->dsp).ok())return {};
        return p;
    }
public:
    bool submit(std::uint64_t epoch,double rate,int capacity,int physical,const OfflineSpeakerDraft& design,
                std::vector<Route> routes,bool enableAuxSlots=false,int explicitSharedOrdinal=-1){
        const int count=enableAuxSlots?destinationCount(physical):physical;
        if(routes.empty()){if(explicitSharedOrdinal!=-1)return false;clear();return true;}
        if(!epoch||count<1||count>maxPins||capacity<1||capacity>8192||routes.size()>maxRoutes||
           !std::isfinite(rate)||rate<8000.||rate>384000.||!OfflineSpeakerDraftPolicy::valid(design))return false;
        Intent w{epoch,revision_+1,rate,capacity,count,physical,design,std::move(routes),{}};
        w.design.designRateHz=rate;
        if(!OfflineSpeakerDraftPolicy::valid(w.design))return false;
        Occupied used;std::unordered_set<std::string> ids,names;
        for(const auto& r:w.routes){
            if(r.ordinal<0||r.ordinal>=count||r.identity.empty()||r.identity.starts_with("DEMO-")||
               used.test(static_cast<std::size_t>(r.ordinal))||!ids.insert(r.outputId).second||
               !names.insert(r.identity).second||!output(w.design,r.outputId))return false;
            used.set(static_cast<std::size_t>(r.ordinal));
        }
        if(explicitSharedOrdinal!=-1&&(explicitSharedOrdinal<0||explicitSharedOrdinal>=physical||
           !used.test(static_cast<std::size_t>(explicitSharedOrdinal))))return false;
        if(desired_&&desired_->epoch!=epoch)clear();
        for(const auto& r:w.routes)if(!r.mute){
            const auto i=static_cast<std::size_t>(r.ordinal);
            w.token[i]=desired_&&sameRoute(*desired_,w,r)&&desired_->token[i]?desired_->token[i]:++token_;
        }
        if(afsRuntime_)afsRuntime_->setOptions(w.design.afsSettings.options);
        if(afsRuntime_&&desired_){
            bool topologyChanged=desired_->epoch!=w.epoch||desired_->rate!=w.rate||desired_->routes.size()!=w.routes.size();
            for(const auto& r:w.routes)if(!sameRoute(*desired_,w,r)){topologyChanged=true;break;}
            if(topologyChanged)afsRuntime_->invalidateAnalysis();
        }
        if(desired_&&desired_->epoch==epoch)for(const auto& prior:desired_->routes){
            const bool unchanged=std::any_of(w.routes.begin(),w.routes.end(),[&](const auto& route){
                return route.ordinal==prior.ordinal&&route.outputId==prior.outputId&&route.identity==prior.identity;
            });
            if(!unchanged)externalShareEpoch_[static_cast<std::size_t>(prior.ordinal)].store(0,std::memory_order_release);
        }
        revision_=w.revision;
        // A changed pin/band/mute immediately loses its old authorization.
        // Unchanged destinations continue while the latest DSP intent coalesces.
        for(std::size_t i=0;i<authority_.size();++i)authority_[i].store(w.token[i],std::memory_order_release);
        // Only an explicit, verified output patch can authorize an existing EXT
        // contribution to this speaker. Revoke old route tokens before arming.
        if(explicitSharedOrdinal>=0)protectExternalPin(epoch,explicitSharedOrdinal);
        const auto* installed=publisher_.controlPrepared(epoch,publisher_.lastRevision());
        const bool hot=desired_&&!dirty_&&!failed_&&installed&&installed->settled.load(std::memory_order_acquire)&&
            installed->gainCount==w.routes.size()&&sameDspExceptGain(*desired_,w);
        if(hot)publishGains(*installed,w);
        desired_=std::move(w);dirty_=!hot;failed_=false;return true;
    }
    bool updateDesign(const OfflineSpeakerDraft& d){
        if(!desired_)return true;
        return submit(desired_->epoch,desired_->rate,desired_->capacity,desired_->physicalCount,d,desired_->routes,desired_->count!=desired_->physicalCount);
    }
    bool updateRoutes(const OfflineSpeakerDraft& d,std::vector<Route> routes){
        if(routes.empty()){clear();return true;}
        return desired_&&submit(desired_->epoch,desired_->rate,desired_->capacity,desired_->physicalCount,d,std::move(routes),desired_->count!=desired_->physicalCount);
    }
    void clear() noexcept {
        for(auto& a:authority_)a.store(0,std::memory_order_release);
        for(auto& a:externalShareEpoch_)a.store(0,std::memory_order_release);
        desired_.reset();dirty_=false;failed_=false;publisher_.unpublish();current_.reset();
        if(afsRuntime_)++afsScope_;
        afsRuntime_.reset();afsEpoch_=0;afsRate_=0.;
    }
    const std::vector<Route>& routes() const noexcept {
        static const std::vector<Route> empty;return desired_?desired_->routes:empty;
    }
    std::uint64_t desiredEpoch() const noexcept {return desired_?desired_->epoch:0;}
    // Existing message-thread poll; no wait and one latest pending intent.
    void poll(std::uint64_t epoch) noexcept {
        publisher_.pollRetirement();
        if(desired_&&desired_->epoch!=epoch){clear();return;}
        if(!desired_||!dirty_)return;
        const auto* prior=publisher_.controlPrepared(epoch,publisher_.lastRevision());
        if(prior&&!prior->settled.load(std::memory_order_acquire))return;
        try {
            auto plan=prepare(*desired_);
            if(!plan){dirty_=false;failed_=true;return;}
            auto t=std::make_unique<Transition>();t->next=plan;
            // Allocate only on CONTROL. Existing crossover/gain edits retain the same runtime.
            if(!afsRuntime_||afsEpoch_!=epoch||afsRate_!=desired_->rate){
                afsRuntime_=std::make_shared<afs::Runtime>(desired_->rate,desired_->design.afsSettings);afsEpoch_=epoch;afsRate_=desired_->rate;
                ++afsScope_;afsRuntime_->setSource(afsSource_);afsRuntime_->setPeqTap(peqTapCode_);
            }
            t->afsRuntime=afsRuntime_;
            const bool inputChanged=!prior||!prior->inputNext||!prior->inputNext->matches(desired_->rate,desired_->design.inputPeq);
            if(inputChanged){
                t->inputNext=std::make_shared<PreparedInputPeq>(desired_->rate,desired_->design.inputPeq);
                if(prior&&prior->inputNext&&(prior->inputNext->active()||t->inputNext->active())){
                    t->inputPrevious=prior->inputNext;t->inputFade=0;
                }
            }else t->inputNext=prior->inputNext;
            t->gainCount=desired_->routes.size();publishGains(*t,*desired_);
            if(current_&&current_->epoch==epoch&&current_->count==plan->count&&current_->physicalCount==plan->physicalCount&&current_->capacity==plan->capacity)
                t->old=current_;
            if(t->old)t->warmup=plan->historyFrames;
            if(prior&&t->old)for(std::size_t i=0;i<t->ramp.size();++i)
                if(t->old->token[i]&&t->old->token[i]==plan->token[i]&&
                   prior->status[i].load(std::memory_order_acquire)==static_cast<int>(Status::live))t->ramp[i]=fadeSamples;
            auto snap=std::make_unique<Publisher::Snapshot>();snap->deviceEpoch=epoch;
            snap->graphRevision=desired_->revision;snap->prepared=std::move(t);
            const auto rev=publisher_.lastRevision();
            const auto result=prior?publisher_.publishContinuous(std::move(snap),rev,epoch):
                publisher_.publish(std::move(snap),rev,epoch);
            if(result==Publisher::Result::applied){current_=std::move(plan);dirty_=false;failed_=false;if(inputChanged&&prior)afsRuntime_->invalidateAnalysis();afsRuntime_->setPeqTap(peqTapCode_,true);}
            else if(result!=Publisher::Result::retirementFull){dirty_=false;failed_=true;}
        }catch(...){dirty_=false;failed_=true;}
    }
    Readback readback(std::uint64_t epoch) const noexcept {
        Readback r;r.epoch=epoch;
        if(!desired_||desired_->epoch!=epoch)return r;
        r.revision=desired_->revision;r.sampleRate=desired_->rate;r.pending=dirty_;r.failed=failed_;
        const auto* p=publisher_.controlPrepared(epoch,publisher_.lastRevision());
        if(!p){r.pending=!r.failed;return r;}
        r.preparedRevision=publisher_.lastRevision();
        r.appliedRevision=p->appliedIntent.load(std::memory_order_acquire);
        r.pending=r.pending||r.appliedRevision!=r.revision||!p->settled.load(std::memory_order_acquire);r.frames=p->frames.load(std::memory_order_acquire);
        for(const auto& route:desired_->routes){
            const auto i=static_cast<std::size_t>(route.ordinal);
            if(route.mute){r.status[i]=Status::muted;continue;}
            if(p->next->token[i]!=desired_->token[i])continue;
            r.status[i]=static_cast<Status>(p->status[i].load(std::memory_order_acquire));
            r.peak[i]=p->peak[i].load(std::memory_order_acquire);
            const int dest=p->next->destinationIndex[i];
            if(!r.pending&&!r.failed&&r.status[i]==Status::live&&dest>=0){
                r.compressorGr[i]=p->next->dsp->compressorGr(static_cast<std::size_t>(dest));
                if(limiterPin_.load(std::memory_order_relaxed)==route.ordinal)r.limiterMeter[i]=p->next->dsp->limiterMeter(static_cast<std::size_t>(dest));
            }
        }
        return r;
    }
    // CONTROL-only bench/readback interface. No physical route can be armed here.
    // Explicit experimental FIELD mode only; session restore always bypasses.
    std::optional<afs::Runtime::Snapshot> afsReadback() const {
        if(!afsRuntime_)return {};
        return afsRuntime_->read();
    }
    std::uint64_t afsScope() const noexcept {return afsScope_;}
    void setPeqTap(int pin)noexcept{peqTapCode_=pin==-2?1u:pin>=0&&pin<maxPins?unsigned(pin+2):0u;if(afsRuntime_)afsRuntime_->setPeqTap(peqTapCode_);}
    auto peqReadback()const -> std::optional<afs::Runtime::PeqTap::Snapshot>{if(!afsRuntime_)return {};return afsRuntime_->peqReadback();}
    void setLimiterTap(int pin)noexcept{limiterPin_.store(pin,std::memory_order_release);}
    void setAfsSpectrum(afs::Runtime::Source s) noexcept {afsSource_=s;if(afsRuntime_)afsRuntime_->setSource(s);}
    bool setAfsMode(afs::Runtime::Mode m) noexcept {if(!afsRuntime_)return false;afsRuntime_->setMode(m);return true;}
    bool editAfs(afs::Edit e,int slot,std::uint64_t generation) noexcept {try{return afsRuntime_&&afsRuntime_->edit(e,slot,generation);}catch(...){return false;}}
    void setAfsOptions(afs::Options options) noexcept {
        if(desired_)desired_->design.afsSettings.options=options;
        if(afsRuntime_)afsRuntime_->setOptions(options);
    }
    void syncAfsFixed(const std::array<afs::NotchSpec,12>& fixed) noexcept {if(desired_)desired_->design.afsSettings.fixed=fixed;}
    void suspendAfs(std::uint64_t epoch) noexcept {
        auto lease=publisher_.acquire();
        if(const auto* s=lease.get(epoch);s&&s->prepared->afsRuntime)s->prepared->afsRuntime->process(nullptr,nullptr,0,false);
    }
    bool externalPinProtected(std::uint64_t epoch,int ordinal) const noexcept {
        return epoch&&ordinal>=0&&ordinal<maxPins&&
            externalProtectionEpoch_[static_cast<std::size_t>(ordinal)].load(std::memory_order_acquire)==epoch;
    }
    void protectExternalPin(std::uint64_t epoch,int ordinal) noexcept {
        if(!epoch||ordinal<0||ordinal>=maxPins)return;
        externalProtectionEpoch_[static_cast<std::size_t>(ordinal)].store(epoch,std::memory_order_release);
        externalShareEpoch_[static_cast<std::size_t>(ordinal)].store(epoch,std::memory_order_release);
        hasProtectedExternalEpoch_.store(epoch,std::memory_order_release);
    }
    Occupied sharedExternalPins(std::uint64_t epoch,int count,const Occupied& used) const noexcept {
        Occupied pins;
        if(!epoch||hasProtectedExternalEpoch_.load(std::memory_order_acquire)!=epoch)return pins;
        for(int i=0;i<std::min(count,maxPins);++i)
            if(used.test(static_cast<std::size_t>(i))&&externalPinProtected(epoch,i))
                pins.set(static_cast<std::size_t>(i));
        return pins;
    }
    bool externalShareAuthorized(std::uint64_t epoch,int ordinal) const noexcept {
        return epoch&&ordinal>=0&&ordinal<maxPins&&
            externalShareEpoch_[static_cast<std::size_t>(ordinal)].load(std::memory_order_acquire)==epoch;
    }
    Occupied authorizedExternalFeed(std::uint64_t epoch,int count,const Occupied& protectedPins) const noexcept {
        Occupied pins;
        if(protectedPins.any())for(int i=0;i<std::min(count,maxPins);++i)
            if(protectedPins.test(static_cast<std::size_t>(i))&&externalShareAuthorized(epoch,i))
                pins.set(static_cast<std::size_t>(i));
        return pins;
    }
    static void suppressUnprocessedExternal(float* const* hw,int count,int frames,
                                             const Occupied& protectedPins,const Occupied& written) noexcept {
        const auto blocked=protectedPins&~written;
        if(hw&&frames>0&&blocked.any())for(int pin=0;pin<std::min(count,maxPins);++pin)
            if(blocked.test(static_cast<std::size_t>(pin))&&hw[pin])
                std::fill_n(hw[pin],frames,0.f);
    }
    class Render final {
        LiveSpeakerOutputStage& owner_;Publisher::ReadLease lease_;Transition* t_=nullptr;
    public:
        Render(LiveSpeakerOutputStage& owner,std::uint64_t epoch,bool allowed) noexcept
            :owner_(owner),lease_(owner.publisher_.acquire()){
            if(const auto* s=lease_.get(epoch)){
                if(allowed)t_=s->prepared.get();
                else if(s->prepared->afsRuntime)s->prepared->afsRuntime->process(nullptr,nullptr,0,false);
            }
        }
        bool active() const noexcept {return t_!=nullptr;}
        Occupied process(const float* l,const float* r,float* const* hw,int physical,int n,const Occupied& occupied,
                         const std::array<float*,extraChannels>& auxiliary={},const Occupied& shared={},
                         const std::array<const float*,extraChannels>& auxiliaryFeed={},
                         const LaneStamps& stamps={}) noexcept {
            Occupied written;
            auto* t=t_;if(!t||!hw||!l||!r||physical<1||n<1||n>t->next->capacity)return written;
            const int count=t->next->count;
            if(physical!=t->next->physicalCount)return written;
            const auto dst=[&](int pin) noexcept {
                if(pin<physical)return hw[pin];
                const auto side=static_cast<std::size_t>(pin-physical);
                return t->next->speakerStamps[side]==stamps[side]?auxiliary[side]:nullptr;
            };
            const auto seq=t->gainSequence.load(std::memory_order_seq_cst);
            if(!(seq&1U)&&seq/2!=t->audioGainRevision){
                std::array<float,maxRoutes> gains{};
                for(std::size_t i=0;i<t->gainCount;++i)gains[i]=t->gainTargets[i].load(std::memory_order_seq_cst);
                if(t->gainSequence.load(std::memory_order_seq_cst)==seq){
                    for(std::size_t i=0;i<t->gainCount;++i)t->next->dsp->setDigitalGain(i,gains[i]);
                    t->audioGainRevision=seq/2;
                }
            }
            const int transitionFrames=t->warmup+fadeSamples;
            bool copied=false;
            if(t->inputNext&&(t->inputNext->active()||t->inputFade<fadeSamples)){
                std::copy_n(l,n,t->afsL.data());std::copy_n(r,n,t->afsR.data());copied=true;
                PreparedInputPeq::render(*t->inputNext,t->inputPrevious.get(),t->inputFade,fadeSamples,t->afsL.data(),t->afsR.data(),n);
                l=t->afsL.data();r=t->afsR.data();
            }
            int tapIndex=-1,limitIndex=-1;std::uint64_t tapIntent=0;
            const auto selected=[&](int pin){if(pin<0||pin>=count)return -1;const auto i=std::size_t(pin);const auto token=owner_.authority_[i].load(std::memory_order_acquire);return !occupied.test(i)&&dst(pin)&&token&&t->next->token[i]==token?t->next->destinationIndex[i]:-1;};
            if(t->settled.load(std::memory_order_relaxed))limitIndex=selected(owner_.limiterPin_.load(std::memory_order_acquire));
            if(auto* afs=t->afsRuntime.get()){
                bool eligible=false;
                for(int pin=0;pin<count;++pin){
                    const auto i=static_cast<std::size_t>(pin);
                    if(occupied.test(i)||!dst(pin))continue;
                    const auto token=owner_.authority_[i].load(std::memory_order_acquire);
                    if(token&&(t->next->token[i]==token||(t->elapsed<transitionFrames&&t->old&&t->old->token[i]==token))){eligible=true;break;}
                }
                tapIntent=afs->peqIntent();const auto tapCode=afs::Runtime::PeqTap::code(tapIntent);
                if(eligible&&tapCode&&t->settled.load(std::memory_order_relaxed)){
                    if(tapCode==1)afs->capturePeq(tapIntent,l,r,n);
                    else {tapIndex=selected(int(tapCode)-2);if(tapIndex<0)afs->peqGap();}
                }else afs->peqGap();
                if(!eligible)afs->process(nullptr,nullptr,0,false);
                else if(afs->requiresPcm()){
                    if(!copied){std::copy_n(l,n,t->afsL.data());std::copy_n(r,n,t->afsR.data());}
                    afs->process(t->afsL.data(),t->afsR.data(),static_cast<std::size_t>(n),true);
                    l=t->afsL.data();r=t->afsR.data();
                }
            }
            if(!t->next->render(l,r,n,tapIndex,tapIndex>=0?t->peqOutput.data():nullptr,limitIndex,hw,shared,auxiliaryFeed,stamps)){
                if(t->afsRuntime)t->afsRuntime->peqGap();
                return written;
            }
            if(tapIndex>=0&&t->afsRuntime)t->afsRuntime->capturePeq(tapIntent,t->peqOutput.data(),nullptr,n);
            const bool oldOk=t->elapsed<transitionFrames&&t->old&&t->old->render(l,r,n,-1,nullptr,-1,hw,shared,auxiliaryFeed,stamps);
            for(int pin=0;pin<count;++pin){
                const auto i=static_cast<std::size_t>(pin);
                const auto token=owner_.authority_[i].load(std::memory_order_acquire);
                const auto allowed=[&](const Plan& p){return pin<physical||p.speakerStamps[static_cast<std::size_t>(pin-physical)]==stamps[static_cast<std::size_t>(pin-physical)];};
                const bool next=token&&t->next->token[i]==token&&allowed(*t->next),
                    old=token&&oldOk&&t->old->token[i]==token&&allowed(*t->old);
                if(!next&&!old)continue;
                auto* const dest=dst(pin);
                if(occupied.test(i)||!dest){
                    t->ramp[i]=0;t->peak[i].store(0.f,std::memory_order_release);
                    t->status[i].store(static_cast<int>(occupied.test(i)?Status::occupied:Status::missing),std::memory_order_release);continue;
                }
                written.set(i);
                const auto* a=old?t->old->buffers[i]:nullptr;const auto* b=next?t->next->buffers[i]:nullptr;
                auto& ramp=t->ramp[i];float peak=0.f;
                for(int j=0;j<n;++j){
                    const int afterWarmup=t->elapsed+j+1-t->warmup;
                    const float x=std::clamp(static_cast<float>(afterWarmup)/fadeSamples,0.f,1.f);
                    if(!a&&afterWarmup<=0){dest[j]=0.f;continue;}
                    const float y=static_cast<float>(ramp<fadeSamples?++ramp:fadeSamples)/fadeSamples;
                    const float v=(a?(a[j]*(1.f-x)+(b?b[j]*x:0.f)):(b?b[j]:0.f))*y;
                    dest[j]=v;peak=std::max(peak,std::abs(v));
                }
                t->peak[i].store(peak,std::memory_order_release);t->status[i].store(static_cast<int>(Status::live),std::memory_order_release);
            }
            t->elapsed=std::min(transitionFrames,t->elapsed+n);t->frames.fetch_add(static_cast<std::uint64_t>(n),std::memory_order_release);
            t->appliedIntent.store(t->audioGainRevision,std::memory_order_release);
            if(t->elapsed>=transitionFrames)t->settled.store(true,std::memory_order_release);
            return written;
        }
    };
};
} // namespace armix::lms
