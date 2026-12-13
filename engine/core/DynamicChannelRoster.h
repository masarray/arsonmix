// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>
#include <unordered_set>
#include <unordered_map>

// DYN0: control-thread session model, NOT a second renderer or a LIVE audio graph.
// One state type serves every future input, return, group, monitor and master.
// Audio graph publication must still use RealtimeRoutePublisher and native ACK.
namespace armix::mixer {

struct ChannelId final {
    std::uint64_t value=0;
    friend bool operator==(ChannelId,ChannelId)=default;
};
enum class ChannelRole : std::uint8_t { input, fxReturn, group, monitor, main };
enum class ProcessingFormat : std::uint8_t { mono, stereo };
struct ChannelSendRef final {
    ChannelId destination{};
    float gain=1.f;
    bool preFader=false;
    float pan=0.f; // send-only balance: PRE mono uses equal-power coefficients
    bool primaryOutput=false; // OUT selector edge, not a parallel SEND
    std::uint64_t edgeId=0; // stable native identity; CONTROL-only assignment
    bool enabled=true; // independent SEND ON/OFF retains gain/tap/EdgeId
};
struct ChannelStripDefinition final {
    ChannelId id{};
    ChannelRole role=ChannelRole::input;
    ProcessingFormat format=ProcessingFormat::mono;
    std::string name;
    float faderLinear=1.f, pan=0.f;
    bool mute=false, solo=false;
    // Catalog identifiers ONLY. No vendor processor object is copied or built.
    // The existing audio control thread owns independent VST instance creation.
    std::vector<std::string> insertCatalogIds;
    std::vector<ChannelSendRef> sends;
    // Digital INPUT gain is independent of the channel fader and physical preamp.
    // Append to retain positional aggregate compatibility with older fixtures.
    float inputGainLinear=1.f;
    float wireSumGainLinear=1.f; // incoming WIRE sum only, independent of GAIN and fader
    bool polarityInverted=false; // pre-insert input lane, after its source and WIRE sum
    bool auxOutputLimiter=false; // GROUP direct EXT send only; opt-in
};

struct ChannelRosterBudget final {
    std::size_t definitionBytes=32U*1024U*1024U; // configurable memory admission, not a CH count
    std::size_t maximumInsertSlotsPerChannel=8; // same native rack capability on EVERY channel
    std::size_t maximumSendsPerChannel=32;       // DYN0 references only; live DAG validates separately
};

enum class ChannelEditFault : std::uint8_t {
    none, staleRevision, invalidAction, missingChannel, invalidPosition,
    invalidValue, budgetExceeded, linkedDestination, idExhausted,
    missingEdge, duplicateSend
};
struct ChannelEdit final {
    enum class Kind : std::uint8_t {
        add, duplicate, remove, move, rename, setFormat, setFader, setPan,
        setMute, setSolo, addInsertReference, addSendReference, setPrimaryOutput,
        removeInsertReference, moveInsertReference,
        // Control-document metadata (rack/slot bypass) changes revision
        // without changing a fader, audio descriptor or live PCM topology.
        touchDocumentRevision,
        setInputGain, setSendEnabled, setSendTap, setWireSumGain, setSendGain, setPolarity
    } kind=Kind::add;
    ChannelId id{};       // existing channel (except add)
    ChannelId target{};   // send destination
    std::size_t position=0;
    std::size_t insertPosition=0; // final destination position after removal
    ChannelRole role=ChannelRole::input;
    ProcessingFormat format=ProcessingFormat::mono;
    float value=0.f;
    bool enabled=false;      // mute/solo value (or future enable operation)
    bool preFader=false;     // send tap at construction, no hidden POST default
    bool primaryOutput=false; // exclusive OUT edge, independent of parallel SEND
    bool connectMainOnCreate=false; // WIRE-first native creation; legacy imports unchanged
    float sendPan=0.f;      // independent send PAN, never channel fader PAN
    std::uint64_t sendEdgeId=0; // exact existing parallel EdgeId
    std::string text;
};
struct ChannelEditResult final {
    ChannelEditFault fault=ChannelEditFault::none;
    std::size_t actionIndex=0;
    std::uint64_t revision=0;
    std::vector<ChannelId> createdIds;
    std::vector<std::uint64_t> createdEdgeIds;
    bool ok() const noexcept {return fault==ChannelEditFault::none;}
};

// CONTROL transaction phase for a bounded, deferred local retirement.
enum class RetirementCommitMode : std::uint8_t { synchronous, begin, resume };

struct WireChange final {
    enum class Kind : std::uint8_t {connect,remove,retarget,routeOnly,setTap};
    Kind kind=Kind::connect;
    ChannelId from{},to{};
    std::uint64_t edgeId=0;
    float gain=1.f;
    bool preFader=false; // CONNECT/SET_TAP: post-FX / pre-channel-fader; default POST
};

class DynamicChannelRoster final {
public:
    explicit DynamicChannelRoster(ChannelRosterBudget budget={}) : budget_(budget) {}
    std::uint64_t revision() const noexcept {return revision_;}
    // Separate persistence hint: live controls must NOT invalidate graph/ACK identity.
    std::uint64_t liveStateRevision() const noexcept {return liveStateRevision_;}
    // The accepted graph request owns source patches; autosave needs a
    // persistence hint without invalidating PCM topology identity.
    void rememberLiveSourceChange() noexcept {++liveStateRevision_;}
    std::size_t size() const noexcept {return channels_.size();}
    const std::vector<ChannelStripDefinition>& channels() const noexcept {return channels_;}
    const ChannelStripDefinition* find(ChannelId id) const noexcept {
        const auto it=index_.find(id.value);
        return it==index_.end()?nullptr:&channels_[it->second];
    }

