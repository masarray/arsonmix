// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>
#include <type_traits>
#include <vector>

namespace armix::midi {
// Transport-neutral, non-PCM control plane. Device generation never reused.
enum class Family : uint8_t { cc, note, pitchBend };
enum class Param : uint8_t { fader, pan, mute, solo, fxRackBypass, fxSlotBypass, globalFxBypass, inputTrim, wireSum, sendGain, sendEnabled, fxParameter, fxParameterToggle, soundPadTrigger, playerPlay, playerPause, playerStop, playerNext, panic, streamArm, streamDisarm, showRecall, pflToggle }; // Keep persisted parameter numbers append-only.
struct Source {
    uint64_t binding=0;
    uint8_t channel=0, number=0;
    Family family=Family::cc;
    bool operator==(const Source& b) const noexcept {
        return binding==b.binding && channel==b.channel && number==b.number && family==b.family;
    }
};
// Exact bounded identities; no persisted vendor parameter ordinal.
struct FxIdentity {
    std::array<char,97> parameter{};
    std::array<char,257> catalog{};
    bool operator==(const FxIdentity& b)const noexcept{return parameter==b.parameter&&catalog==b.catalog;}
    bool operator<(const FxIdentity& b)const noexcept{return parameter==b.parameter?catalog<b.catalog:parameter<b.parameter;}
    bool empty()const noexcept{return std::all_of(parameter.begin(),parameter.end(),[](char c){return !c;})&&std::all_of(catalog.begin(),catalog.end(),[](char c){return !c;});}
    template<size_t N> static bool assign(std::array<char,N>& out,std::string_view in)noexcept{
        if(in.empty()||in.size()>=N||std::any_of(in.begin(),in.end(),[](char c){return c<32||c>126;}))return false;
        out.fill(0);std::copy(in.begin(),in.end(),out.begin());return true;
    }
    template<size_t N> static bool checked(const std::array<char,N>& a)noexcept{
        const auto end=std::find(a.begin(),a.end(),char{0});
        return end!=a.begin()&&end!=a.end()&&std::all_of(a.begin(),end,[](char c){return c>=32&&c<=126;})&&
            std::all_of(end,a.end(),[](char c){return c==0;});
    }
    bool valid()const noexcept{return checked(parameter)&&checked(catalog);}
};
// The actual saved Show UUID, never a list ordinal, name or truncated hash.
using ShowIdentity=std::array<char,37>;
inline bool validShowIdentity(const ShowIdentity& id) noexcept {
    if(id[36]!=0)return false;
    for(size_t i=0;i<36;++i){
        const auto c=id[i];
        if(i==8||i==13||i==18||i==23){if(c!='-')return false;}
        else if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F')))return false;
    }
    return true;
}
struct Target {
    uint64_t session=0, channel=0;
    Param param=Param::fader;
    uint64_t insert=0; // exact durable g5c numeric identity, never a slot
    bool banked=false; // explicit surface-relative input slot (1..8)
    uint64_t edge=0,destination=0; // exact parallel SEND identity
    FxIdentity fx{};
    uint64_t actionId=0; // explicit pad number, one-based; no FX-slot alias
    ShowIdentity show{};
    bool selected=false; // explicit surface-selected channel, not a saved ChannelId
    bool focused=false; // catalog-relative FX parameter on an explicitly pinned instance
    bool operator==(const Target& b) const noexcept {
        return session==b.session && channel==b.channel && param==b.param && insert==b.insert && banked==b.banked && edge==b.edge && destination==b.destination && fx==b.fx && actionId==b.actionId && show==b.show && selected==b.selected && focused==b.focused;
    }
};
inline bool triggerParam(Param p)noexcept{return p==Param::soundPadTrigger||p==Param::playerPlay||p==Param::playerPause||p==Param::playerStop||p==Param::playerNext||p==Param::panic||p==Param::streamArm||p==Param::streamDisarm||p==Param::showRecall||p==Param::pflToggle;}
inline bool binary(Param p) noexcept {return triggerParam(p)|| p==Param::mute||p==Param::solo||p==Param::fxRackBypass||p==Param::fxSlotBypass||p==Param::globalFxBypass||p==Param::sendEnabled||p==Param::fxParameterToggle;}
inline bool send(Param p)noexcept{return p==Param::sendGain||p==Param::sendEnabled;}
inline bool fxParameter(Param p)noexcept{return p==Param::fxParameter||p==Param::fxParameterToggle;}
enum class Layer : uint8_t { fixed, bank, selected, focused };
inline Layer layer(const Target& t)noexcept{return t.banked?Layer::bank:t.selected?Layer::selected:t.focused?Layer::focused:Layer::fixed;}
inline bool surfaceRelative(const Target& t)noexcept{return layer(t)!=Layer::fixed;}
inline bool valid(Target t) noexcept {
    if(t.param==Param::showRecall){if(!validShowIdentity(t.show))return false;}
    else if(t.show!=ShowIdentity{})return false;
    if(t.focused)return t.session&&t.channel==1&&!t.banked&&!t.selected&&!t.insert&&!t.edge&&!t.destination&&!t.actionId&&t.show==ShowIdentity{}&&fxParameter(t.param)&&t.fx.valid();
    if(t.selected)return t.session&&t.channel==1&&!t.banked&&!t.insert&&!t.edge&&!t.destination&&!t.actionId&&t.fx.empty()&&t.show==ShowIdentity{}&&
        (t.param==Param::fader||t.param==Param::pan||t.param==Param::mute||t.param==Param::solo);
    if(triggerParam(t.param))return t.session&&t.channel&&!t.banked&&!t.insert&&!t.edge&&!t.destination&&t.fx.empty()&&(t.param==Param::soundPadTrigger?t.actionId>=1&&t.actionId<=64:t.actionId==0);
    if(t.actionId)return false;
    if(fxParameter(t.param))return t.session&&t.channel&&t.insert&&t.insert<=999999999999999999ULL&&!t.banked&&!t.edge&&!t.destination&&t.fx.valid();
    if(!t.fx.empty())return false;
    if(send(t.param))return t.session&&t.channel&&!t.banked&&!t.insert&&t.edge&&t.destination&&t.destination!=t.channel;
    if(t.edge||t.destination)return false;
    if(t.banked)return t.session&&t.channel>=1&&t.channel<=8&&!t.insert&&
        (t.param==Param::fader||t.param==Param::pan||t.param==Param::mute||t.param==Param::solo);
    return t.session&&t.channel&&(t.param==Param::fader||t.param==Param::pan||t.param==Param::inputTrim||t.param==Param::wireSum||binary(t.param))&&
        (t.param==Param::fxSlotBypass?t.insert>0&&t.insert<=999999999999999999ULL:t.insert==0);
}
inline bool valid(Source s) noexcept {
    return s.binding&&s.channel<16&&s.number<128&&
        (s.family==Family::note||(s.family==Family::cc&&s.number<120)||(s.family==Family::pitchBend&&s.number==0));
}
struct Packet {
    uint64_t binding=0,generation=0,sequence=0;
    uint8_t status=0,a=0,b=0;
};
static_assert(std::is_trivially_copyable_v<Packet>);
struct Event {Source source; uint64_t generation,sequence; uint16_t value;};
inline uint16_t maximum(Family family)noexcept{return family==Family::pitchBend?16383:127;}
inline std::optional<Event> decode(Packet p) noexcept {
    if(!p.binding||!p.generation||!p.sequence||p.a>127||p.b>127)return {};
    const auto kind=p.status&0xf0;
    Source s{p.binding,static_cast<uint8_t>(p.status&15),p.a,Family::cc};
    if(kind==0xb0 && p.a<120)return Event{s,p.generation,p.sequence,p.b};
    if(kind==0xe0){s.family=Family::pitchBend;s.number=0;return Event{s,p.generation,p.sequence,static_cast<uint16_t>(p.a|(uint16_t(p.b)<<7))};}
    if(kind!=0x80 && kind!=0x90)return {};
    s.family=Family::note;
    return Event{s,p.generation,p.sequence,static_cast<uint8_t>(kind==0x80?0:p.b)};
}
// One queue per endpoint. Consumer is single control owner; producer guard
// permits concurrent callback attempts without waiting; overflow/contended
// ingress invalidates the affected endpoint on the control side.
template<size_t N=4096> class Ingress {
    static_assert(N>=2 && (N&(N-1))==0 && N<=65536);
    static_assert(std::atomic<uint32_t>::is_always_lock_free);
    std::array<Packet,N> items_{};
    std::atomic<uint32_t> write_{0},read_{0},lost_{0};
    std::atomic_flag producer_=ATOMIC_FLAG_INIT;
public:
    bool push(Packet p) noexcept {
        if(producer_.test_and_set(std::memory_order_acquire)){
            lost_.fetch_add(1,std::memory_order_relaxed);return false;
        }
        const auto w=write_.load(std::memory_order_relaxed);
        const auto r=read_.load(std::memory_order_acquire);
        if(w-r==N){
            lost_.fetch_add(1,std::memory_order_relaxed);
            producer_.clear(std::memory_order_release);return false;
        }
        items_[w&(N-1)]=p;
        write_.store(w+1,std::memory_order_release);
        producer_.clear(std::memory_order_release);return true;
    }
    std::optional<Packet> pop() noexcept {
        const auto r=read_.load(std::memory_order_relaxed);
        if(r==write_.load(std::memory_order_acquire))return {};
        const auto p=items_[r&(N-1)];
        read_.store(r+1,std::memory_order_release);return p;
    }
    uint32_t takeLoss() noexcept {return lost_.exchange(0,std::memory_order_acq_rel);}
};
// Explicit encoder convention; never infer relative from absolute CC values.
enum class Mode : uint8_t { pickup, relativeTwosComplement, relativeBinaryOffset, relativeSignMagnitude, cc14 };
inline bool valid(Mode m) noexcept {return m==Mode::pickup||m==Mode::relativeTwosComplement||m==Mode::relativeBinaryOffset||m==Mode::relativeSignMagnitude||m==Mode::cc14;}
inline bool relative(Mode m)noexcept{return m==Mode::relativeTwosComplement||m==Mode::relativeBinaryOffset||m==Mode::relativeSignMagnitude;}
inline int relativeDelta(Mode mode,uint8_t value) noexcept {
    if(value>127)return 0;
    switch(mode){
        case Mode::relativeTwosComplement:return value<64?int(value):int(value)-128;
        case Mode::relativeBinaryOffset:return int(value)-64;
        case Mode::relativeSignMagnitude:return value<64?int(value):64-int(value);
        case Mode::pickup:case Mode::cc14:return 0;
    }
    return 0;
}
// Integer percentages keep portable profile/session codecs exact.
struct Response {
    int low=0,high=100;bool inverted=false;
    constexpr bool operator==(const Response& other)const noexcept {
        return low==other.low&&high==other.high&&inverted==other.inverted;
    }
    constexpr bool operator!=(const Response& other)const noexcept {return !(*this==other);}
    double lower()const noexcept{return low*.01;}
    double upper()const noexcept{return high*.01;}
    double span()const noexcept{return (high-low)*.01;}
};
inline bool valid(Response r)noexcept{return r.low>=0&&r.high<=100&&r.low<r.high;}
struct Mapping {uint64_t id=0; Source source; Target target;Mode mode=Mode::pickup;Response response{};};
inline bool valid(const Mapping& m) noexcept {
    return m.id&&valid(m.source)&&valid(m.target)&&
        (m.source.family==Family::cc||(m.source.family==Family::note?binary(m.target.param):!binary(m.target.param)))&&valid(m.mode)&&valid(m.response)&&(!binary(m.target.param)||m.response==Response{})&&
        (m.mode==Mode::pickup||(m.source.family==Family::cc&&!binary(m.target.param)&&(m.mode!=Mode::cc14||m.source.number<32)));
}
// Reuse a physical control across exclusive surface layers, never fan-out.
inline bool mappingOverlaps(const Mapping& a,const Mapping& b)noexcept{
    if(a.target==b.target)return true;
    if(surfaceRelative(a.target)&&surfaceRelative(b.target)&&layer(a.target)!=layer(b.target))return false;
    const auto companion=[](const Mapping& high,const Mapping& other){
        auto s=high.source;s.number=static_cast<uint8_t>(s.number+32);
        return high.mode==Mode::cc14&&s==other.source;
    };
    return a.source==b.source||companion(a,b)||companion(b,a);
}
enum class Edit { ok, invalid, conflict, full, missing };
enum class Conflict { reject, replace };
class Registry {
    static constexpr size_t maxMappings=2048;
    std::vector<Mapping> entries_;
public:
    Registry(){entries_.reserve(maxMappings);}
    const auto& entries() const noexcept{return entries_;}
    // Control-thread only; stage a copy and persist before publishing to runtime.
    // M1 fixed one-to-one; intentional fan-out deferred rather than silently replacing.
    Edit upsert(Mapping m,Conflict policy=Conflict::reject){
        if(!valid(m))return Edit::invalid;
        const auto overlaps=[&](const Mapping& x){return mappingOverlaps(x,m);};
        if(std::any_of(entries_.begin(),entries_.end(),[&](const Mapping& x){
            return x.id!=m.id&&overlaps(x);})&&policy==Conflict::reject)return Edit::conflict;
        const auto remove=[&](const Mapping& x){return x.id==m.id||(policy==Conflict::replace&&overlaps(x));};
        if(entries_.size()==maxMappings&&std::none_of(entries_.begin(),entries_.end(),remove))return Edit::full;
        entries_.erase(std::remove_if(entries_.begin(),entries_.end(),remove),entries_.end());
        entries_.push_back(m);return Edit::ok;
    }
    Edit erase(uint64_t id){
        auto it=std::find_if(entries_.begin(),entries_.end(),[&](auto& m){return m.id==id;});
        if(it==entries_.end())return Edit::missing;
        entries_.erase(it);return Edit::ok;
    }
};
enum class LearnPhase { idle, armed, candidate, pending };
class Learn {
    LearnPhase phase_=LearnPhase::idle;
    Target target_{};
    uint64_t context_=0,start_=0;
    Mode mode_=Mode::pickup;
    std::optional<Event> first_,candidate_;
public:
    LearnPhase phase()const noexcept{return phase_;}
    std::optional<Event> candidate()const noexcept{return candidate_;}
    Target target()const noexcept{return target_;}
    Mode mode()const noexcept{return mode_;}
    bool arm(Target t,uint64_t context,uint64_t start,Mode mode=Mode::pickup) noexcept {
        if(!valid(t)||!context||phase_==LearnPhase::pending||!valid(mode)||(binary(t.param)&&mode!=Mode::pickup))return false;
        cancel();target_=t;context_=context;start_=start;mode_=mode;phase_=LearnPhase::armed;return true;
    }
    // Absolute controls require two distinct values with >=2 steps of travel.
    // Note learns on press, not release. Binary CC learns above threshold.
    bool observe(Event e,uint64_t context) noexcept {
        if(phase_!=LearnPhase::armed||context!=context_||e.sequence<=start_||
           !valid(e.source)||!e.generation||e.value>maximum(e.source.family))return false;
        if(e.source.family==Family::note&&!binary(target_.param))return false;
        if(e.source.family==Family::pitchBend&&(binary(target_.param)||mode_!=Mode::pickup))return false;
        if(mode_==Mode::cc14&&(e.source.family!=Family::cc||e.source.number>=32))return false;
        if(binary(target_.param)){
            if(e.value<64 && e.source.family==Family::cc)return false;
            if(!e.value)return false;
        }else{
            if(relative(mode_)&&relativeDelta(mode_,static_cast<uint8_t>(e.value))==0)return false;
            if(!first_||!(first_->source==e.source)||first_->generation!=e.generation){
                first_=e;return false;
            }
            if(!relative(mode_)&&std::abs(int(e.value)-int(first_->value))<(e.source.family==Family::pitchBend?16:2))return false;
        }
        candidate_=e;phase_=LearnPhase::candidate;return true;
    }
    bool beginCommit() noexcept {
        if(phase_!=LearnPhase::candidate)return false;
        phase_=LearnPhase::pending;return true;
    }
    // Pending persistence owns completion. Cancel cannot fake rollback.
    bool finish() noexcept {
        if(phase_!=LearnPhase::pending)return false;
        phase_=LearnPhase::idle;first_.reset();candidate_.reset();return true;
    }
    bool cancel() noexcept {
        if(phase_==LearnPhase::pending)return false;
        phase_=LearnPhase::idle;first_.reset();candidate_.reset();return true;
    }
};
// After context/accepted external change, first sample is observation only.
// At crossing emit accepted anchor (no overshoot). Subsequent movement is
// piecewise relative to the anchor, retaining physical end-stop reachability.
class Pickup {
    bool seen_=false,tracking_=false;
    double prev_=0,anchorHardware_=0,anchorTarget_=0;
public:
    void reset() noexcept {seen_=tracking_=false;}
    bool tracking()const noexcept{return tracking_;}
    std::optional<double> feed(uint16_t value,double accepted,uint16_t max=127) noexcept {
        if(!max||value>max||!std::isfinite(accepted)||accepted<0||accepted>1)return {};
        const double x=double(value)/max;
        if(!seen_){seen_=true;prev_=x;return {};}
        if(!tracking_){
            const bool crossed=(prev_<=accepted&&x>=accepted)||(prev_>=accepted&&x<=accepted);
            prev_=x;
            if(!crossed&&std::abs(x-accepted)>1.0/max)return {};
            tracking_=true;anchorHardware_=x;anchorTarget_=accepted;
            return accepted;
        }
        double y=anchorTarget_;
        if(x>anchorHardware_&&anchorHardware_<1)
            y+=(1-anchorTarget_)*(x-anchorHardware_)/(1-anchorHardware_);
        else if(x<anchorHardware_&&anchorHardware_>0)
            y=anchorTarget_*x/anchorHardware_;
        // Endpoint capture can begin at a hardware end. Moving away then
        // returning reaches the end, without a jump on the initial capture.
        if(x==0&&prev_>0)y=0;
        if(x==1&&prev_<1)y=1;
        prev_=x;return std::clamp(y,0.0,1.0);
    }
};
class Toggle {
    bool observed_=false,down_=false;
public:
    void reset() noexcept {observed_=down_=false;}
    bool feed(uint8_t v,Family f) noexcept {
        const bool d=f==Family::note?v!=0:(down_?v>32:v>=64);
        const bool fire=observed_&&!down_&&d;
        observed_=true;down_=d;return fire;
    }
};
// Call after pickup, not before. A barrier or binary event flushes the current
// segment; only absolute values to same resolved target/context are replaced.
// Adapter must reject stale generation and context at dispatch.
struct Intent {Target target; uint64_t context=0; double value=0;};
template<size_t N=128> class Coalescer {
    static_assert(N>0);
    std::array<Intent,N> values_{};
    size_t size_=0;
public:
    template<class Emit> void flush(Emit&& emit){
        const auto n=size_;size_=0;
        for(size_t i=0;i<n;++i)emit(values_[i]);
    }
    template<class Emit> void add(Intent e,Emit&& emit){
        if(!valid(e.target)||!e.context||!std::isfinite(e.value)||e.value<0||e.value>1)return;
        // Context transition invalidates old pending writes; never replay them.
        if(size_&&values_[0].context!=e.context)discard();
        if(binary(e.target.param)){flush(emit);emit(e);return;}
        for(size_t i=0;i<size_;++i)if(values_[i].target==e.target){
            values_[i]=e;return;
        }
        if(size_==N)flush(emit);
        values_[size_++]=e;
    }
    void discard()noexcept{size_=0;}
};
} // namespace armix::midi
