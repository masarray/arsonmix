// SPDX-License-Identifier: AGPL-3.0-only
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
#include "../src/NativeHotkeyRegistry.h"
#include "../src/NativeHotkeyCommandPlan.h"

using armix::hotkey::Mapping;
using armix::hotkey::Registry;

int main() {
    const auto temp=juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("ArSonMixHotkeyH1","",false);
    assert(temp.createDirectory().wasOk());
    const juce::String session="11111111-2222-4333-8444-555555555555";
    Mapping mute{"m5","SESSION",session,"5","SET_MUTE",0x77,6}; // Ctrl+Shift+F8
    Mapping solo{"s5","SESSION",session,"5","SET_SOLO",0x78,6}; // Ctrl+Shift+F9
    Mapping panic{"panic","APP","","","PANIC_MUTE",0x79,6};
    Mapping rack{"fx-rack","SESSION",session,"5","SET_FX_RACK_BYPASS",0x76,6};
    Mapping slot{"fx-slot","SESSION",session,"5","SET_FX_SLOT_BYPASS",0x75,6,2,"original-instance"};
    assert(Registry::valid(mute)&&Registry::valid(solo)&&Registry::valid(panic));
    assert(Registry::valid(rack)&&Registry::valid(slot));
    Mapping param{"fx-param","SESSION",session,"5","SET_FX_PARAM_UP",
        0x74,6,2,"original-instance","vendor-vst3-class|uid",
        "vst3-param-id-27","Stereo Width"};
    assert(Registry::valid(param));
    Mapping pad{"pad-20","APP","","","TRIGGER_SOUND_PAD",0x7b,0};
    pad.pad=19;
    auto padPlan=armix::hotkey::NativeHotkeyCommandPlan::planRegistration(Registry::encode(pad),{},{});
    assert(padPlan.error.isEmpty() && padPlan.mapping.pad==19);
    pad.vk=0x20;assert(!Registry::valid(pad));
    pad.vk=0x7b;pad.pad=20;assert(!Registry::valid(pad));
    Mapping decodedParam;
    assert(Registry::decode(Registry::encode(param),decodedParam));
    assert(decodedParam.catalogId==param.catalogId);
    assert(decodedParam.paramId==param.paramId);
    assert(decodedParam.paramName=="Stereo Width");
    auto invalidParam=param;
    invalidParam.paramId.clear();assert(!Registry::valid(invalidParam));
    invalidParam=param;invalidParam.catalogId.clear();assert(!Registry::valid(invalidParam));
    invalidParam=param;invalidParam.slot=8;assert(!Registry::valid(invalidParam));
    invalidParam=param;invalidParam.operation="SET_FX_PARAM_EXEC";
    assert(!Registry::valid(invalidParam));
    auto damagedParam=Registry::encode(param);
    damagedParam.getDynamicObject()->removeProperty("paramId");
    assert(!Registry::decode(damagedParam,decodedParam));
    damagedParam=Registry::encode(param);
    // A literal backslash+n is a valid string, NOT a newline. The old test
    // accidentally passed "wrong\\nid" and asserted it was unsafe.
    damagedParam.getDynamicObject()->setProperty("paramId","wrong\nid");
    assert(!Registry::decode(damagedParam,decodedParam));
    damagedParam=Registry::encode(param);
    damagedParam.getDynamicObject()->setProperty("paramId","wrong\rid");
    assert(!Registry::decode(damagedParam,decodedParam));
    damagedParam=Registry::encode(param);
    damagedParam.getDynamicObject()->setProperty("paramId","wrong\tid");
    assert(!Registry::decode(damagedParam,decodedParam));
    damagedParam=Registry::encode(param);
    damagedParam.getDynamicObject()->setProperty("paramId",juce::String("wrong\\nid"));
    assert(Registry::decode(damagedParam,decodedParam));

    Mapping restoredSlot;
    assert(Registry::decode(Registry::encode(slot),restoredSlot));
    assert(restoredSlot.slot==2&&restoredSlot.insertId=="original-instance");
    auto invalidSlot=slot;
    invalidSlot.slot=8;assert(!Registry::valid(invalidSlot));
    invalidSlot=slot;invalidSlot.insertId.clear();assert(!Registry::valid(invalidSlot));
    invalidSlot=rack;invalidSlot.slot=1;assert(!Registry::valid(invalidSlot));
    auto brokenSlot=Registry::encode(slot);
    brokenSlot.getDynamicObject()->removeProperty("insertId");
    assert(!Registry::decode(brokenSlot,restoredSlot));
    auto invalid=mute;
    invalid.channelId="";assert(!Registry::valid(invalid));
    invalid=mute;invalid.modifiers=4;assert(Registry::valid(invalid));
    invalid=mute;invalid.modifiers=0;assert(Registry::valid(invalid));
    invalid=mute;invalid.vk=0x7b;assert(Registry::valid(invalid)); // F12 is no longer registered exclusively
    invalid=mute;invalid.vk=0x87;assert(Registry::valid(invalid)); // F24
    invalid=mute;invalid.vk=0x62;assert(Registry::valid(invalid)); // numpad
    invalid=mute;invalid.vk=0x20;assert(Registry::valid(invalid)); // Space
    invalid=mute;invalid.vk=0x10;assert(!Registry::valid(invalid)); // modifier alone
    invalid=mute;invalid.scope="APP";assert(!Registry::valid(invalid));
    invalid=mute;invalid.operation="DELETE_CHANNEL";assert(!Registry::valid(invalid));
    invalid=mute;invalid.modifiers=10;assert(Registry::valid(invalid)); // Win + Ctrl
    invalid=mute;invalid.modifiers=16;assert(!Registry::valid(invalid));
    armix::hotkey::PressEdge edge;
    assert(!edge.observe(true,true)); // held at activation
    assert(!edge.observe(false,true));
    assert(edge.observe(true,true));
    assert(!edge.observe(true,true)); // held/auto-repeat
    assert(!edge.observe(true,false)); // modifier change
    assert(!edge.observe(true,true)); // no retrigger on modifier release
    assert(!edge.observe(false,true));
    assert(!edge.observe(true,false)); // wrong modifiers
    assert(!edge.observe(true,true)); // still held
    assert(!edge.observe(false,true));
    assert(edge.observe(true,true));
    Mapping roundtrip;
    assert(Registry::decode(Registry::encode(mute),roundtrip));
    assert(roundtrip.channelId=="5"&&roundtrip.operation=="SET_MUTE");
    const auto bad=juce::var(new juce::DynamicObject());
    assert(!Registry::decode(bad,roundtrip));
    {
        Registry registry(temp);
        registry.activateSession(session);
        assert(registry.snapshot().getProperty("entries",{}).getArray()->isEmpty());
#if defined(_WIN32)
        const auto window=::CreateWindowExW(0,L"STATIC",L"ArSonMixHotkeyH1CTest",
            WS_POPUP,0,0,1,1,nullptr,nullptr,::GetModuleHandleW(nullptr),nullptr);
        assert(window!=nullptr);
        registry.attach(window);
        assert(registry.attached());
        // Even a chord already reserved by another native app is accepted.
        // No real keyboard injection; verify dispatch with a deterministic reader.
        const bool reserved=::RegisterHotKey(window,1,MOD_CONTROL|MOD_SHIFT,0x77)!=0;
        assert(registry.upsert(mute).isEmpty());
        if(reserved)::UnregisterHotKey(window,1);
        int firedCount=0;
        registry.setHandler([&](const Mapping& fired){
            assert(fired.id=="m5");++firedCount;
        });
        bool held=false;
        auto key=[&](int vk){return vk==mute.vk&&held;};
        registry.pollKeys(6,key);
        held=true;registry.pollKeys(6,key);registry.pollKeys(6,key);
        assert(firedCount==1);
        registry.setCaptureMode(true);registry.pollKeys(6,key);
        assert(registry.captureMode()&&!registry.hasActiveBindings());
        assert(!registry.reconcileCaptureFocus(true));
        assert(registry.captureMode());
        assert(registry.reconcileCaptureFocus(false)); // lost WebView blur
        assert(!registry.captureMode()&&registry.hasActiveBindings());
        assert(!registry.reconcileCaptureFocus(false));
        registry.pollKeys(6,key);
        assert(firedCount==1); // held on capture completion
        held=false;registry.pollKeys(6,key);
        held=true;registry.pollKeys(6,key);
        assert(firedCount==2);
        // Two independent registries can observe the same key without
        // contention; no exclusive registration or synthetic key event.
        Registry other(temp.getChildFile("other-app"));
        other.activateSession(session);
        other.attach(window);
        assert(other.upsert(mute).isEmpty());
        int otherCount=0;
        other.setHandler([&](const Mapping& fired){assert(fired.id=="m5");++otherCount;});
        held=false;registry.pollKeys(6,key);other.pollKeys(6,key);
        held=true;registry.pollKeys(6,key);other.pollKeys(6,key);
        assert(firedCount==3&&otherCount==1);
        registry.setHandler({});
        other.detach();
        assert(registry.upsert(panic).isEmpty());
        assert(registry.upsert(rack).isEmpty());
        assert(registry.upsert(slot).isEmpty());
        const auto rows=registry.snapshot().getProperty("entries",{});
        assert(rows.isArray()&&rows.getArray()->size()==4);
        for(const auto& row:*rows.getArray())
            assert(row.getProperty("status","").toString()=="REGISTERED");
        // Duplicate chord remains unmodified. The working mapping wins.
        solo.vk=mute.vk;
        assert(registry.upsert(solo)=="HOTKEY_ALREADY_MAPPED");
        solo.vk=0x78;
        assert(registry.upsert(solo).isEmpty());
        registry.setCaptureMode(true);
        {
            const auto state=registry.snapshot().getProperty("entries",{});
            for(const auto& row:*state.getArray())
                assert(row.getProperty("status","").toString()=="UNAVAILABLE");
        }
        registry.setCaptureMode(false);
        assert(registry.remove("m5").isEmpty());
        assert(registry.remove("m5")=="UNKNOWN_HOTKEY_MAPPING");
        registry.detach();
        ::DestroyWindow(window);
#else
        assert(registry.upsert(mute)=="HOTKEY_PLATFORM_UNSUPPORTED");
        assert(registry.snapshot().getProperty("entries",{}).getArray()->isEmpty());
#endif
    }
#if defined(_WIN32)
    {
        Registry reloaded(temp);
        reloaded.activateSession(session);
        const auto entries=reloaded.snapshot().getProperty("entries",{});
        assert(entries.isArray()&&entries.getArray()->size()==4);
        assert(entries.getArray()->getReference(0).getProperty("id","").toString()!="m5");
        // OS registration is currently unavailable until an HWND attaches.
        for(const auto& item:*entries.getArray())
            assert(item.getProperty("status","").toString()=="UNAVAILABLE");
    }
#endif

#if defined(_WIN32)
    // An inactive session can have the same chord as a newly registered
    // global PANIC. Opening/importing/reloading must not dispatch both, and
    // must not discard the session shortcut or block the workspace.
    {
        const auto home=temp.getChildFile("panic-priority");
        auto sessionMute=mute;sessionMute.vk=panic.vk;sessionMute.modifiers=panic.modifiers;
        const auto window=::CreateWindowExW(0,L"STATIC",L"ArSonMixPanicPriority",
            WS_POPUP,0,0,1,1,nullptr,nullptr,::GetModuleHandleW(nullptr),nullptr);
        assert(window!=nullptr);
        {
            Registry registry(home);registry.attach(window);
            assert(registry.activateSession(session).isEmpty());
            assert(registry.upsert(sessionMute).isEmpty());
            assert(registry.activateSession("other-session").isEmpty());
            assert(registry.upsert(panic).isEmpty());
            assert(registry.activateSession(session).isEmpty());
            auto check=[&](const juce::String& expected){
                std::vector<juce::String> fired;
                registry.setHandler([&](const Mapping& m){fired.push_back(m.id);});
                bool down=false;
                auto reader=[&](int vk){return vk==panic.vk&&down;};
                registry.pollKeys(panic.modifiers,reader);
                down=true;registry.pollKeys(panic.modifiers,reader);
                assert(fired.size()==1&&fired.front()==expected);
                registry.setHandler({});
            };
            auto rows=registry.snapshot().getProperty("entries",{});
            assert(rows.getArray()->size()==2);
            assert(rows.getArray()->getReference(0).getProperty("status","").toString()=="SHADOWED_BY_PANIC");
            check(panic.id);
            const std::vector<Mapping> imported{sessionMute};
            assert(registry.activateSession(session,&imported).isEmpty());
            check(panic.id);
            assert(registry.sessionEntries().size()==1);
        }
        {
            Registry registry(home);registry.attach(window);
            assert(registry.activateSession(session).isEmpty());
            std::vector<juce::String> fired;
            registry.setHandler([&](const Mapping& m){fired.push_back(m.id);});
            bool down=false;
            auto reader=[&](int vk){return vk==panic.vk&&down;};
            registry.pollKeys(panic.modifiers,reader);
            down=true;registry.pollKeys(panic.modifiers,reader);
            assert(fired.size()==1&&fired.back()==panic.id);
            assert(registry.remove(panic.id).isEmpty());
            registry.pollKeys(panic.modifiers,reader); // held when reactivated
            assert(fired.size()==1);
            down=false;registry.pollKeys(panic.modifiers,reader);
            down=true;registry.pollKeys(panic.modifiers,reader);
            assert(fired.size()==2&&fired.back()==sessionMute.id);
        }
        ::DestroyWindow(window);
    }
#endif

    {
        auto second=slot;second.id="second-slot";second.slot=1;second.insertId="another";
        auto mixed=rack;mixed.vk=slot.vk;
        assert(armix::hotkey::canShareChord(slot,second));
        assert(!armix::hotkey::canShareChord(slot,mixed)); // same rack includes the insert
        auto d=second;d.insertId=slot.insertId;assert(!armix::hotkey::canShareChord(slot,d));
        d=second;d.operation="SET_MUTE";assert(!armix::hotkey::canShareChord(slot,d));
        const std::vector<Mapping> shared{slot,second};
        const auto rows=Registry::encodeRows(shared);
        assert(rows.primary.size()==1&&rows.shared.size()==1);
        std::vector<Mapping> read;
        assert(Registry::decodeRows(juce::var(rows.primary),{},128,read)&&read.size()==1);
        assert(Registry::decodeRows(juce::var(rows.primary),juce::var(rows.shared),128,read)&&
               read.size()==2&&read.back().insertId==second.insertId);
        const auto home=temp.getChildFile("shared");
        {
            Registry grouped(home);
            assert(grouped.activateSession(session,&shared).isEmpty());
            const std::vector<Mapping> rejected{slot,mixed};
            assert(grouped.activateSession(session,&rejected)=="DUPLICATE_IMPORTED_HOTKEY");
            assert(grouped.sessionEntries().size()==2);
        }
#if defined(_WIN32)
        // Exercise the actual Save/upsert path (not just imported .smix).
        const auto savedHome=temp.getChildFile("shared-through-save");
        {
            Registry saving(savedHome);
            assert(saving.activateSession(session).isEmpty());
            assert(saving.upsert(slot).isEmpty());
            assert(saving.upsert(second).isEmpty());
            assert(saving.upsert(mixed)=="HOTKEY_ALREADY_MAPPED");
        }
        {
            Registry reopened(savedHome);
            assert(reopened.activateSession(session).isEmpty());
            assert(reopened.sessionEntries().size()==2);
        }
#endif
        Registry grouped(home);
        assert(grouped.activateSession(session).isEmpty());
        assert(grouped.sessionEntries().size()==2);
#if defined(_WIN32)
        const auto window=::CreateWindowExW(0,L"STATIC",L"ArSonMixHotkeyGroup",
            WS_POPUP,0,0,1,1,nullptr,nullptr,::GetModuleHandleW(nullptr),nullptr);
        assert(window!=nullptr);
        grouped.attach(window);
        int singles=0,transitions=0,reads=0;
        grouped.setHandler([&](const Mapping&){++singles;});
        grouped.setGroupHandler([&](std::span<const Mapping> members){
            assert(members.size()==2&&members.front().id==slot.id&&members.back().id==second.id);
            ++transitions;
        });
        bool down=false;
        const auto readKey=[&](int key){assert(key==slot.vk);++reads;return down;};
        grouped.pollKeys(slot.modifiers,readKey);
        down=true;grouped.pollKeys(slot.modifiers,readKey);
        grouped.pollKeys(slot.modifiers,readKey);
        assert(singles==0&&transitions==1&&reads==3);
        grouped.setCaptureMode(true);
        grouped.pollKeys(slot.modifiers,readKey);
        grouped.setCaptureMode(false);
        grouped.pollKeys(slot.modifiers,readKey); // held when resumed
        assert(transitions==1&&reads==4);
        down=false;grouped.pollKeys(slot.modifiers,readKey);
        down=true;grouped.pollKeys(slot.modifiers,readKey);
        assert(transitions==2);
        assert(grouped.remove(second.id).isEmpty());
        grouped.pollKeys(slot.modifiers,readKey); // no trigger after a rebind
        down=false;grouped.pollKeys(slot.modifiers,readKey);
        down=true;grouped.pollKeys(slot.modifiers,readKey);
        assert(transitions==2&&singles==1);
        grouped.detach();::DestroyWindow(window);
#endif
    }

    // MV-13: native command construction is independent of ConsoleWindow,
    // registered chords and any extra audio/graph owner.
    using Planner=armix::hotkey::NativeHotkeyCommandPlan;
    auto accepted=juce::var(new juce::DynamicObject());
    auto device=juce::var(new juce::DynamicObject());
    device.getDynamicObject()->setProperty("epoch","18446744073709551610");
    accepted.getDynamicObject()->setProperty("device",device);
    auto graph=juce::var(new juce::DynamicObject());
    graph.getDynamicObject()->setProperty("revision","9007199254740995");
    graph.getDynamicObject()->setProperty("rosterRevision","9007199254740996");
    auto caps=juce::var(new juce::DynamicObject());
    caps.getDynamicObject()->setProperty("callbackOwnsChannelIds",true);
    juce::Array<juce::var> ops;
    ops.add("SET_MUTE");ops.add("SET_SOLO");
    caps.getDynamicObject()->setProperty("supportedOps",juce::var(ops));
    graph.getDynamicObject()->setProperty("capabilities",caps);
    auto channel=juce::var(new juce::DynamicObject());
    const juce::String largeId="18446744073709551615";
    channel.getDynamicObject()->setProperty("id",largeId);
    channel.getDynamicObject()->setProperty("role","INPUT");
    channel.getDynamicObject()->setProperty("fxRackBypassed",false);
    auto controls=juce::var(new juce::DynamicObject());
    controls.getDynamicObject()->setProperty("mute",false);
    controls.getDynamicObject()->setProperty("solo",true);
    channel.getDynamicObject()->setProperty("controls",controls);
    juce::Array<juce::var> inserts;
    for(int i=0;i<3;++i) {
        auto item=juce::var(new juce::DynamicObject());
        item.getDynamicObject()->setProperty("id",
            i==2?"original-instance":("other-"+juce::String(i)));
        item.getDynamicObject()->setProperty("bypassed",i==2);
        inserts.add(item);
    }
    channel.getDynamicObject()->setProperty("inserts",juce::var(inserts));
    juce::Array<juce::var> channels;channels.add(channel);
    graph.getDynamicObject()->setProperty("channels",juce::var(channels));
    accepted.getDynamicObject()->setProperty("graph",graph);
    Mapping largeMute=mute;largeMute.channelId=largeId;
    assert(Registry::valid(largeMute));
    assert(Planner::registrationError(Registry::encode(largeMute),accepted).isEmpty());
    auto fired=Planner::dispatch(largeMute,accepted,session,true,42);
    assert(fired.kind==Planner::Kind::intent);
    assert(fired.request.getProperty("targetChannelId","").toString()==largeId);
    assert(fired.request.getProperty("requestId","").toString()=="hotkey-42");
    assert(fired.request.getProperty("deviceEpoch","").toString()=="18446744073709551610");
    assert(fired.request.getProperty("baseGraphRevision","").toString()=="9007199254740995");
    assert(fired.request.getProperty("baseRosterRevision","").toString()=="9007199254740996");
    assert(fired.request.getProperty("payload",{})
                .getProperty("value",{}).isBool());
    assert(static_cast<bool>(fired.request.getProperty("payload",{})
                .getProperty("value",{})));
    assert(!static_cast<bool>(channel.getProperty("controls",{})
                .getProperty("mute",{}))); // never optimistic native mutation
    // Registration is tied to the expected session; a stale WebView cannot
    // retarget a shortcut to a different Show with reused ChannelIds.
    auto forged=Registry::encode(largeMute);
    forged.getDynamicObject()->setProperty("sessionId","wrong-session");
    forged.getDynamicObject()->setProperty("unexpectedField","ignore-me");
    auto planned=Planner::planRegistration(forged,accepted,session);
    assert(planned.error=="HOTKEY_SESSION_CHANGED");
    forged.getDynamicObject()->setProperty("sessionId",session);
    planned=Planner::planRegistration(forged,accepted,session);
    assert(planned.error.isEmpty());
    assert(planned.mapping.sessionId==session);
    assert(planned.mapping.channelId==largeId);
    assert(Registry::valid(planned.mapping));
    auto malformed=juce::var(new juce::DynamicObject());
    assert(Planner::planRegistration(malformed,accepted,session).error==
           "INVALID_HOTKEY_MAPPING");
    assert(Planner::planRegistration(forged,accepted,"").error==
           "HOTKEY_SESSION_CHANGED");
    forged.getDynamicObject()->setProperty("sessionId","");
    assert(!Planner::sessionExpectationMatches(forged,session));
    assert(Planner::sessionExpectationMatches(forged,""));
    assert(Planner::planRegistration(forged,accepted,session).error.isEmpty());
    assert(Planner::planRegistration(forged,accepted,"").error==
           "INVALID_HOTKEY_MAPPING");
    auto panicPlan=Planner::planRegistration(Registry::encode(panic),{},session);
    assert(panicPlan.error.isEmpty());
    assert(panicPlan.mapping.scope=="APP");
    assert(panicPlan.mapping.operation=="PANIC_MUTE");
    assert(panicPlan.mapping.sessionId.isEmpty());
    auto unavailable=Planner::planRegistration(forged,bad,session);
    assert(unavailable.error=="HOTKEY_CHANNEL_NOT_ADMITTED");

    Mapping largeRack=rack;largeRack.channelId=largeId;
    auto power=Planner::dispatch(largeRack,accepted,session,true,43);
    assert(power.kind==Planner::Kind::action);
    assert(power.request.getProperty("action","").toString()=="routingNativeFxRackBypass");
    assert(power.request.getProperty("requestId","").toString()=="hotkey-fx-43");
    assert(static_cast<bool>(power.request.getProperty("value",{})));
    Mapping largeSlot=slot;largeSlot.channelId=largeId;
    power=Planner::dispatch(largeSlot,accepted,session,true,44);
    assert(power.kind==Planner::Kind::action);
    assert(power.request.getProperty("slot",-1)==juce::var(2));
    assert(power.request.getProperty("insertId","").toString()=="original-instance");
    assert(!static_cast<bool>(power.request.getProperty("value",{})));
    {
        Mapping second=largeSlot;second.id="paired";second.slot=7;second.insertId="other-0";
        std::vector<Mapping> group{largeSlot,second};
        auto groupPlan=Planner::dispatchFxGroup(group,accepted,session);
        assert(groupPlan&&groupPlan.bypass&&groupPlan.targets.size()==2);
        assert(groupPlan.epoch==18446744073709551610ULL&&groupPlan.revision==9007199254740995ULL);
        assert(groupPlan.targets[0].channel.value==18446744073709551615ULL);
        assert(groupPlan.targets[1].slot==0); // stale positional hint cannot retarget
        inserts.getReference(0).getDynamicObject()->setProperty("bypassed",true);
        groupPlan=Planner::dispatchFxGroup(group,accepted,session);
        assert(groupPlan&&!groupPlan.bypass);
        inserts.getReference(0).getDynamicObject()->setProperty("bypassed",false);
        assert(!Planner::dispatchFxGroup(group,accepted,"prior-session"));
        group[1].insertId="replaced";
        assert(!Planner::dispatchFxGroup(group,accepted,session));
        group[1]=largeRack;group[1].vk=largeSlot.vk;
        assert(!Planner::dispatchFxGroup(group,accepted,session));
    }
    Mapping staleSlot=largeSlot;staleSlot.insertId="reordered-different-instance";
    assert(Planner::registrationError(Registry::encode(staleSlot),accepted)==
           "HOTKEY_FX_INSTANCE_NOT_ADMITTED");
    assert(Planner::dispatch(staleSlot,accepted,session,true,44).kind==
           Planner::Kind::ignore);
    // Same exact instance moved within its channel: old positional hint
    // does not redirect to the replacement at slot 2 or disable the mapping.
    juce::Array<juce::var> moved;
    moved.add(inserts.getReference(2));moved.add(inserts.getReference(0));
    moved.add(inserts.getReference(1));
    channel.getDynamicObject()->setProperty("inserts",juce::var(moved));
    power=Planner::dispatch(largeSlot,accepted,session,true,49);
    assert(power.kind==Planner::Kind::action);
    assert(power.request.getProperty("slot",-1)==juce::var(0));
    assert(power.request.getProperty("insertId","").toString()=="original-instance");
    assert(!static_cast<bool>(power.request.getProperty("value",{})));
    const auto reassign=Planner::planRegistration(Registry::encode(largeSlot),accepted,session);
    assert(reassign.error.isEmpty()&&reassign.mapping.slot==0);
    moved.add(inserts.getReference(2)); // duplicate token must not be guessed
    channel.getDynamicObject()->setProperty("inserts",juce::var(moved));
    assert(Planner::dispatch(largeSlot,accepted,session,true,50).kind==Planner::Kind::ignore);
    assert(Planner::registrationError(Registry::encode(largeSlot),accepted)=="HOTKEY_FX_INSTANCE_NOT_ADMITTED");
    channel.getDynamicObject()->setProperty("inserts",juce::var(inserts));
    auto badGraph=accepted;
    auto capsOff=juce::var(new juce::DynamicObject());
    capsOff.getDynamicObject()->setProperty("callbackOwnsChannelIds",false);
    auto noCallback=juce::var(new juce::DynamicObject());
    noCallback.getDynamicObject()->setProperty("capabilities",capsOff);
    noCallback.getDynamicObject()->setProperty("channels",juce::var(channels));
    badGraph=juce::var(new juce::DynamicObject());
    badGraph.getDynamicObject()->setProperty("graph",noCallback);
    assert(Planner::dispatch(largeMute,badGraph,session,true,45).kind==
           Planner::Kind::ignore);
    assert(Planner::registrationError(Registry::encode(largeMute),badGraph)==
           "HOTKEY_CHANNEL_NOT_ADMITTED");
    // Offline session mapping persists a verified identity, but never arms
    // the callback or allows WebView to claim native logical admission.
    auto logical=juce::var(new juce::DynamicObject());
    logical.getDynamicObject()->setProperty("graph",graph);
    badGraph.getDynamicObject()->setProperty("logicalMixer",logical);
    assert(Planner::planRegistration(Registry::encode(largeMute),badGraph,session,true).error.isEmpty());
    assert(Planner::planRegistration(Registry::encode(largeMute),badGraph,session).error=="HOTKEY_CHANNEL_NOT_ADMITTED");
    assert(Planner::planRegistration(Registry::encode(largeSlot),badGraph,session,true).error=="HOTKEY_FX_INSTANCE_NOT_ADMITTED");
    assert(Planner::dispatch(largeMute,badGraph,session,true,45).kind==Planner::Kind::ignore);

    assert(Planner::dispatch(largeMute,accepted,"different-session",true,46).kind==
           Planner::Kind::ignore);
    assert(Planner::dispatch(largeMute,accepted,session,false,46).kind==
           Planner::Kind::ignore);
    Mapping largeSolo=solo;largeSolo.channelId=largeId;
    fired=Planner::dispatch(largeSolo,accepted,session,true,47);
    assert(fired.kind==Planner::Kind::intent);
    assert(!static_cast<bool>(fired.request.getProperty("payload",{})
                .getProperty("value",{})));
    Mapping largeParam=param;largeParam.channelId=largeId;
    assert(Planner::dispatch(largeParam,accepted,session,true,48).kind==
           Planner::Kind::parameter);
    Mapping wrongRole=largeMute;wrongRole.channelId="1";
    assert(Planner::dispatch(wrongRole,accepted,session,true,48).kind==
           Planner::Kind::ignore);
    auto absent=Registry::encode(largeMute);
    absent.getDynamicObject()->setProperty("operation","SET_MUTE_UNSUPPORTED");
    assert(Planner::registrationError(absent,accepted)=="HOTKEY_ACTION_UNSUPPORTED");
    auto missingOp=juce::var(new juce::DynamicObject());
    missingOp.getDynamicObject()->setProperty("callbackOwnsChannelIds",true);
    missingOp.getDynamicObject()->setProperty("supportedOps",juce::var(juce::Array<juce::var>{}));
    auto noOpGraph=juce::var(new juce::DynamicObject());
    noOpGraph.getDynamicObject()->setProperty("capabilities",missingOp);
    noOpGraph.getDynamicObject()->setProperty("channels",juce::var(channels));
    auto noOps=juce::var(new juce::DynamicObject());
    noOps.getDynamicObject()->setProperty("graph",noOpGraph);
    assert(Planner::registrationError(Registry::encode(largeMute),noOps)==
           "HOTKEY_ACTION_NOT_ADMITTED");

    assert(temp.deleteRecursively());
    std::cout<<"PASS: global chord validation, native registration rollback, "
                "session identity and crash-safe persistence\n";
    return 0;
}