    // CONTROL THREAD ONLY. A realtime parameter target must survive the
    // next structural BUS/SHOW recompile without incrementing graph topology
    // revision. Caller updates the native atomic DSP target FIRST and calls
    // this only after its epoch/revision-validated acceptance.
    bool rememberLiveMix(ChannelId id,float gain,float pan) noexcept {
        if(!id.value || !std::isfinite(gain) || gain<0.f || gain>4.f ||
           !std::isfinite(pan) || pan< -1.f || pan>1.f)return false;
        const auto it=index_.find(id.value);
        if(it==index_.end())return false;
        auto& row=channels_[it->second];
        if(row.faderLinear!=gain||row.pan!=pan)++liveStateRevision_;
        row.faderLinear=gain;row.pan=pan;
        return true;
    }
    // No graph revision change for realtime input trim; native PCM must ACK first.
    bool rememberLiveInputGain(ChannelId id,float gain) noexcept {
        if(!id.value || !std::isfinite(gain) || gain<0.f || gain>16.f)return false;
        const auto it=index_.find(id.value);
        if(it==index_.end() || channels_[it->second].role!=ChannelRole::input)return false;
        if(channels_[it->second].inputGainLinear!=gain)++liveStateRevision_;
        channels_[it->second].inputGainLinear=gain;
        return true;
    }
    bool rememberLivePolarity(ChannelId id,bool inverted) noexcept {
        const auto it=index_.find(id.value);
        if(it==index_.end()||channels_[it->second].role!=ChannelRole::input)return false;
        auto& row=channels_[it->second];
        if(row.polarityInverted!=inverted)++liveStateRevision_;
        row.polarityInverted=inverted;
        return true;
    }
    bool rememberLiveAuxOutputLimiter(ChannelId id,bool enabled) noexcept {
        const auto it=index_.find(id.value);
        if(it==index_.end()||channels_[it->second].role!=ChannelRole::group)return false;
        auto& row=channels_[it->second];
        if(row.auxOutputLimiter!=enabled)++liveStateRevision_;
        row.auxOutputLimiter=enabled;
        return true;
    }
    bool rememberLiveWireSumGain(ChannelId id,float gain) noexcept {
        if(!id.value || !std::isfinite(gain) || gain<0.f || gain>2.f)return false;
        const auto it=index_.find(id.value);
        if(it==index_.end() || (channels_[it->second].role!=ChannelRole::input && channels_[it->second].role!=ChannelRole::group && channels_[it->second].role!=ChannelRole::fxReturn))return false;
        if(channels_[it->second].wireSumGainLinear!=gain)++liveStateRevision_;
        channels_[it->second].wireSumGainLinear=gain;
        return true;
    }
    bool rememberLiveSendEnabled(ChannelId id,std::uint64_t edgeId,bool enabled) noexcept {
        const auto it=index_.find(id.value);
        if(!id.value||!edgeId||it==index_.end())return false;
        for(auto& edge:channels_[it->second].sends)
            if(edge.edgeId==edgeId&&!edge.primaryOutput){
                if(edge.enabled!=enabled)++liveStateRevision_;
                edge.enabled=enabled;return true;
            }
        return false;
    }
    bool rememberLiveMuteSolo(ChannelId id,bool mute,bool solo) noexcept {
        const auto it=index_.find(id.value);
        if(!id.value||it==index_.end())return false;
        auto& row=channels_[it->second];
        if(row.mute!=mute||row.solo!=solo)++liveStateRevision_;
        row.mute=mute;row.solo=solo;
        return true;
    }
    bool rememberLiveParallelSend(ChannelId id,ChannelId destination,
                                  bool preFader,float gain) noexcept {
        if(!id.value || !destination.value || !std::isfinite(gain) ||
           gain<0.f || gain>4.f)return false;
        const auto it=index_.find(id.value);
        if(it==index_.end())return false;
        for(auto& link:channels_[it->second].sends)
            if(link.destination==destination &&
               link.preFader==preFader && !link.primaryOutput) {
                if(link.gain!=gain)++liveStateRevision_;
                link.gain=gain;return true;
            }
        return false;
    }

