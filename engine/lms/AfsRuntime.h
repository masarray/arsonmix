// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "AfsAnalysis.h"
#include "AfsPrecisionNotch.h"
#include "PeqSpectrumTap.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

namespace armix::lms::afs {
// Single producer, single consumer. A failed push never changes ownership.
template<class T,std::size_t N> class Ring final {
    static_assert(N>1);
    std::array<T,N> items_{};
    alignas(64) std::atomic<std::size_t> write_{0};
    alignas(64) std::atomic<std::size_t> read_{0};
public:
    bool push(const T& v) noexcept {
        auto w=write_.load(std::memory_order_relaxed),next=(w+1)%N;
        if(next==read_.load(std::memory_order_acquire))return false;
        items_[w]=v;write_.store(next,std::memory_order_release);return true;
    }
    bool ready() const noexcept {return read_.load(std::memory_order_relaxed)!=write_.load(std::memory_order_acquire);}
    bool pop(T& v) noexcept {
        auto r=read_.load(std::memory_order_relaxed);
        if(r==write_.load(std::memory_order_acquire))return false;
        v=items_[r];read_.store((r+1)%N,std::memory_order_release);return true;
    }
};
// One scope runtime shared by the old/new crossover plans. Control creates and
// retires it off the audio thread. No worker/GUI owns the callback's bank.
class Runtime final {
public:
    enum class Mode:unsigned {fixed,live,hold,detect,bypass};
    enum class Source:unsigned {off,pre,post};
    using Clock=std::chrono::steady_clock;
    struct HistoryEntry {std::uint64_t revision{};int slot=-1;NotchSpec spec{};bool captured=false;};
    struct Snapshot {
        NotchBank::Bank captured{};
        Analysis::Spectrum spectrum{};
        Clock::time_point received{};
        std::uint64_t revision{},sequence{},modeIntent{},appliedIntent{},settledRevision{},dropped{},displayIntent{},continuity{};
        Source source=Source::off;
        std::array<std::uint64_t,24> generations{};
        std::array<HistoryEntry,16> history{};
        std::uint64_t historyCount{};
        Options options{};
        double rate=48000.;
        bool active=false;
        std::optional<Analysis::Candidate> candidate;
    };
private:
    struct Packet {
        std::array<float,Analysis::hop> l{},r{},postL{},postR{};
        std::uint64_t end{},intent{},continuity{},display{};
    };
    struct Proposal {NotchBank::Bank bank{};std::uint64_t revision{},intent{},end{},continuity{};bool manual=false;};
    struct Command {Edit edit;int slot;std::uint64_t generation;};
    const double rate_;
    PeqSpectrumTap<Ring> peqTap_;
    const NotchBank::Bank seed_;
    std::atomic<unsigned> options_;
    Ring<Command,17> commands_;
    std::atomic<bool> eligible_{false};
    Ring<Packet,5> pcm_;
    Ring<Proposal,2> proposals_;
    std::atomic<std::uint64_t> intent_{static_cast<unsigned>(Mode::bypass)},display_{0};
    std::atomic<std::uint64_t> accepted_{0},rejected_{0},settled_{0},appliedIntent_{static_cast<unsigned>(Mode::bypass)},drops_{0},continuityPublished_{1},topology_{1};
    // Audio-only state. All buffers are prepared before publication.
    NotchBank bank_;
    NotchBank::Bank retained_{};
    Packet packet_{};
    std::size_t fill_=0;
    std::uint64_t clock_=0,continuity_=1,audioIntent_=~std::uint64_t{0},audioDisplay_=0,revision_=0,audioTopology_=0;
    bool active_=false;
    // Worker publishes immutable copies; mutex only between non-RT readers.
    mutable std::mutex snapshotMutex_;
    Snapshot snapshot_{};
#if defined(__APPLE__)
    std::atomic<bool> stop_{false};
    std::thread worker_;
#else
    std::jthread worker_;
#endif
    static Mode mode(std::uint64_t v) noexcept {return static_cast<Mode>(v&7U);}
    static Source source(std::uint64_t v) noexcept {return static_cast<Source>(v&3U);}
    static bool detecting(Mode m) noexcept{return m==Mode::fixed||m==Mode::live||m==Mode::detect;}
#if defined(__APPLE__)
    void worker() noexcept {
#else
    void worker(std::stop_token stop) noexcept {
#endif
        Analysis pre,post;pre.reset(rate_);post.reset(rate_);
        std::unique_ptr<Analysis> peqAnalyzer;
        Snapshot local;local.spectrum.fill(-90.f);local.rate=rate_;local.captured=seed_;
        std::uint64_t generation=0;for(std::size_t i=0;i<seed_.size();++i)if(seed_[i].enabled)local.generations[i]=++generation;
        QuietRecovery recovery;unsigned lastOptions=~0u;
        std::uint64_t recoveryEnd=0;
        {std::lock_guard guard(snapshotMutex_);snapshot_=local;}
        std::optional<Proposal> pending;
        std::uint64_t lastEnd=0,lastIntent=~std::uint64_t{0},lastContinuity=0,lastDisplay=0,nextRev=0,lastSpectrum=0;
#if defined(__APPLE__)
        while(!stop_.load(std::memory_order_acquire)){
#else
        while(!stop.stop_requested()){
#endif
            const bool peqWork=peqTap_.consume(peqAnalyzer,rate_);
            bool changed=false;
            if(pending){
                if(accepted_.load(std::memory_order_acquire)==pending->revision){
                    for(std::size_t i=0;i<local.captured.size();++i)if(local.captured[i]!=pending->bank[i]){
                        local.generations[i]=++generation;recovery.reset(i);
                        const auto& n=pending->bank[i];local.history[local.historyCount++%local.history.size()]={pending->revision,int(i),n.enabled?n.spec:local.captured[i].spec,n.enabled};
                    }
                    local.captured=pending->bank;local.revision=pending->revision;pending.reset();changed=true;
                }
                else if(rejected_.load(std::memory_order_acquire)==pending->revision){pending.reset();changed=true;}
            }
            Command command{};
            if(!pending&&commands_.pop(command)){
                auto next=local.captured;
                const bool current=command.edit==Edit::clearLive||(command.slot>=0&&command.slot<24&&local.generations[std::size_t(command.slot)]==command.generation);
                if(current&&editBank(next,command.edit,command.slot)){
                    Proposal q{next,++nextRev,0,0,0,true};if(proposals_.push(q))pending=q;
                }
            }
            Packet p;
            if(pcm_.pop(p)){
                if(p.intent!=intent_.load(std::memory_order_acquire)||p.continuity!=continuityPublished_.load(std::memory_order_acquire)){
                    if(changed){std::lock_guard guard(snapshotMutex_);snapshot_=local;}
                    continue;
                }
                const auto encoded=options_.load(std::memory_order_acquire);
                const auto options=Options::decode(encoded);
                if(p.end!=lastEnd+Analysis::hop||p.intent!=lastIntent||p.continuity!=lastContinuity||encoded!=lastOptions){pre.reset(rate_);post.reset(rate_);lastSpectrum=0;local.candidate.reset();local.received={};recovery.reset();recoveryEnd=0;lastOptions=encoded;changed=true;}
                if(p.display!=lastDisplay){post.reset(rate_);lastSpectrum=0;local.received={};changed=true;}
                lastEnd=p.end;lastIntent=p.intent;lastContinuity=p.continuity;lastDisplay=p.display;
                const auto m=mode(p.intent);const auto s=source(p.display);
                const bool due=s!=Source::off&&p.end-lastSpectrum>=std::uint64_t(rate_/20.);
                const bool recover=m==Mode::live&&options.liftSeconds()>0&&std::any_of(local.captured.begin()+12,local.captured.end(),[](const auto& f){return f.enabled;});
                const bool recoveryDue=recover&&p.end-recoveryEnd>=std::uint64_t(rate_/20.);
                const auto a=pre.push(p.l,p.r,detecting(m),(due&&s==Source::pre)||recoveryDue,options);
                if(recoveryDue&&a.ready){
                    const auto elapsed=recoveryEnd?p.end-recoveryEnd:0;recoveryEnd=p.end;
                    for(std::size_t i=12;i<24;++i)if(local.captured[i].enabled){
                        const auto hz=local.captured[i].spec.hz;
                        const int k=std::clamp(int(std::lround(127.*std::log(hz/20.)/std::log(std::min(20000.,rate_*.5)/20.))),0,127);
                        float peak=-90.f;for(int j=std::max(0,k-1);j<=std::min(127,k+1);++j)peak=std::max(peak,a.spectrum[std::size_t(j)]);
                        if(recovery.observe(i,peak,elapsed,rate_,options.liftSeconds())&&!pending&&!a.candidate){
                            Proposal q{local.captured,++nextRev,p.intent,p.end,p.continuity};q.bank[i]={};if(proposals_.push(q))pending=q;
                        }
                    }
                }
                Analysis::Result b;
                if(s==Source::post)b=post.push(p.postL,p.postR,false,due);
                if(due&&p.display==display_.load(std::memory_order_acquire)){
                    const auto& v=s==Source::pre?a:b;
                    if(v.ready){local.spectrum=(s==Source::pre?pre:post).programSpectrum();local.source=s;local.displayIntent=p.display;local.continuity=p.continuity;local.received=Clock::now();++local.sequence;lastSpectrum=p.end;changed=true;}
                }
                if(a.candidate){local.candidate=a.candidate;changed=true;
                    if(!pending&&(m==Mode::fixed||m==Mode::live)){
                        const auto c=*a.candidate;const auto width=std::max({octaveBandwidth(c.hz,1./80),2.*c.uncertaintyHz,5.});
                        bool duplicate=false;for(const auto& n:local.captured)if(n.enabled&&std::abs(n.spec.hz-c.hz)<std::max(width,n.spec.bandwidthHz)*.5)duplicate=true;
                        // Conservative capture. Never evict an occupied slot to make room.
                        if(!duplicate)for(std::size_t i=m==Mode::fixed?0:12;i<(m==Mode::fixed?12u:24u);++i)if(!local.captured[i].enabled){
                            if(auto n=prepare({c.hz,6.,width},rate_)){
                                Proposal q{local.captured,++nextRev,p.intent,p.end,p.continuity};q.bank[i]=*n;
                                if(proposals_.push(q))pending=q;
                            }break;
                        }
                    }
                }
            }else if(!changed){if(peqWork)continue;std::this_thread::sleep_for(std::chrono::milliseconds(mode(intent_.load(std::memory_order_relaxed))==Mode::bypass&&source(display_.load(std::memory_order_relaxed))==Source::off?10:2));continue;}
            if(changed){std::lock_guard guard(snapshotMutex_);snapshot_=local;}
        }
    }
public:
    explicit Runtime(double rate,SavedSettings saved={}):rate_(rate),peqTap_(rate),seed_(prepareFixed(saved,rate)),options_(saved.options.valid()?saved.options.encode():Options{}.encode()),retained_(seed_){bank_.reset(rate_);snapshot_.captured=seed_;snapshot_.rate=rate_;
#if defined(__APPLE__)
        worker_=std::thread([this]{worker();});
#else
        worker_=std::jthread([this](std::stop_token s){worker(s);});
#endif
    }
    ~Runtime(){
#if defined(__APPLE__)
        stop_.store(true,std::memory_order_release);
#else
        worker_.request_stop();
#endif
        if(worker_.joinable())worker_.join();
    }
    Runtime(const Runtime&)=delete;Runtime& operator=(const Runtime&)=delete;
    // CONTROL only; mode and display revisions independently coalesce.
    void setMode(Mode m) noexcept {auto v=intent_.load(std::memory_order_relaxed);if(mode(v)!=m)intent_.store(((v&~7ULL)+8)|static_cast<unsigned>(m),std::memory_order_release);}
    using PeqTap=PeqSpectrumTap<Ring>;
    void setPeqTap(unsigned c,bool invalidate=false)noexcept{peqTap_.request(c,invalidate);}
    auto peqReadback()const{return peqTap_.read();}
    std::uint64_t peqIntent()const noexcept{return peqTap_.intent();}
    void peqGap()noexcept{peqTap_.gap();}
    void capturePeq(std::uint64_t key,const float* l,const float* r,int n)noexcept{peqTap_.capture(key,l,r,n);}
    void setSource(Source s) noexcept {auto v=display_.load(std::memory_order_relaxed);if(source(v)!=s)display_.store(((v&~3ULL)+4)|static_cast<unsigned>(s),std::memory_order_release);}
    bool edit(Edit e,int slot,std::uint64_t generation) {
        // Validate against the last acknowledged occupant before queueing; worker
        // revalidates because a capture/recovery may intervene.
        const auto s=read();auto next=s.captured;
        if(e!=Edit::clearLive&&(slot<0||slot>=24||s.generations[std::size_t(slot)]!=generation))return false;
        return editBank(next,e,slot)&&commands_.push({e,slot,generation});
    }
    void setOptions(Options options) noexcept {
        if(!options.valid()||options_.load(std::memory_order_relaxed)==options.encode())return;
        options_.store(options.encode(),std::memory_order_release);
        intent_.fetch_add(8,std::memory_order_release); // invalidate older detection proposals
    }
    Snapshot read() const {std::lock_guard guard(snapshotMutex_);auto s=snapshot_;s.modeIntent=intent_.load(std::memory_order_acquire);s.appliedIntent=appliedIntent_.load(std::memory_order_acquire);s.settledRevision=settled_.load(std::memory_order_acquire);s.dropped=drops_.load(std::memory_order_relaxed);s.options=Options::decode(options_.load(std::memory_order_acquire));s.active=eligible_.load(std::memory_order_acquire);if(s.displayIntent!=display_.load(std::memory_order_acquire)||s.continuity!=continuityPublished_.load(std::memory_order_acquire)){s.received={};s.candidate.reset();}return s;}
    // CONTROL: invalidate detection evidence after a real route topology change.
    // Existing installed filters remain until an explicit policy can revalidate them.
    void invalidateAnalysis() noexcept {topology_.fetch_add(1,std::memory_order_release);}
    // AUDIO only. Default bypass + hidden RTA incurs no branch copy once settled.
    bool requiresPcm() const noexcept {
        const auto i=intent_.load(std::memory_order_acquire);
        return !active_||i!=audioIntent_||mode(i)!=Mode::bypass||source(display_.load(std::memory_order_acquire))!=Source::off||proposals_.ready()||!bank_.settled()||audioTopology_!=topology_.load(std::memory_order_acquire);
    }
    // AUDIO only. Caller supplies a private branch copy and actual sink eligibility.
    void process(float* l,float* r,std::size_t n,bool eligible) noexcept {
        eligible_.store(eligible,std::memory_order_release);
        if(!eligible){peqGap();if(active_){active_=false;fill_=0;++continuity_;continuityPublished_.store(continuity_,std::memory_order_release);}return;}
        if(!l||!r||!n)return;
        const auto intent=intent_.load(std::memory_order_acquire),display=display_.load(std::memory_order_acquire);
        const bool resume=!active_;active_=true;
        const auto topology=topology_.load(std::memory_order_acquire);
        if(audioTopology_!=topology){audioTopology_=topology;fill_=0;++continuity_;continuityPublished_.store(continuity_,std::memory_order_release);}
        if(resume){bank_.reset(rate_);audioIntent_=~std::uint64_t{0};}
        if(intent!=audioIntent_||display!=audioDisplay_){fill_=0;audioDisplay_=display;}
        Proposal p;
        if(proposals_.pop(p)){
            if(p.manual||(p.intent==intent&&p.continuity==continuity_&&p.end<=clock_&&clock_-p.end<=std::uint64_t(rate_*.25))){
                retained_=p.bank;revision_=p.revision;accepted_.store(revision_,std::memory_order_release);audioIntent_=~std::uint64_t{0};
            }else rejected_.store(p.revision,std::memory_order_release);
        }
        if(audioIntent_!=intent){bank_.request(mode(intent)==Mode::bypass?NotchBank::Bank{}:retained_);audioIntent_=intent;}
        const bool observe=detecting(mode(intent))||source(display)!=Source::off;
        std::size_t offset=0;
        while(offset<n){const auto take=observe?std::min(n-offset,Analysis::hop-fill_):n-offset;
            if(observe)for(std::size_t i=0;i<take;++i){packet_.l[fill_+i]=l[offset+i];packet_.r[fill_+i]=r[offset+i];}
            bank_.process(l+offset,r+offset,take);
            if(observe&&source(display)==Source::post)for(std::size_t i=0;i<take;++i){packet_.postL[fill_+i]=l[offset+i];packet_.postR[fill_+i]=r[offset+i];}
            offset+=take;clock_+=take;
            if(observe&&(fill_+=take)==Analysis::hop){packet_.end=clock_;packet_.intent=intent;packet_.display=display;packet_.continuity=continuity_;if(!pcm_.push(packet_))drops_.fetch_add(1,std::memory_order_relaxed);fill_=0;}
        }
        if(bank_.settled()){settled_.store(revision_,std::memory_order_release);appliedIntent_.store(intent,std::memory_order_release);}
    }
};
} // namespace armix::lms::afs
