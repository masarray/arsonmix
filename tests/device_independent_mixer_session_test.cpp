// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/core/DeviceIndependentMixerSession.h"
#include "../engine/core/FxRackCatalogReplacement.h"
#include "../engine/device/LogicalInputRegistry.h"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <span>
#include <string>
#include <vector>

using namespace armix::mixer;
static ChannelId id(std::uint64_t n) {return {n};}
static void valid(bool condition) {assert(condition);}

static void verifyIndependentCaptureBinding() {
    using R=armix::device::LogicalInputRegistry;
    R registry;
    valid(registry.add(1,"Vocal",R::Format::mono)&&registry.assign(15,1));
    const R::Device saved{"Windows Audio","Mic","Speakers"};
    const std::array<R::Pin,2> pins{{{0,0,"Mic L"},{1,1,"Mic R"}}};
    const R::Inventory original{saved,1,pins,true};
    valid(registry.bind(1,{saved,0,-1,"Mic L",""},original,1));
    auto changed=original;changed.epoch=2;changed.device.playback="HDMI";
    valid(registry.resolve(15,changed).status==R::Resolution::resolved);
    valid(registry.resolve(15,changed).left==0);
    changed.device.capture="Other mic";
    valid(registry.resolve(15,changed).status==R::Resolution::needsRemap);
    changed=original;changed.authorized=false;
    valid(registry.resolve(15,changed).status==R::Resolution::needsRemap);
    auto wrong=pins;wrong[0].name="Other pin";changed=original;changed.pins=wrong;
    valid(registry.resolve(15,changed).status==R::Resolution::needsRemap);
    const R::Device asio{"ASIO","Driver A","Driver A"};
    const R::Inventory asioLive{asio,3,pins,true};
    valid(registry.bind(1,{asio,0,-1,"Mic L",""},asioLive,3));
    changed=asioLive;changed.device.playback="Driver B";
    valid(registry.resolve(15,changed).status==R::Resolution::needsRemap);
}

static void verifyBulkTrackRemoval() {
    DeviceIndependentMixerSession session;
    valid(session.initialized());
    const auto main=session.mainId();
    const auto startingCount=session.roster().size();
    std::vector<ChannelEdit> add;
    for(std::size_t i=0;i<300;++i){
        ChannelEdit e;e.kind=ChannelEdit::Kind::add;e.role=ChannelRole::input;
        e.position=i;e.text="Track "+std::to_string(i+1);e.connectMainOnCreate=true;
        add.push_back(std::move(e));
    }
    const auto created=session.edit(session.revision(),add);
    valid(created.accepted()&&created.createdIds.size()==300);
    const auto survivor=created.createdIds[150];
    const auto rev=session.revision();
    auto removed=created.createdIds;
    removed.erase(removed.begin()+150);
    valid(!session.removeInputs(rev-1,removed).accepted());
    valid(!session.removeInputs(rev,std::array{removed.front(),removed.front()}).accepted());
    valid(!session.removeInputs(rev,std::array{removed.front(),main}).accepted());
    valid(!session.removeInputs(rev,std::array{removed.front(),id(999999)}).accepted());
    valid(session.revision()==rev&&session.roster().size()==startingCount+300);
    valid(session.removeInputs(rev,removed).accepted());
    valid(session.revision()==rev+1&&session.roster().size()==startingCount+1&&session.mainId()==main);
    const auto* track=session.roster().find(survivor);
    valid(track&&track->sends.size()==1&&track->sends[0].destination==main);
}