    // A single structural transaction. All mutation and allocations occur on
    // control thread. Validation failures never change the accepted draft.
    // This does NOT publish audio; the existing muted native APPLY owns LIVE.
    ChannelEditResult edit(std::uint64_t expectedRevision,
                           std::span<const ChannelEdit> operations) {
        ChannelEditResult result;
        result.revision=revision_;
        if(expectedRevision!=revision_) {result.fault=ChannelEditFault::staleRevision;return result;}
        if(operations.empty() || revision_==std::numeric_limits<std::uint64_t>::max()) {
            result.fault=ChannelEditFault::invalidAction;return result;
        }
        auto candidate=channels_; // one copy per BATCH, never in audio callback
        auto next=nextId_;
        std::vector<ChannelId> defaultMainOnCreate;
        const auto seek=[&candidate](ChannelId id){
            return std::find_if(candidate.begin(),candidate.end(),
                [id](const auto& c){return c.id==id;});
        };
        for(std::size_t i=0;i<operations.size();++i) {
            const auto& op=operations[i];
            result.actionIndex=i;
            if(op.kind==ChannelEdit::Kind::add || op.kind==ChannelEdit::Kind::duplicate) {
                if(next==0 || next==std::numeric_limits<std::uint64_t>::max()) {
                    result.fault=ChannelEditFault::idExhausted;break;
                }
                if(op.position>candidate.size()) {
                    result.fault=ChannelEditFault::invalidPosition;break;
                }
                ChannelStripDefinition row;
                if(op.kind==ChannelEdit::Kind::duplicate) {
                    const auto from=seek(op.id);
                    if(from==candidate.end()) {result.fault=ChannelEditFault::missingChannel;break;}
                    row=*from; // copy settings/IDs only, never share a VST processor
                    row.sends.clear(); // never duplicate live sends / feedback topology implicitly
                } else {
                    if(!validRole(op.role)) {result.fault=ChannelEditFault::invalidValue;break;}
                    if(!validFormat(op.format)) {result.fault=ChannelEditFault::invalidValue;break;}
                    row.role=op.role;
                    row.format=op.format;
                }
                row.id={next++};
                if(!op.text.empty())row.name=op.text;
                else if(row.name.empty())row.name="Channel "+std::to_string(row.id.value);
                if(!validName(row.name)) {result.fault=ChannelEditFault::invalidValue;break;}
                candidate.insert(candidate.begin()+static_cast<std::ptrdiff_t>(op.position),std::move(row));
                result.createdIds.push_back(candidate[op.position].id);
                if(op.connectMainOnCreate &&
                   candidate[op.position].role!=ChannelRole::main &&
                   candidate[op.position].role!=ChannelRole::monitor)
                    defaultMainOnCreate.push_back(candidate[op.position].id);
            } else {
                auto it=seek(op.id);
                if(op.id.value==0 || it==candidate.end()) {
                    result.fault=ChannelEditFault::missingChannel;break;
                }
                switch(op.kind) {
                case ChannelEdit::Kind::remove: {
                    const auto referenced=std::any_of(candidate.begin(),candidate.end(),[&](const auto& c){
                        return c.id!=op.id && std::any_of(c.sends.begin(),c.sends.end(),[&](const auto& s){
                            return s.destination==op.id;
                        });
                    });
                    if(referenced) {result.fault=ChannelEditFault::linkedDestination;break;}
                    candidate.erase(it);break;
                }
                case ChannelEdit::Kind::move: {
                    if(op.position>=candidate.size()) {result.fault=ChannelEditFault::invalidPosition;break;}
                    const auto old=static_cast<std::size_t>(it-candidate.begin());
                    // Move a descriptor, NOT a plugin instance. IDs/edges stay stable.
                    if(old<op.position)
                        std::rotate(candidate.begin()+old,candidate.begin()+old+1,
                                    candidate.begin()+op.position+1);
                    else if(op.position<old)
                        std::rotate(candidate.begin()+op.position,candidate.begin()+old,
                                    candidate.begin()+old+1);
                    break;
                }
                case ChannelEdit::Kind::rename:
                    if(!validName(op.text))result.fault=ChannelEditFault::invalidValue;
                    else it->name=op.text;
                    break;
                case ChannelEdit::Kind::setFormat:
                    if(!validFormat(op.format))result.fault=ChannelEditFault::invalidValue;
                    else it->format=op.format;
                    break;
                case ChannelEdit::Kind::setInputGain:
                    if(it->role!=ChannelRole::input || !std::isfinite(op.value) ||
                       op.value<0.f || op.value>16.f)
                        result.fault=ChannelEditFault::invalidValue;
                    else it->inputGainLinear=op.value;
                    break;
                case ChannelEdit::Kind::setPolarity:
                    if(it->role!=ChannelRole::input)result.fault=ChannelEditFault::invalidValue;
                    else it->polarityInverted=op.enabled;
                    break;
                case ChannelEdit::Kind::setWireSumGain:
                    if((it->role!=ChannelRole::input && it->role!=ChannelRole::group && it->role!=ChannelRole::fxReturn) || !std::isfinite(op.value) ||
                       op.value<0.f || op.value>2.f)
                        result.fault=ChannelEditFault::invalidValue;
                    else it->wireSumGainLinear=op.value;
                    break;
                case ChannelEdit::Kind::setFader:
                    if(!std::isfinite(op.value)||op.value<0.f||op.value>4.f)
                        result.fault=ChannelEditFault::invalidValue;
                    else it->faderLinear=op.value;
                    break;
                case ChannelEdit::Kind::setPan:
                    if(!std::isfinite(op.value)||op.value< -1.f||op.value>1.f)
                        result.fault=ChannelEditFault::invalidValue;
                    else it->pan=op.value;
                    break;
                case ChannelEdit::Kind::setMute:
                    it->mute=op.enabled;
                    break;
                case ChannelEdit::Kind::setSolo:
                    it->solo=op.enabled;
                    break;
                case ChannelEdit::Kind::setSendGain:
                case ChannelEdit::Kind::setSendEnabled:
                case ChannelEdit::Kind::setSendTap: {
                    const auto edge=std::find_if(it->sends.begin(),it->sends.end(),
                        [&](const auto& send){return send.edgeId==op.sendEdgeId;});
                    if(!op.sendEdgeId || edge==it->sends.end())
                        result.fault=ChannelEditFault::missingEdge;
                    else if(edge->primaryOutput)
                        result.fault=ChannelEditFault::invalidAction;
                    else if(op.kind==ChannelEdit::Kind::setSendEnabled)
                        edge->enabled=op.enabled;
                    else if(op.kind==ChannelEdit::Kind::setSendGain) {
                        if(!std::isfinite(op.value)||op.value<0.f||op.value>2.f)
                            result.fault=ChannelEditFault::invalidAction;
                        else edge->gain=op.value;
                    } else edge->preFader=op.preFader; // post-FX PRE, not PRE_FX
                    break;
                }
                case ChannelEdit::Kind::touchDocumentRevision:
                    // Exact stable ChannelId is validated above. Bump the
                    // document revision without fabricating a DSP parameter
                    // change to acknowledge a separate FX metadata edit.
                    break;
                case ChannelEdit::Kind::addInsertReference:
                    if(op.text.empty() || op.text.size()>256 ||
                       it->insertCatalogIds.size()>=budget_.maximumInsertSlotsPerChannel)
                        result.fault=ChannelEditFault::budgetExceeded;
                    else it->insertCatalogIds.push_back(op.text);
                    break;
                case ChannelEdit::Kind::removeInsertReference:
                case ChannelEdit::Kind::moveInsertReference: {
                    auto& slots=it->insertCatalogIds;
                    if(op.position>=slots.size()) {result.fault=ChannelEditFault::invalidPosition;break;}
                    if(op.kind==ChannelEdit::Kind::removeInsertReference) {
                        slots.erase(slots.begin()+op.position);break;
                    }
                    auto target=seek(op.target);
                    if(target==candidate.end() || target->role==ChannelRole::monitor ||
                       (target!=it && target->insertCatalogIds.size()>=budget_.maximumInsertSlotsPerChannel) ||
                       op.insertPosition>target->insertCatalogIds.size()-(target==it?1:0)) {
                        result.fault=ChannelEditFault::invalidPosition;break;
                    }
                    auto catalog=slots[op.position];slots.erase(slots.begin()+op.position);
                    target->insertCatalogIds.insert(target->insertCatalogIds.begin()+op.insertPosition,std::move(catalog));
                    break;
                }
                case ChannelEdit::Kind::addSendReference:
                    // OUT is a single unity, POST-fader serial route. Its
                    // pan/fader live on the source strip; only SEND may own
                    // an independent PRE/POST tap, level or pan. Reject a
                    // malformed primary edge before it can reach PCM/GUI ACK.
                    if(op.primaryOutput &&
                       (op.preFader || op.value!=1.f || op.sendPan!=0.f))
                        result.fault=ChannelEditFault::invalidValue;
                    else if(op.primaryOutput && std::any_of(it->sends.begin(),it->sends.end(),
                        [](const auto& s){return s.primaryOutput;}))
                        result.fault=ChannelEditFault::invalidValue;
                    else if(op.target.value==0 || op.target==op.id || seek(op.target)==candidate.end())
                        result.fault=ChannelEditFault::invalidValue;
                    else if(it->sends.size()>=budget_.maximumSendsPerChannel)
                        result.fault=ChannelEditFault::budgetExceeded;
                    else if(!std::isfinite(op.value)||op.value<0.f||op.value>4.f||
                            !std::isfinite(op.sendPan)||op.sendPan< -1.f||op.sendPan>1.f)
                        result.fault=ChannelEditFault::invalidValue;
                    else it->sends.push_back({op.target,op.value,op.preFader,op.sendPan,op.primaryOutput});
                    break;
                case ChannelEdit::Kind::setPrimaryOutput: {
                    if(it->role==ChannelRole::main || it->role==ChannelRole::monitor ||
                       op.target==op.id || (op.target.value && seek(op.target)==candidate.end())) {
                        result.fault=ChannelEditFault::invalidValue;break;
                    }
                    auto& edges=it->sends;
                    const auto primary=std::find_if(edges.begin(),edges.end(),
                        [](const auto& edge){return edge.primaryOutput;});
                    if(!op.target.value) {
                        if(primary!=edges.end())edges.erase(primary);
                    } else if(primary!=edges.end()) {
                        // Retarget the EXACT original physical cable; preserve
                        // stable edgeId instead of removing/recreating it.
                        primary->destination=op.target;
                        primary->gain=1.f;
                        primary->preFader=false;
                        primary->pan=0.f;
                    } else {
                        if(edges.size()>=budget_.maximumSendsPerChannel) {
                            result.fault=ChannelEditFault::budgetExceeded;break;
                        }
                        edges.push_back({op.target,1.f,false,0.f,true});
                    }
                    break;
                }
                default:result.fault=ChannelEditFault::invalidAction;break;
                }
                if(result.fault!=ChannelEditFault::none)break;
            }
            // Cheap cardinality preflight per action; full variable-size accounting
            // runs ONCE per batch, not O(N^2) for 1000-channel sessions.
            if(candidate.size()>budget_.definitionBytes/sizeof(ChannelStripDefinition)) {
                result.fault=ChannelEditFault::budgetExceeded;break;
            }
        }
        // WIRE-first channel creation must connect MAIN exactly ONCE in the
        // SAME batch/revision, even when MAIN was created later in this batch.
        // Existing restored/disconnected channels are never auto-rewired.
        if(result.ok() && !defaultMainOnCreate.empty()) {
            const auto main=std::find_if(candidate.begin(),candidate.end(),
                [](const auto& row){return row.role==ChannelRole::main;});
            if(main==candidate.end() ||
               std::count_if(candidate.begin(),candidate.end(),
                   [](const auto& row){return row.role==ChannelRole::main;})!=1) {
                result.fault=ChannelEditFault::invalidValue;
            } else {
                const auto mainId=main->id;
                for(const auto id:defaultMainOnCreate){
                    auto row=seek(id);
                    if(row==candidate.end() ||
                       row->sends.size()>=budget_.maximumSendsPerChannel){
                        result.fault=ChannelEditFault::budgetExceeded;break;
                    }
                    const bool exists=std::any_of(row->sends.begin(),row->sends.end(),
                        [&](const auto& send){return send.destination==mainId;});
                    if(!exists)row->sends.push_back({mainId,1.f,false,0.f,true,0});
                }
            }
        }
        if(result.ok() && !withinBudget(candidate))result.fault=ChannelEditFault::budgetExceeded;
        if(!result.ok()) {result.createdIds.clear();return result;}
        // Structural edits are infrequent and prepared entirely on CONTROL.
        // Rebuild before acceptance: rejected/failed edits cannot leave the
        // active stable-ID map pointing into an old reordered vector.
        std::uint64_t stagedNextEdge=nextEdgeId_;
        if(!assignMissingEdgeIds(candidate,stagedNextEdge)) {
            result.fault=ChannelEditFault::idExhausted;
            result.createdIds.clear();return result;
        }
        auto stagedIndex=buildIndex(candidate);
        channels_.swap(candidate);
        nextEdgeId_=stagedNextEdge;
        index_.swap(stagedIndex);
        nextId_=next;
        result.revision=++revision_;
        return result;
    }


