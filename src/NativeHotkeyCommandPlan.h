// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeHotkeyRegistry.h"
#include "native_mixer/CanonicalMixerProjection.h"
#include <cstdint>
#include <charconv>
#include "../engine/core/NativeFxBypassTarget.h"

// MV-13: CONTROL-thread-only decision boundary for native hotkey commands.
// The JUCE ConsoleWindow owns one dispatcher and one authoritative snapshot;
// this pure planner never registers OS chords, mutates a graph or touches PCM.
namespace armix::hotkey {
class NativeHotkeyCommandPlan final {
public:
    enum class Kind { ignore, parameter, action, intent };
    struct Dispatch final {Kind kind=Kind::ignore; juce::var request;};

    // Shared registration/firing role and ChannelId check. All IDs remain
    // opaque uint64 decimal strings (never JS doubles or UI strip indices).
    static juce::var admittedChannel(const juce::var& graph,
                                     const juce::String& channelId) {
        if (!static_cast<bool>(graph.getProperty("capabilities",{})
                                   .getProperty("callbackOwnsChannelIds",false)))
            return {};
        return sessionChannel(graph,channelId);
    }
    static juce::var sessionChannel(const juce::var& graph,const juce::String& channelId) {
        const auto rows=graph.getProperty("channels",{});
        if (!rows.isArray())return {};
        for (const auto& row:*rows.getArray()) {
            const auto role=row.getProperty("role","").toString();
            if (row.getProperty("id",{}).isString() &&
                row.getProperty("id","").toString()==channelId &&
                (role=="INPUT"||role=="GROUP"||role=="FX_RETURN"))
                return row;
        }
        return {};
    }

    // Slot is a display hint; the channel + unique instance token is the
    // durable target. Reorder is not replacement. Ambiguous tokens fail closed.
    static int findFxSlot(const juce::var& row,const juce::String& insertId) {
        const auto inserts=row.getProperty("inserts",{});
        if(!inserts.isArray()||insertId.isEmpty())return -1;
        int found=-1;
        for(int i=0;i<inserts.getArray()->size();++i) {
            const auto token=inserts.getArray()->getReference(i).getProperty("id",{});
            if(token.isString()&&token.toString()==insertId) {
                if(found>=0)return -1;
                found=i;
            }
        }
        return found>=0&&found<8?found:-1;
    }

    // Fail closed before any registry persistence or native OS registration.
    // ParamID admission remains owned by the existing VST3 parameter service.
    static juce::String registrationError(const juce::var& supplied,
                                           const juce::var& accepted,bool verifiedLogicalEdit=false) {
        const auto graph=verifiedLogicalEdit?accepted.getProperty("logicalMixer",{}).getProperty("graph",{}):
            accepted.getProperty("graph",{});
        const auto id=supplied.getProperty("channelId","").toString();
        const auto row=verifiedLogicalEdit?sessionChannel(graph,id):admittedChannel(graph,id);
        if (!row.isObject())return "HOTKEY_CHANNEL_NOT_ADMITTED";
        const auto operation=supplied.getProperty("operation","").toString();
        const bool rack=operation=="SET_FX_RACK_BYPASS";
        const bool slot=operation=="SET_FX_SLOT_BYPASS";
        const bool param=operation.startsWith("SET_FX_PARAM_");
        // Configuration only: never admit logical rows to live hotkey dispatch.
        if(verifiedLogicalEdit&&(slot||param))return "HOTKEY_FX_INSTANCE_NOT_ADMITTED";
        if (rack && !row.getProperty("fxRackBypassed",{}).isBool())
            return "HOTKEY_FX_INSTANCE_NOT_ADMITTED";
        if (slot) {
            const auto index=supplied.getProperty("slot",{});
            const auto token=supplied.getProperty("insertId",{});
            if (!index.isInt() || static_cast<int>(index)<0 ||
                static_cast<int>(index)>=8 || !token.isString() ||
                findFxSlot(row,token.toString())<0)
                return "HOTKEY_FX_INSTANCE_NOT_ADMITTED";
        }
        if(operation=="SET_PFL")return {}; // Session assignment; live admission uses the MONITOR cue.
        if (!rack && !slot && !param) {
            if (operation!="SET_MUTE" && operation!="SET_SOLO")
                return "HOTKEY_ACTION_UNSUPPORTED";
            const auto ops=graph.getProperty("capabilities",{})
                                .getProperty("supportedOps",{});
            if (!ops.isArray() || !ops.getArray()->contains(juce::var(operation)))
                return "HOTKEY_ACTION_NOT_ADMITTED";
        }
        return {};
    }

