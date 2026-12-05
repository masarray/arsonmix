// SPDX-License-Identifier: AGPL-3.0-only
// Real shipped .smix input, canonical session codec and durable local MIDI IO.
// No PCM, JUCE audio modules, physical device or vendor instance required.
#include "../src/NativeMixerSessionStore.h"
#include <cassert>
#include <iostream>
int main(int argc,char** argv){
    using namespace armix::midi;
    using namespace armix::session;
    assert(argc==2);
    MixerSessionDocument doc;
    std::vector<armix::shows::BinaryState> states;
    assert(NativeMixerSessionStore::readFile(juce::File(juce::String(argv[1])),doc,states).isEmpty());
    assert(doc.logicalOnly&&states.empty()&&doc.midiMappings.isVoid());
    const auto home=juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("armix-midi-smix","",false);
    assert(home.createDirectory().wasOk());
    DeviceIdentity device{"Test controller","fixture:portable"};
    StoreJob job{home,doc.id,1,{},Registry{},Identities{}};
    const auto binding=deviceBinding(device);job.identities.emplace(binding,device);
    assert(job.rows.upsert({1,{binding,0,48,Family::note},{1,1,Param::fxSlotBypass,42}})==Edit::ok);
    FxIdentity identity;assert(FxIdentity::assign(identity.parameter,"17")&&FxIdentity::assign(identity.catalog,"fixture:vst3"));
    assert(job.rows.upsert({2,{binding,0,7,Family::cc},{1,1,Param::fxParameter,42,false,0,0,identity},Mode::relativeTwosComplement,{20,80,true}})==Edit::ok);
    ShowIdentity show{};assert(FxIdentity::assign(show,"12345678-1234-4234-8234-123456789abc"));
    Target showTarget{1,1,Param::showRecall};showTarget.show=show;
    assert(job.rows.upsert({3,{binding,0,49,Family::note},showTarget})==Edit::ok);
    Target selectedTarget{1,1,Param::fader};selectedTarget.selected=true;
    assert(job.rows.upsert({4,{binding,0,10,Family::cc},selectedTarget})==Edit::ok);
    job.ticket=MappingTicket{1,1,1,0};MappingStore disk;
    assert(disk.execute(job).ok);
    assert(MappingStore::portableSnapshot(home,doc.id,doc.midiMappings));
    assert(doc.midiMappings.isObject());
    const auto file=home.getChildFile("mapped.smix");
    assert(NativeMixerSessionStore::writeFile(file,doc,states).isEmpty());
    MixerSessionDocument reopened;std::vector<armix::shows::BinaryState> readback;
    assert(NativeMixerSessionStore::readFile(file,reopened,readback).isEmpty());
    assert(readback.empty()&&reopened.id==doc.id);
    assert(juce::JSON::toString(doc.midiMappings,false)==juce::JSON::toString(reopened.midiMappings,false));
    const auto imported=disk.execute(StoreJob{home.getChildFile("new-machine"),reopened.id,2,{},Registry{},Identities{},reopened.midiMappings});
    assert(imported.ok&&!imported.autoReconnect&&imported.rows.entries().size()==4);
    assert(imported.rows.entries().front().target.insert==42);
    const auto& fx=imported.rows.entries()[1];assert(fx.target.fx==identity&&fx.target.session==2&&fx.response.inverted&&fx.response.low==20&&fx.mode==Mode::relativeTwosComplement);
    assert(imported.rows.entries()[2].target.show==show&&imported.rows.entries()[2].target.param==Param::showRecall);
    assert(imported.rows.entries().back().target.selected);
    auto malformed=juce::JSON::parse(Codec::encode(reopened));
    malformed.getProperty("midiMappings",{}).getDynamicObject()->setProperty("session","wrong-session");
    assert(!Codec::decode(juce::JSON::toString(malformed,false),reopened));
    assert(home.deleteRecursively());
    std::cout<<"Portable MIDI actual .smix write/read, identity, import and trust contracts PASS\n";
}