    // This is the only WIRE topology editor. Uses the SAME ChannelSendRef
    // inventory as the native PCM compiler and existing source/FX ownership.
    // The accepted session later compiles the whole DAG and publishes once.
    ChannelEditResult wireTransaction(
        std::uint64_t expectedRevision,std::span<const WireChange> changes) {
        ChannelEditResult result;result.revision=revision_;
        if(expectedRevision!=revision_){result.fault=ChannelEditFault::staleRevision;return result;}
        if(changes.empty() || revision_==std::numeric_limits<std::uint64_t>::max()){
            result.fault=ChannelEditFault::invalidAction;return result;
        }
        auto candidate=channels_; // one CONTROL-thread batch copy
        const auto main=std::find_if(candidate.begin(),candidate.end(),
            [](const auto& ch){return ch.role==ChannelRole::main;});
        if(main==candidate.end()){result.fault=ChannelEditFault::invalidAction;return result;}
        std::uint64_t stagedNextEdge=nextEdgeId_;
        if(!assignMissingEdgeIds(candidate,stagedNextEdge)){
            result.fault=ChannelEditFault::idExhausted;return result;
        }
        for(std::size_t i=0;i<changes.size();++i) {
            result.actionIndex=i;
            const auto& op=changes[i];
            auto source=std::find_if(candidate.begin(),candidate.end(),
                [&](const auto& row){return row.id==op.from;});
            if(!op.from.value || source==candidate.end() ||
               source->role==ChannelRole::main || source->role==ChannelRole::monitor){
                result.fault=ChannelEditFault::missingChannel;break;
            }
            auto& sends=source->sends;
            if(op.kind==WireChange::Kind::remove ||
               op.kind==WireChange::Kind::retarget ||
               op.kind==WireChange::Kind::setTap) {
                const auto edge=std::find_if(sends.begin(),sends.end(),
                    [&](const auto& s){return s.edgeId==op.edgeId;});
                if(!op.edgeId || edge==sends.end()) {
                    result.fault=ChannelEditFault::missingEdge;break;
                }
                if(op.kind==WireChange::Kind::remove){sends.erase(edge);continue;}
                if(op.kind==WireChange::Kind::setTap) {
                    // One exact parallel EdgeId. Never alter PRIMARY_OUT,
                    // other sends, their levels, destination or PAN.
                    if(edge->primaryOutput || edge->preFader==op.preFader) {
                        result.fault=ChannelEditFault::invalidValue;break;
                    }
                    edge->preFader=op.preFader;
                    continue;
                }
                if(!op.to.value || op.to==op.from || edge->destination==op.to){
                    result.fault=ChannelEditFault::invalidValue;break;
                }
                edge->destination=op.to; // retain exact edgeId, gain and tap
                continue;
            }
            if(op.kind!=WireChange::Kind::connect &&
               op.kind!=WireChange::Kind::routeOnly) {
                result.fault=ChannelEditFault::invalidAction;break;
            }
            if(!op.to.value || op.to==op.from || !std::isfinite(op.gain) ||
               op.gain<0.f || op.gain>4.f ||
               (op.kind==WireChange::Kind::routeOnly && (op.gain!=1.f||op.preFader))){
                result.fault=ChannelEditFault::invalidValue;break;
            }
            const auto existing=std::find_if(sends.begin(),sends.end(),
                [&](const auto& s){return s.destination==op.to;});
            if(existing!=sends.end() && op.kind==WireChange::Kind::connect){
                result.fault=ChannelEditFault::duplicateSend;break;
            }
            if(op.kind==WireChange::Kind::routeOnly){
                // ROUTE_ONLY is an exclusive primary OUT choice, including
                // MAIN. Replace the previous primary destination (MAIN or
                // GROUP), but preserve other deliberate parallel SENDs.
                sends.erase(std::remove_if(sends.begin(),sends.end(),
                    [&](const auto& s){return s.primaryOutput &&
                                                   s.destination!=op.to;}),
                    sends.end());
                const auto target=std::find_if(sends.begin(),sends.end(),
                    [&](const auto& s){return s.destination==op.to;});
                if(target!=sends.end()){
                    // Promote the EXACT existing EdgeId to primary instead
                    // of doubling a parallel SEND in the accepted PCM.
                    target->primaryOutput=true;
                    target->gain=1.f;target->preFader=false;target->pan=0.f;
                    continue;
                }
            }
            if(sends.size()>=budget_.maximumSendsPerChannel){
                result.fault=ChannelEditFault::budgetExceeded;break;
            }
            // CONNECT is a deliberate parallel send (POST by default).
            // Only ROUTE_ONLY establishes primary OUT; its tap is fixed POST.
            const bool primary=op.kind==WireChange::Kind::routeOnly;
            sends.push_back({op.to,op.gain,op.preFader,0.f,primary,0});
        }
        if(result.ok()){
            // Legacy PRE and primary edges share the same accepted graph.
            // The PCM compiler also validates complete reachability/cycles.
            std::unordered_map<std::uint64_t,std::size_t> indexes;
            for(std::size_t i=0;i<candidate.size();++i)
                if(!indexes.emplace(candidate[i].id.value,i).second)
                    {result.fault=ChannelEditFault::invalidValue;break;}
            for(const auto& row:candidate)if(result.ok()){
                std::unordered_set<std::uint64_t> destinations;
                for(const auto& edge:row.sends){
                    if(!indexes.count(edge.destination.value) ||
                       row.id==edge.destination ||
                       row.role==ChannelRole::main || row.role==ChannelRole::monitor){
                        result.fault=ChannelEditFault::invalidValue;break;
                    }
                    if(!destinations.insert(edge.destination.value).second){
                        result.fault=ChannelEditFault::duplicateSend;break;
                    }
                }
            }
            if(result.ok() && !withinBudget(candidate))
                result.fault=ChannelEditFault::budgetExceeded;
        }
        if(!result.ok())return result;
        if(!assignMissingEdgeIds(candidate,stagedNextEdge)){
            result.fault=ChannelEditFault::idExhausted;return result;
        }
        for(const auto& row:candidate)
            for(const auto& edge:row.sends)
                if(edge.edgeId>=nextEdgeId_)
                    result.createdEdgeIds.push_back(edge.edgeId);
        auto stagedIndex=buildIndex(candidate);
        channels_.swap(candidate);
        index_.swap(stagedIndex);
        nextEdgeId_=stagedNextEdge;
        result.revision=++revision_;
        return result;
    }