int main() {
    verifyBulkTrackRemoval();
    verifyIndependentCaptureBinding();
    DeviceIndependentMixerSession logical;
    valid(logical.initialized());
    valid(logical.mainId()==id(15));
    valid(logical.roster().size()==15);
    valid(logical.revision()==1);

    {
        DeviceIndependentMixerSession mixes;
        const auto aux=mixes.createBus(mixes.revision(),"Headphones",ChannelRole::group,false);
        valid(aux.accepted()&&aux.createdIds.size()==1);
        const auto* auxRow=mixes.roster().find(aux.createdIds.front());
        valid(auxRow&&auxRow->sends.empty());
        const ChannelId selected[]={id(1),id(2)};
        const auto group=mixes.createGroupForSelected(mixes.revision(),selected,"Vocals");
        valid(group.accepted()&&group.createdIds.size()==1);
        for(auto source:selected){
            const auto* row=mixes.roster().find(source);
            valid(row&&row->sends.size()==1&&row->sends.front().primaryOutput&&
                  row->sends.front().destination==group.createdIds.front());
        }
        const auto revision=mixes.revision();
        const ChannelId invalid[]={id(1),mixes.mainId()};
        valid(!mixes.createGroupForSelected(revision,invalid,"Invalid").accepted());
        valid(mixes.revision()==revision);
    }

    // 1) A genuine session document needs NO ASIO, WASAPI, fake pin,
    // callback, graph publisher or monitor before a normal track edit.
    ChannelEdit create;
    create.kind=ChannelEdit::Kind::add;
    create.role=ChannelRole::input;
    create.format=ProcessingFormat::stereo;
    create.text="Backing";
    create.position=10;
    create.connectMainOnCreate=true;
    auto added=logical.edit(1,std::span<const ChannelEdit>{&create,1});
    valid(added.accepted() && added.createdIds.size()==1);
    const auto backing=added.createdIds.front();
    valid(backing.value>15);
    const auto* newTrack=logical.roster().find(backing);
    valid(newTrack && newTrack->role==ChannelRole::input &&
          newTrack->name=="Backing");
    valid(newTrack->sends.size()==1 &&
          newTrack->sends.front().destination==logical.mainId() &&
          newTrack->sends.front().primaryOutput);
    const auto stableMain=logical.mainId();
    {
        DynamicChannelRoster replaced,cleared;
        const auto& prior=logical.roster();
        valid(prepareRackCatalogReplacement(prior,prior.revision(),backing,{"eq","comp","verb"},replaced));
        valid(replaced.revision()==prior.revision()+1&&replaced.find(backing)->insertCatalogIds.size()==3);
        valid(prior.find(backing)->insertCatalogIds.empty());
        valid(replaced.find(backing)->sends.front().destination==stableMain);
        valid(!prepareRackCatalogReplacement(replaced,prior.revision(),backing,{},cleared));
        valid(!prepareRackCatalogReplacement(replaced,replaced.revision(),backing,{"valid",""},cleared));
        valid(prepareRackCatalogReplacement(replaced,replaced.revision(),backing,{},cleared));
        valid(cleared.find(backing)->insertCatalogIds.empty()&&cleared.find(backing)->sends.size()==1);
    }

    // 2) Optimistic stale writes are rejected without changing the
    // authoritative native descriptor. No browser-only edits.
    ChannelEdit rename;
    rename.kind=ChannelEdit::Kind::rename;
    rename.id=backing;rename.text="Backing Vocal";
    const auto stale=logical.edit(1,std::span<const ChannelEdit>{&rename,1});
    valid(!stale.accepted() && stale.fault==ChannelEditFault::staleRevision);
    valid(logical.roster().find(backing)->name=="Backing");
    auto renamed=logical.edit(logical.revision(),
                             std::span<const ChannelEdit>{&rename,1});
    valid(renamed.accepted() &&
          logical.roster().find(backing)->name=="Backing Vocal");

    // 3) Independent BUS and serial / parallel routes preserve stable IDs.
    const auto bus=logical.createBus(logical.revision(),"Music BUS",ChannelRole::group);
    valid(bus.accepted() && bus.createdIds.size()==1);
    const auto busId=bus.createdIds.front();
    valid(busId!=backing && busId!=stableMain);
    WireChange serial;
    serial.kind=WireChange::Kind::routeOnly;
    serial.from=backing;serial.to=busId;serial.gain=1.f;
    const auto routed=logical.wire(logical.revision(),
                                  std::span<const WireChange>{&serial,1});
    valid(routed.accepted());
    const auto* track=logical.roster().find(backing);
    valid(track && track->sends.size()==1 &&
          track->sends.front().destination==busId);
    const auto serialEdge=track->sends.front().edgeId;

    WireChange send;
    send.kind=WireChange::Kind::connect;
    send.from=backing;send.to=stableMain;send.gain=.25f;
    const auto parallel=logical.wire(logical.revision(),
                                    std::span<const WireChange>{&send,1});
    valid(parallel.accepted());
    track=logical.roster().find(backing);
    valid(track->sends.size()==2);
    valid(track->sends.front().edgeId==serialEdge);
    valid(track->sends.back().destination==stableMain &&
          !track->sends.back().primaryOutput);

    // Device-independent send level changes only its exact parallel EdgeId.
    {
        DeviceIndependentMixerSession trial;
        valid(trial.restore(logical.roster()));
        const auto sendId=track->sends.back().edgeId;
        const auto revision=trial.revision();
        ChannelEdit gain;gain.kind=ChannelEdit::Kind::setSendGain;
        gain.id=backing;gain.sendEdgeId=sendId;gain.value=.625f;
        valid(trial.edit(revision,std::span<const ChannelEdit>{&gain,1}).accepted());
        const auto* row=trial.roster().find(backing);
        valid(row->sends.back().edgeId==sendId&&row->sends.back().gain==.625f);
        valid(row->sends.front().edgeId==serialEdge&&row->sends.front().gain==1.f);
        gain.sendEdgeId=serialEdge;
        valid(!trial.edit(trial.revision(),std::span<const ChannelEdit>{&gain,1}).accepted());
        gain.sendEdgeId=sendId;gain.value=0.f;
        valid(trial.edit(trial.revision(),std::span<const ChannelEdit>{&gain,1}).accepted());
        valid(trial.roster().find(backing)->sends.back().gain==0.f);
    }
    // SEND ON/OFF is a state of the exact parallel EdgeId, NOT removal.
    // Primary OUT and a different edge may not be touched accidentally.
    const auto sendEdge=track->sends.back().edgeId;
    ChannelEdit off;off.kind=ChannelEdit::Kind::setSendEnabled;
    off.id=backing;off.sendEdgeId=sendEdge;off.enabled=false;
    auto toggled=logical.edit(logical.revision(),
        std::span<const ChannelEdit>{&off,1});
    valid(toggled.accepted());
    track=logical.roster().find(backing);
    valid(track->sends.size()==2 && !track->sends.back().enabled &&
          track->sends.back().gain==.25f &&
          track->sends.back().edgeId==sendEdge &&
          track->sends.front().primaryOutput && track->sends.front().enabled);
    const auto revisionAfterOff=logical.revision();
    valid(!logical.edit(revisionAfterOff-1,
        std::span<const ChannelEdit>{&off,1}).accepted());
    ChannelEdit wrong=off;wrong.sendEdgeId=serialEdge;
    valid(!logical.edit(logical.revision(),
        std::span<const ChannelEdit>{&wrong,1}).accepted());
    wrong.sendEdgeId=99999999;
    valid(!logical.edit(logical.revision(),
        std::span<const ChannelEdit>{&wrong,1}).accepted());
    valid(!logical.roster().find(backing)->sends.back().enabled);
    // Restore retains disabled SEND identity and parameters without hardware.
    DeviceIndependentMixerSession switched;
    valid(switched.restore(logical.roster()));
    const auto* swapped=switched.roster().find(backing);
    valid(swapped && !swapped->sends.back().enabled &&
          swapped->sends.back().gain==.25f && swapped->sends.back().edgeId==sendEdge);
    ChannelEdit on=off;on.enabled=true;
    valid(logical.edit(logical.revision(),
        std::span<const ChannelEdit>{&on,1}).accepted());
    valid(logical.roster().find(backing)->sends.back().enabled &&
          logical.roster().find(backing)->sends.back().edgeId==sendEdge);

    // 4) SOURCE ONLY removes primary MAIN but leaves the strip and
    // its explicit parallel SEND. Removing the last send keeps the channel.
    ChannelEdit sourceOnly;
    sourceOnly.kind=ChannelEdit::Kind::setPrimaryOutput;
    sourceOnly.id=backing;
    sourceOnly.target={};
    auto disconnected=logical.edit(logical.revision(),
                                   std::span<const ChannelEdit>{&sourceOnly,1});
    valid(disconnected.accepted());
    track=logical.roster().find(backing);
    valid(track && track->sends.size()==1 && !track->sends[0].primaryOutput);
    WireChange remove;
    remove.kind=WireChange::Kind::remove;
    remove.from=backing;
    remove.edgeId=track->sends[0].edgeId;
    valid(logical.wire(logical.revision(),
                       std::span<const WireChange>{&remove,1}).accepted());
    valid(logical.roster().find(backing)->sends.empty());

    // 5) A WIRE cycle is rejected at the logical authority. The candidate
    // is never committed, even though local endpoint edits are valid.
    WireChange toBus;
    toBus.kind=WireChange::Kind::routeOnly;
    toBus.from=backing;toBus.to=busId;toBus.gain=1.f;
    valid(logical.wire(logical.revision(),
                       std::span<const WireChange>{&toBus,1}).accepted());
    WireChange cycle;
    cycle.kind=WireChange::Kind::connect;
    cycle.from=busId;cycle.to=backing;cycle.gain=.5f;
    const auto revisionBeforeCycle=logical.revision();
    const auto rejected=logical.wire(logical.revision(),
                                    std::span<const WireChange>{&cycle,1});
    valid(!rejected.accepted() && logical.revision()==revisionBeforeCycle);
    valid(logical.roster().find(busId)->sends.front().destination==stableMain);

    // 6) Format, gain, pan, mute, solo and FX catalog references survive
    // an exact stable-ID document restore with no hardware in the loop.
    std::vector<ChannelEdit> settings;
    ChannelEdit format;format.kind=ChannelEdit::Kind::setFormat;
    format.id=backing;format.format=ProcessingFormat::mono;
    settings.push_back(format);
    ChannelEdit gain;gain.kind=ChannelEdit::Kind::setFader;
    gain.id=backing;gain.value=.5f;
    settings.push_back(gain);
    ChannelEdit trim;trim.kind=ChannelEdit::Kind::setInputGain;
    trim.id=backing;trim.value=2.f;
    settings.push_back(trim);
    ChannelEdit pan;pan.kind=ChannelEdit::Kind::setPan;
    pan.id=backing;pan.value=-.2f;
    settings.push_back(pan);
    ChannelEdit mute;mute.kind=ChannelEdit::Kind::setMute;
    mute.id=backing;mute.enabled=true;
    settings.push_back(mute);
    ChannelEdit solo;solo.kind=ChannelEdit::Kind::setSolo;
    solo.id=backing;solo.enabled=true;
    settings.push_back(solo);
    ChannelEdit fx;fx.kind=ChannelEdit::Kind::addInsertReference;
    fx.id=backing;fx.text="armix.builtin.channel-compressor.v1";
    settings.push_back(fx);
    valid(logical.edit(logical.revision(),settings).accepted());
    // A saved FX metadata adjustment must update document revision without
    // touching the underlying DSP fader, pan or ChannelId routing.
    ChannelEdit meta;
    meta.kind=ChannelEdit::Kind::touchDocumentRevision;
    meta.id=backing;
    const auto beforeMeta=logical.revision();
    const auto beforeGain=logical.roster().find(backing)->faderLinear;
    const auto beforePan=logical.roster().find(backing)->pan;
    valid(logical.edit(beforeMeta,std::span<const ChannelEdit>{&meta,1}).accepted());
    valid(logical.revision()==beforeMeta+1);
    valid(logical.roster().find(backing)->faderLinear==beforeGain);
    valid(logical.roster().find(backing)->pan==beforePan);
    valid(!logical.edit(beforeMeta,std::span<const ChannelEdit>{&meta,1}).accepted());
    DeviceIndependentMixerSession restored;
    valid(restored.restore(logical.roster()));
    valid(restored.revision()==logical.revision());
    valid(restored.mainId()==stableMain);
    const auto* row=restored.roster().find(backing);
    valid(row && row->format==ProcessingFormat::mono &&
          std::abs(row->faderLinear-.5f)<1.e-6f &&
          std::abs(row->pan+.2f)<1.e-6f && row->inputGainLinear==2.f &&
          row->mute && row->solo &&
          row->insertCatalogIds.size()==1 &&
          row->insertCatalogIds.front()=="armix.builtin.channel-compressor.v1");

    // 7) Removing a BUS reconnects its exclusive routes to MAIN.
    valid(restored.removeBus(restored.revision(),busId).accepted());
    valid(!restored.roster().find(busId));
    const auto* rewired=restored.roster().find(backing);
    valid(rewired && rewired->sends.size()==1 &&
          rewired->sends.front().destination==stableMain &&
          rewired->sends.front().primaryOutput);

    // 8) Delete track removes ONLY that stable ChannelId and its wires.
    valid(restored.removeInput(restored.revision(),backing).accepted());
    valid(!restored.roster().find(backing));
    valid(restored.mainId()==stableMain);
    // New FX Return is one logical transaction, not an empty dry bus.
    const auto beforeReturn=restored.revision();
    auto fxReturn=restored.createReverbReturn(beforeReturn,"Room Return");
    valid(fxReturn.accepted() && fxReturn.createdIds.size()==1);
    const auto returnId=fxReturn.createdIds.front();
    const auto* wet=restored.roster().find(returnId);
    valid(wet&&wet->role==ChannelRole::fxReturn&&wet->insertCatalogIds.size()==1&&
          wet->insertCatalogIds[0]=="armix.builtin.vocal-reverb-return.v1"&&
          wet->sends.size()==1&&wet->sends.front().destination==stableMain&&wet->sends.front().primaryOutput);
    const auto afterReturn=restored.revision();
    valid(!restored.createReverbReturn(beforeReturn,"Stale").accepted()&&restored.revision()==afterReturn);
    DeviceIndependentMixerSession recovered;
    valid(recovered.restore(restored.roster()));
    valid(recovered.roster().find(returnId)->insertCatalogIds==wet->insertCatalogIds);
    std::cout<<"Device-independent logical mixer: 10 scenarios PASS\n";
}