    // Compare before allocating a first-session ID. An empty expectation
    // must not retarget a stale request to an already existing workspace.
    static bool sessionExpectationMatches(const juce::var& supplied,
                                          const juce::String& currentSessionId) {
        const auto expected=supplied.getProperty("sessionId",{});
        return expected.isString()&&expected.toString()==currentSessionId;
    }

    // Pure admission and normalized registry mapping: one boundary for
    // WebView inputs. Never touches OS chords, device, PCM or persistence.
    struct Registration final {Mapping mapping; juce::String error;};
    static Registration planRegistration(const juce::var& supplied,
                                         const juce::var& accepted,
                                         const juce::String& authoritativeSessionId,bool verifiedLogicalEdit=false) {
        Registration result;
        auto cleaned=juce::var(new juce::DynamicObject());
        for(const char* field:{"id","scope","sessionId","channelId",
                               "operation","vk","modifiers","slot","insertId",
                               "catalogId","paramId","paramName","pad"}) {
            const auto value=supplied.getProperty(field,{});
            if(!value.isVoid())
                cleaned.getDynamicObject()->setProperty(field,value);
        }
        if(supplied.getProperty("scope","").toString()=="SESSION") {
            // WebView stays on the default live-only path. Only the verified
            // native shortcut card can request logical workspace registration.
            result.error=verifiedLogicalEdit
                ? registrationError(supplied,accepted,true)
                : registrationError(supplied,accepted);
            if(result.error.isNotEmpty())return result;
            // Nonempty client session is an expectation, never authority.
            // Empty is allowed for the first mapping before native allocation.
            const auto expected=supplied.getProperty("sessionId",{});
            if(!expected.isString() ||
               (expected.toString().isNotEmpty()&&expected.toString()!=authoritativeSessionId)) {
                result.error="HOTKEY_SESSION_CHANGED";return result;
            }
            cleaned.getDynamicObject()->setProperty("sessionId",authoritativeSessionId);
            if(supplied.getProperty("operation","").toString()=="SET_FX_SLOT_BYPASS") {
                const auto row=admittedChannel(accepted.getProperty("graph",{}),
                    supplied.getProperty("channelId","").toString());
                cleaned.getDynamicObject()->setProperty("slot",findFxSlot(row,
                    supplied.getProperty("insertId","").toString()));
            }
        }
        if(!Registry::decode(cleaned,result.mapping))
            result.error="INVALID_HOTKEY_MAPPING";
        return result;
    }

    struct FxGroup final {
        std::uint64_t epoch=0,revision=0;
        std::vector<armix::mixer::NativeFxBypassTarget> targets;
        bool bypass=false;
        explicit operator bool() const noexcept {return targets.size()>=2;}
    };
    static FxGroup dispatchFxGroup(std::span<const Mapping> group,
                                   const juce::var& accepted,
                                   const juce::String& sessionId) {
        if(group.size()<2||group.size()>armix::mixer::maxNativeFxBypassGroup)return {};
        const auto graph=accepted.getProperty("graph",{});
        FxGroup out;
        out.epoch=decimal(accepted.getProperty("device",{}).getProperty("epoch",{}));
        out.revision=decimal(graph.getProperty("revision",{}));
        if(!out.epoch||!out.revision)return {};
        out.targets.reserve(group.size());
        bool allBypassed=true;
        for(std::size_t i=0;i<group.size();++i) {
            const auto& mapping=group[i];
            if(!Registry::valid(mapping)||!fxBypass(mapping)||
               mapping.scope!="SESSION"||mapping.sessionId!=sessionId)return {};
            for(std::size_t j=0;j<i;++j)
                if(!sameChord(group[j],mapping)||!canShareChord(group[j],mapping))return {};
            const auto row=admittedChannel(graph,mapping.channelId);
            const auto channel=decimal(juce::var(mapping.channelId));
            if(!channel||!row.isObject())return {};
            const bool rack=mapping.operation=="SET_FX_RACK_BYPASS";
            const int slot=rack?-1:findFxSlot(row,mapping.insertId);
            if(!rack&&slot<0)return {};
            const auto current=rack?row.getProperty("fxRackBypassed",{}):
                row.getProperty("inserts",{}).getArray()->getReference(slot)
                   .getProperty("bypassed",{});
            if(!current.isBool())return {};
            allBypassed=allBypassed&&static_cast<bool>(current);
            out.targets.push_back({armix::mixer::ChannelId{channel},slot,mapping.insertId});
        }
        // Mixed or fully wet => all bypassed. Only fully bypassed => all enabled.
        // This is explicit local rack/slot state, never a rewrite of global A/B.
        out.bypass=!allBypassed;
        return out;
    }