    // Studio Console Add Bus / Add FX Channel: allocate a fresh independent
    // stereo ChannelId, OUT -> MAIN, without borrowing an input or requiring
    // a selection. CONTROL only; native graph publication is separate.
    ChannelEditResult createStandaloneBus(std::uint64_t expectedRevision,
                                         std::string name,ChannelRole role,bool connectMain=true) {
        ChannelEditResult result;result.revision=revision_;
        if(expectedRevision!=revision_) {
            result.fault=ChannelEditFault::staleRevision;return result;
        }
        if((role!=ChannelRole::group && role!=ChannelRole::fxReturn) ||
           !validName(name) ||
           revision_==std::numeric_limits<std::uint64_t>::max()) {
            result.fault=ChannelEditFault::invalidAction;return result;
        }
        if(nextId_==0 || nextId_==std::numeric_limits<std::uint64_t>::max()) {
            result.fault=ChannelEditFault::idExhausted;return result;
        }
        auto candidate=channels_;
        const auto mainIt=std::find_if(candidate.begin(),candidate.end(),
            [](const auto& row){return row.role==ChannelRole::main;});
        if(mainIt==candidate.end() ||
           std::count_if(candidate.begin(),candidate.end(),
             [](const auto& row){return row.role==ChannelRole::main;})!=1) {
            result.fault=ChannelEditFault::invalidAction;return result;
        }
        ChannelStripDefinition bus;
        bus.id={nextId_};bus.role=role;bus.format=ProcessingFormat::stereo;
        bus.name=std::move(name);
        if(connectMain)bus.sends.push_back({mainIt->id,1.f,false,0.f,true});
        const auto position=static_cast<std::size_t>(mainIt-candidate.begin());
        candidate.insert(candidate.begin()+static_cast<std::ptrdiff_t>(position),
                         std::move(bus));
        if(!withinBudget(candidate)) {
            result.fault=ChannelEditFault::budgetExceeded;return result;
        }
        // Structural edits are infrequent and prepared entirely on CONTROL.
        // Rebuild before acceptance: rejected/failed edits cannot leave the
        // active stable-ID map pointing into an old reordered vector.
        std::uint64_t stagedNextEdge=nextEdgeId_;
        if(!assignMissingEdgeIds(candidate,stagedNextEdge)) {
            result.fault=ChannelEditFault::idExhausted;
            result.createdIds.clear();return result;
        }
        auto stagedIndex=buildIndex(candidate);
        channels_.swap(candidate);
        nextEdgeId_=stagedNextEdge;
        index_.swap(stagedIndex);result.createdIds.push_back({nextId_++});
        result.revision=++revision_;return result;
    }

