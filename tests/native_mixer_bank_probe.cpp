// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeMixerBank.h"
#include <iostream>
#include <cstdlib>
using namespace armix::native_mixer;
static void check(bool ok,const char* message){if(!ok){std::cerr<<message<<"\n";std::exit(1);}}
int runBankProbe(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    const auto snapshot=juce::JSON::parse(R"JSON({"schemaVersion":6,"workspaceGeneration":"4","device":{"epoch":"91"},"graph":{"revision":"25","rosterRevision":"9","mainChannelId":"18446744073709551615","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["SET_FADER","SET_MUTE","SET_SOLO","SET_PAN","SET_INPUT_GAIN","SET_WIRE_GAIN"]},"channels":[{"id":"9007199254740993","name":"Host","role":"INPUT","processingFormat":"MONO","primaryOutId":"18446744073709551615","source":{"label":"Input 1"},"controls":{"faderDb":0,"pan":0,"mute":false,"solo":false,"inputGainDb":0},"inserts":[{"name":"Parametric EQ"}]},{"id":"12","name":"Music","role":"INPUT","processingFormat":"STEREO","primaryOutId":"18446744073709551615","controls":{"faderDb":-6,"pan":0,"mute":false,"solo":false},"inserts":[]},{"id":"18446744073709551615","name":"Master","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[{"edgeId":"9223372036854775808","from":"9007199254740993","to":"12","gainLinear":1,"enabled":true,"primaryOutput":false}]},"telemetry":{"channelMeterGraphRevision":"25","channelMeterRmsPeak":{"9007199254740993":{"peakL":0.5,"peakR":0.5}}}})JSON");
    auto p=MixerProjection::read(snapshot);check(p.has_value(),"canonical fixture");
    check(p->main==UINT64_MAX&&p->channels[0].id==9007199254740993ULL,"uint64 identity");
    check(std::abs(p->channels[0].peakL+6.0206f)<.001f,"linear meter conversion");
    MixerIntentGate gate;auto r=gate.begin(*p,p->channels[0].id,"SET_FADER",-3.,1);
    check(r.isObject()&&r.getProperty("targetChannelId","").toString()=="9007199254740993","exact intent identity");
    check(!gate.begin(*p,p->main,"SET_FADER",0.,1).isObject(),"pending fenced");
    auto ack=std::make_unique<juce::DynamicObject>();ack->setProperty("requestId",r.getProperty("requestId",{}));ack->setProperty("status","ACCEPTED");ack->setProperty("deviceEpoch","91");ack->setProperty("graphRevision","25");ack->setProperty("rosterRevision","9");
    check(gate.acceptAck(juce::var(ack.release()))&&gate.pending.has_value(),"ack is not readback");
    gate.observe(*p,2);check(gate.pending.has_value(),"wrong value cannot complete");p->channels[0].db=-3;gate.observe(*p,3);check(!gate.pending,"later readback completes");
    check(!gate.begin(*p,p->main,"SET_FADER",0.,4).isObject(),"MAIN unsupported fenced");
    check(gate.begin(*p,p->channels[0].id,"SET_WIRE_GAIN",-6.,4,p->edges[0].id).isObject(),"SOF edge intent");
    p->epoch++;gate.observe(*p,5);check(!gate.pending,"epoch fence");
    NativeMixerBank bank;bank.setBounds(0,0,626,866);bank.acceptSnapshot(snapshot);
    check(bank.visibleStrips()==3,"bank and MAIN");
    if(argc>1){
        auto image=bank.createComponentSnapshot(bank.getLocalBounds(),true,1.f);
        auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));
        check(!file.exists()||file.deleteFile(),"stale render");
        juce::FileOutputStream stream(file);check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"bank render");
    }
    bank.setFold({false,false,true,ProcessingView::gain},false);
    bank.acceptSnapshot({});check(bank.visibleStrips()==0,"invalid projection fails closed");
    std::cout<<"PASS: native bank, canonical uint64 snapshot/intent, amplitude meter, ACK/readback and epoch fencing\n";
    return 0;
}