    // Plan only. ConsoleWindow's current onAction / handleApprovedNativeControl
    // remain the SINGLE transport and enforcement points, including ACK and
    // accepted post-ACK readback. No hotkey-specific graph mutation path.
    static Dispatch dispatch(const Mapping& mapping,const juce::var& accepted,
                             const juce::String& sessionId,bool hostReady,
                             std::uint64_t requestSerial) {
        if (!hostReady || mapping.scope!="SESSION" ||
            mapping.sessionId!=sessionId || requestSerial==0 ||
            !Registry::valid(mapping))
            return {};
        const auto graph=accepted.getProperty("graph",{});
        const auto row=admittedChannel(graph,mapping.channelId);
        if (!row.isObject())return {};
        if(mapping.operation=="SET_PFL"){
            using namespace armix::native_mixer;
            const auto projection=MixerProjection::read(accepted);
            const auto id=decimalId(juce::var(mapping.channelId));
            if(!projection||!id||!projection->admitted||projection->logicalOnly)return {};
            MixerIntentGate gate;
            auto request=gate.begin(*projection,*id,"SET_PFL",juce::var(projection->pflRequested!=*id),0.);
            return request.isObject()?Dispatch{Kind::action,request}:Dispatch{};
        }
        if (mapping.operation.startsWith("SET_FX_PARAM_"))
            return {Kind::parameter,{}};
        const bool rack=mapping.operation=="SET_FX_RACK_BYPASS";
        const bool slot=mapping.operation=="SET_FX_SLOT_BYPASS";
        if (rack||slot) {
            const int currentSlot=slot?findFxSlot(row,mapping.insertId):-1;
            if (slot&&currentSlot<0)return {};
            const auto bypass=rack?row.getProperty("fxRackBypassed",{}):
                row.getProperty("inserts",{}).getArray()->getReference(currentSlot)
                   .getProperty("bypassed",{});
            if (!bypass.isBool())return {};
            auto out=juce::var(new juce::DynamicObject());
            auto* target=out.getDynamicObject();
            target->setProperty("action",rack?"routingNativeFxRackBypass":
                                                   "routingNativeFxInsertBypass");
            target->setProperty("requestId","hotkey-fx-"+
                juce::String(static_cast<juce::int64>(requestSerial)));
            target->setProperty("channelId",mapping.channelId);
            target->setProperty("deviceEpoch",accepted.getProperty("device",{})
                                                 .getProperty("epoch","0"));
            target->setProperty("revision",graph.getProperty("revision","0"));
            target->setProperty("value",!static_cast<bool>(bypass));
            if (slot) {
                target->setProperty("slot",currentSlot);
                target->setProperty("insertId",mapping.insertId);
            }
            return {Kind::action,out};
        }
        if (mapping.operation!="SET_MUTE" && mapping.operation!="SET_SOLO")return {};
        const auto current=row.getProperty("controls",{}).getProperty(
            mapping.operation=="SET_MUTE"?"mute":"solo",{});
        if (!current.isBool())return {};
        auto value=juce::var(new juce::DynamicObject());
        value.getDynamicObject()->setProperty("value",!static_cast<bool>(current));
        auto out=juce::var(new juce::DynamicObject());
        auto* target=out.getDynamicObject();
        target->setProperty("requestId","hotkey-"+
            juce::String(static_cast<juce::int64>(requestSerial)));
        target->setProperty("operation",mapping.operation);
        target->setProperty("targetChannelId",mapping.channelId);
        target->setProperty("deviceEpoch",accepted.getProperty("device",{})
                                             .getProperty("epoch","0"));
        target->setProperty("baseGraphRevision",graph.getProperty("revision","0"));
        target->setProperty("baseRosterRevision",graph.getProperty("rosterRevision","0"));
        target->setProperty("payload",value);
        return {Kind::intent,out};
    }
private:
    static std::uint64_t decimal(const juce::var& v) {
        if(!v.isString())return 0;
        const auto wire=v.toString().toStdString();
        if(wire.empty()||wire.size()>20||wire.front()=='0')return 0;
        std::uint64_t value=0;
        const auto* end=wire.data()+wire.size();
        const auto result=std::from_chars(wire.data(),end,value);
        return result.ec==std::errc{}&&result.ptr==end?value:0;
    }
};
} // namespace armix::hotkey