    // Build the receiving strip and its mandatory wet insert reference on
    // a private candidate. The caller still has to prepare a matching real
    // processor lease before publishing any PCM. Never expose an empty return.
    ChannelEditResult createReverbReturn(std::uint64_t expectedRevision,std::string name) {
        auto candidate=*this;
        auto created=candidate.createStandaloneBus(expectedRevision,std::move(name),ChannelRole::fxReturn,true);
        if(!created.ok())return created;
        ChannelEdit insert;
        insert.kind=ChannelEdit::Kind::addInsertReference;
        insert.id=created.createdIds.front();
        insert.text="armix.builtin.vocal-reverb-return.v1";
        auto edited=candidate.edit(candidate.revision(),std::span<const ChannelEdit>{&insert,1});
        if(!edited.ok()){edited.revision=revision_;return edited;}
        created.revision=edited.revision;
        *this=std::move(candidate);
        return created;
    }

    // Studio Console Remove Bus: reconnect incoming exclusive primary OUT to
    // MAIN, intentionally detach SENDs addressed to the removed Bus. This is
    // one guarded topology transaction; the caller must publish it or roll
    // back the entire candidate. Never silently delete an INPUT, MAIN or MON.
    ChannelEditResult removeBusAndRestoreSources(
        std::uint64_t expectedRevision,ChannelId id) {
        ChannelEditResult result;result.revision=revision_;
        if(expectedRevision!=revision_) {
            result.fault=ChannelEditFault::staleRevision;return result;
        }
        if(!id.value || revision_==std::numeric_limits<std::uint64_t>::max()) {
            result.fault=ChannelEditFault::invalidAction;return result;
        }
        auto candidate=channels_;
        const auto target=std::find_if(candidate.begin(),candidate.end(),
            [id](const auto& row){return row.id==id;});
        if(target==candidate.end()) {
            result.fault=ChannelEditFault::missingChannel;return result;
        }
        if(target->role!=ChannelRole::group && target->role!=ChannelRole::fxReturn) {
            result.fault=ChannelEditFault::invalidValue;return result;
        }
        const auto main=std::find_if(candidate.begin(),candidate.end(),
            [](const auto& row){return row.role==ChannelRole::main;});
        if(main==candidate.end() ||
           std::count_if(candidate.begin(),candidate.end(),
              [](const auto& row){return row.role==ChannelRole::main;})!=1) {
            result.fault=ChannelEditFault::invalidAction;return result;
        }
        const ChannelId mainId=main->id;
        for(auto& row:candidate) {
            if(row.id==id)continue;
            auto& sends=row.sends;
            for(auto& link:sends)
                if(link.destination==id && link.primaryOutput)
                    link.destination=mainId;
            sends.erase(std::remove_if(sends.begin(),sends.end(),
                [id](const auto& link){
                    return link.destination==id && !link.primaryOutput;
                }),sends.end());
        }
        candidate.erase(std::find_if(candidate.begin(),candidate.end(),
            [id](const auto& row){return row.id==id;}));
        if(!withinBudget(candidate)) {
            result.fault=ChannelEditFault::budgetExceeded;return result;
        }
        // Structural edits are infrequent and prepared entirely on CONTROL.
        // Rebuild before acceptance: rejected/failed edits cannot leave the
        // active stable-ID map pointing into an old reordered vector.
        std::uint64_t stagedNextEdge=nextEdgeId_;
        if(!assignMissingEdgeIds(candidate,stagedNextEdge)) {
            result.fault=ChannelEditFault::idExhausted;
            result.createdIds.clear();return result;
        }
        auto stagedIndex=buildIndex(candidate);
        channels_.swap(candidate);
        nextEdgeId_=stagedNextEdge;
        index_.swap(stagedIndex);
        result.revision=++revision_;return result;
    }

    // Delete one INPUT in a single CONTROL-only roster edit. Remove every
    // incoming WIRE including primary OUTs rather than silently redirecting
    // other sources to MAIN. The removed channel's outgoing edges disappear
    // with its descriptor. Unrelated channel/edge IDs never change.
    ChannelEditResult removeInputAndDisconnect(
        std::uint64_t expectedRevision,ChannelId id) {
        ChannelEditResult result;result.revision=revision_;
        if(expectedRevision!=revision_){
            result.fault=ChannelEditFault::staleRevision;return result;
        }
        if(!id.value||revision_==std::numeric_limits<std::uint64_t>::max()){
            result.fault=ChannelEditFault::invalidAction;return result;
        }
        auto candidate=channels_;
        const auto target=std::find_if(candidate.begin(),candidate.end(),
            [id](const auto& row){return row.id==id;});
        if(target==candidate.end()){
            result.fault=ChannelEditFault::missingChannel;return result;
        }
        if(target->role!=ChannelRole::input){
            result.fault=ChannelEditFault::invalidValue;return result;
        }
        for(auto& row:candidate){
            if(row.id==id)continue;
            auto& sends=row.sends;
            sends.erase(std::remove_if(sends.begin(),sends.end(),
                [id](const auto& edge){return edge.destination==id;}),
                sends.end());
        }
        candidate.erase(std::find_if(candidate.begin(),candidate.end(),
            [id](const auto& row){return row.id==id;}));
        if(!withinBudget(candidate)){
            result.fault=ChannelEditFault::budgetExceeded;return result;
        }
        std::uint64_t stagedNextEdge=nextEdgeId_;
        if(!assignMissingEdgeIds(candidate,stagedNextEdge)){
            result.fault=ChannelEditFault::idExhausted;return result;
        }
        auto stagedIndex=buildIndex(candidate);
        channels_.swap(candidate);
        nextEdgeId_=stagedNextEdge;
        index_.swap(stagedIndex);
        result.revision=++revision_;return result;
    }

    // One Studio Console transaction: new independent BUS + multi-source
    // primary output reroute, or FX return + parallel sends. CONTROL THREAD.
    // Caller must compile one native graph and publish with device epoch/ACK.
    ChannelEditResult createBusForSelected(
        std::uint64_t expectedRevision,std::span<const ChannelId> selected,
        std::string name,ChannelRole role,float parallelGain=.25f) {
        ChannelEditResult result;result.revision=revision_;
        if(expectedRevision!=revision_) {
            result.fault=ChannelEditFault::staleRevision;return result;
        }
        if((role!=ChannelRole::group && role!=ChannelRole::fxReturn) ||
           selected.empty() || !validName(name) ||
           !std::isfinite(parallelGain)||parallelGain<0.f||parallelGain>4.f ||
           revision_==std::numeric_limits<std::uint64_t>::max()) {
            result.fault=ChannelEditFault::invalidAction;return result;
        }
        if(nextId_==0 || nextId_==std::numeric_limits<std::uint64_t>::max()) {
            result.fault=ChannelEditFault::idExhausted;return result;
        }
        auto candidate=channels_;
        // One O(N) stable-ID lookup; a 1000-channel group assignment must
        // not scan all descriptors for each source selected in the Console.
        std::unordered_map<std::uint64_t,std::size_t> indexById;
        indexById.reserve(candidate.size());
        for(std::size_t i=0;i<candidate.size();++i)
            indexById.emplace(candidate[i].id.value,i);
        auto mainIt=std::find_if(candidate.begin(),candidate.end(),
            [](const auto& row){return row.role==ChannelRole::main;});
        if(mainIt==candidate.end() || std::count_if(candidate.begin(),candidate.end(),
            [](const auto& row){return row.role==ChannelRole::main;})!=1) {
            result.fault=ChannelEditFault::invalidAction;return result;
        }
        const auto mainId=mainIt->id;
        const ChannelId busId{nextId_};
        std::unordered_set<std::uint64_t> seen;
        seen.reserve(selected.size());
        for(std::size_t i=0;i<selected.size();++i) {
            const auto id=selected[i];
            result.actionIndex=i;
            if(id.value==0 || !seen.insert(id.value).second) {
                result.fault=ChannelEditFault::invalidAction;return result;
            }
            const auto found=indexById.find(id.value);
            if(found==indexById.end()) {
                result.fault=ChannelEditFault::missingChannel;return result;
            }
            auto it=candidate.begin()+static_cast<std::ptrdiff_t>(found->second);
            if(it->role==ChannelRole::main || it->role==ChannelRole::monitor) {
                result.fault=ChannelEditFault::invalidValue;return result;
            }
            if(role==ChannelRole::group) {
                it->sends.erase(std::remove_if(it->sends.begin(),it->sends.end(),
                    [](const auto& edge){return edge.primaryOutput;}),
                    it->sends.end());
            }
            if(it->sends.size()>=budget_.maximumSendsPerChannel) {
                result.fault=ChannelEditFault::budgetExceeded;return result;
            }
            it->sends.push_back({busId,role==ChannelRole::group?1.f:parallelGain,
                                 false,0.f,role==ChannelRole::group});
        }
        ChannelStripDefinition bus;
        bus.id=busId;bus.role=role;bus.format=ProcessingFormat::stereo;
        bus.name=std::move(name);
        bus.sends.push_back({mainId,1.f,false,0.f,true});
        const auto position=static_cast<std::size_t>(mainIt-candidate.begin());
        candidate.insert(candidate.begin()+static_cast<std::ptrdiff_t>(position),
                         std::move(bus));
        if(!withinBudget(candidate)) {
            result.fault=ChannelEditFault::budgetExceeded;return result;
        }
        // Structural edits are infrequent and prepared entirely on CONTROL.
        // Rebuild before acceptance: rejected/failed edits cannot leave the
        // active stable-ID map pointing into an old reordered vector.
        std::uint64_t stagedNextEdge=nextEdgeId_;
        if(!assignMissingEdgeIds(candidate,stagedNextEdge)) {
            result.fault=ChannelEditFault::idExhausted;
            result.createdIds.clear();return result;
        }
        auto stagedIndex=buildIndex(candidate);
        channels_.swap(candidate);
        nextEdgeId_=stagedNextEdge;
        index_.swap(stagedIndex);
        ++nextId_;result.revision=++revision_;
        result.createdIds.push_back(busId);
        return result;
    }

    // Restore stable native ChannelIds and EdgeIds without replaying CREATE,
    // which would invent new identities, reorder wires and break external FX.
    // CONTROL ONLY; no audio is ever published by this operation.
    bool restoreExact(std::uint64_t restoredRevision,
                      std::span<const ChannelStripDefinition> entries) {
        if(restoredRevision==0 || entries.empty())return false;
        // A single CONTROL-only candidate avoids the second full roster
        // copy and the GCC 15 false-positive temporary deallocation under
        // -O2 -Werror. Rejected restores never mutate the accepted roster.
        auto candidate=std::vector<ChannelStripDefinition>(entries.begin(),entries.end());
        if(!withinBudget(candidate))return false;
        std::unordered_set<std::uint64_t> ids,edges;
        std::uint64_t maxId=0,maxEdge=0;
        int mains=0,monitors=0;
        for(const auto& ch:entries) {
            if(!ch.id.value || ch.id.value==std::numeric_limits<std::uint64_t>::max() ||
               !ids.insert(ch.id.value).second ||
               !std::isfinite(ch.faderLinear) || ch.faderLinear<0.f ||
               ch.faderLinear>4.f || !std::isfinite(ch.inputGainLinear) ||
               ch.inputGainLinear<0.f || ch.inputGainLinear>16.f ||
               (ch.role!=ChannelRole::input && (ch.inputGainLinear!=1.f||ch.polarityInverted)) ||
               !std::isfinite(ch.wireSumGainLinear) || ch.wireSumGainLinear<0.f || ch.wireSumGainLinear>2.f ||
               ((ch.role!=ChannelRole::input && ch.role!=ChannelRole::group && ch.role!=ChannelRole::fxReturn) && ch.wireSumGainLinear!=1.f) ||
               !std::isfinite(ch.pan) ||
               ch.pan< -1.f || ch.pan>1.f)return false;
            maxId=std::max(maxId,ch.id.value);
            mains+=ch.role==ChannelRole::main;
            monitors+=ch.role==ChannelRole::monitor;
            int primary=0;
            for(const auto& send:ch.sends) {
                if(!send.edgeId ||
                   send.edgeId==std::numeric_limits<std::uint64_t>::max() ||
                   !send.destination.value || send.destination==ch.id ||
                   !edges.insert(send.edgeId).second ||
                   !std::isfinite(send.gain)||send.gain<0.f||send.gain>4.f ||
                   !std::isfinite(send.pan)||send.pan< -1.f||send.pan>1.f)
                    return false;
                if(send.primaryOutput&&!send.enabled)return false;
                primary+=send.primaryOutput;
                maxEdge=std::max(maxEdge,send.edgeId);
            }
            if(primary>1 || (ch.role==ChannelRole::main && !ch.sends.empty()) ||
               (ch.role==ChannelRole::monitor && !ch.sends.empty()))return false;
        }
        if(mains!=1||monitors>1)return false;
        for(const auto& ch:entries)
            for(const auto& send:ch.sends)
                if(ids.count(send.destination.value)==0)return false;
        auto index=buildIndex(candidate);
        if(index.size()!=candidate.size())return false;
        channels_.swap(candidate);
        index_.swap(index);
        revision_=restoredRevision;
        nextId_=maxId+1;
        nextEdgeId_=maxEdge+1;
        return true;
    }

private:
    static bool assignMissingEdgeIds(
        std::vector<ChannelStripDefinition>& rows,std::uint64_t& next) {
        std::unordered_set<std::uint64_t> used;
        for(const auto& row:rows)
            for(const auto& edge:row.sends)
                if(edge.edgeId && !used.insert(edge.edgeId).second)return false;
        for(auto& row:rows)
            for(auto& edge:row.sends)if(!edge.edgeId){
                while(used.count(next)) {
                    if(next==std::numeric_limits<std::uint64_t>::max())return false;
                    ++next;
                }
                if(!next || next==std::numeric_limits<std::uint64_t>::max())return false;
                edge.edgeId=next;
                used.insert(next++);
            }
        return true;
    }
    static std::unordered_map<std::uint64_t,std::size_t> buildIndex(
            const std::vector<ChannelStripDefinition>& rows) {
        std::unordered_map<std::uint64_t,std::size_t> index;
        index.reserve(rows.size());
        for(std::size_t i=0;i<rows.size();++i)
            index.emplace(rows[i].id.value,i);
        return index;
    }
    static bool validFormat(ProcessingFormat f) noexcept {
        return f==ProcessingFormat::mono || f==ProcessingFormat::stereo;
    }
    static bool validRole(ChannelRole r) noexcept {
        return r==ChannelRole::input || r==ChannelRole::fxReturn ||
            r==ChannelRole::group || r==ChannelRole::monitor || r==ChannelRole::main;
    }
    static bool validName(const std::string& s) noexcept {
        return !s.empty() && s.size()<=96 &&
            std::none_of(s.begin(),s.end(),[](unsigned char c){return c<32;});
    }
    bool withinBudget(const std::vector<ChannelStripDefinition>& rows) const noexcept {
        std::size_t remaining=budget_.definitionBytes;
        for(const auto& row:rows) {
            const auto debit=[&remaining](std::size_t bytes){
                if(bytes>remaining)return false;
                remaining-=bytes;return true;
            };
            if(!validRole(row.role)||!validFormat(row.format)||!validName(row.name)||
               row.insertCatalogIds.size()>budget_.maximumInsertSlotsPerChannel||
               row.sends.size()>budget_.maximumSendsPerChannel||
               !debit(sizeof(ChannelStripDefinition))||!debit(row.name.size())||
               !debit(row.insertCatalogIds.size()*sizeof(std::string))||
               !debit(row.sends.size()*sizeof(ChannelSendRef)))return false;
            for(const auto& name:row.insertCatalogIds)
                if(name.empty()||name.size()>256||!debit(name.size()))return false;
        }
        return true;
    }
    ChannelRosterBudget budget_;
    std::vector<ChannelStripDefinition> channels_;
    std::unordered_map<std::uint64_t,std::size_t> index_; // CONTROL ONLY
    std::uint64_t revision_=0, nextId_=1, nextEdgeId_=1;
    std::uint64_t liveStateRevision_=0; // CONTROL only, not serialized
};

// CONTROL only. Build the first monitor mix from the last stage of each
// primary MAIN branch. Do not double-route children of a GROUP, overwrite
// authored monitor sends, or change any existing ChannelId or EdgeId.
inline std::vector<WireChange> planHeadphoneStarter(
        const DynamicChannelRoster& roster,ChannelId main,ChannelId monitor) {
    const auto* m=roster.find(main);
    const auto* h=roster.find(monitor);
    if(!m||m->role!=ChannelRole::main||!h||h->role!=ChannelRole::monitor)return {};
    std::vector<WireChange> changes;
    for(const auto& row:roster.channels()) {
        if(row.role==ChannelRole::main||row.role==ChannelRole::monitor)continue;
        if(std::any_of(row.sends.begin(),row.sends.end(),[&](const auto& send){
            return send.destination==monitor;
        }))return {};
        if(std::any_of(row.sends.begin(),row.sends.end(),[&](const auto& send){
            return send.destination==main&&send.primaryOutput&&send.enabled;
        })) {
            WireChange change{WireChange::Kind::connect,row.id,monitor};
            change.preFader=true;
            changes.push_back(change);
            if(changes.size()>256)return {};
        }
    }
    if(changes.empty())return {};
    const float gain=std::min(0.25f,1.f/static_cast<float>(changes.size()));
    for(auto& change:changes)change.gain=gain;
    return changes;
}
} // namespace armix::mixer
