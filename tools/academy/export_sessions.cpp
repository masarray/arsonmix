// SPDX-License-Identifier: AGPL-3.0-only
// Export device-independent educational projects via the actual .smix store.
#include "../../src/NativeLogicalMixerWorkspace.h"
#include "../../src/NativeMixerSessionStore.h"
#include <iostream>
#include <stdexcept>
using namespace armix::session;
static void require(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
static juce::var object(){return juce::var(new juce::DynamicObject());}
static void set(juce::var& x,const char* key,const juce::var& value){x.getDynamicObject()->setProperty(key,value);}
static void command(NativeLogicalMixerWorkspace& w,const char* op,const char* id,juce::var payload,juce::var value={}){
    auto x=object();set(x,"operation",op);set(x,"channelId",id);set(x,"workspaceToken",w.workspaceToken());
    set(x,"baseRevision",juce::String(std::to_string(w.revision())));set(x,"payload",payload);set(x,"value",value);
    auto ack=w.apply(x);if(!ack.accepted)throw std::runtime_error(ack.error.toStdString());
}
static void rename(NativeLogicalMixerWorkspace& w,const char* id,const char* name){
    auto p=object();set(p,"name",name);command(w,"RENAME_CHANNEL",id,p);
}
static void make(const juce::File& out,bool fx){
    NativeLogicalMixerWorkspace w;
    rename(w,"1","Vocal");rename(w,"2","Backing");
    if(fx){auto p=object();set(p,"catalogId","armix.builtin.channel-compressor.v1");command(w,"ADD_FX_REFERENCE","1",p);}
    auto doc=w.document();doc.masterMute=true;doc.masterGain=.15f;doc.resumeMain=false;
    require(doc.logicalOnly&&doc.request.physicalInputs==0&&doc.outputs.activeOutputChannels==0&&doc.binding.backend.isEmpty(),"not offline");
    require(NativeMixerSessionStore::writeFile(out,doc,w.states()).isEmpty(),"writeFile rejected");
    MixerSessionDocument restored;std::vector<armix::shows::BinaryState> states;
    require(NativeMixerSessionStore::readFile(out,restored,states).isEmpty(),"readFile rejected");
    require(restored.logicalOnly&&restored.masterMute&&restored.binding.playback.isEmpty()&&restored.outputs.activeOutputChannels==0&&restored.request.sources.empty()&&states.empty(),"unsafe restore");
    NativeLogicalMixerWorkspace reopen;require(reopen.load(restored,states),"workspace reload");
    auto row=reopen.document().roster.find({1});require(row&&row->name=="Vocal","rename lost");
    require(row->insertCatalogIds.size()==(fx?1u:0u),"FX reference lost");
    auto backing=reopen.document().roster.find({2});require(backing&&backing->name=="Backing","backing lost");
    require(!static_cast<bool>(reopen.snapshot().getProperty("outputArmed",true)),"armed output");
    std::cout<<"ACADEMY_SESSION_ROUNDTRIP_PASS "<<out.getFileName()<<"\n";
}
int main(int argc,char** argv){
    try{require(argc==2,"output directory");const auto out=juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
        require(out.createDirectory().wasOk(),"output directory");make(out.getChildFile("first-mix.smix"),false);make(out.getChildFile("vocal-compressor.smix"),true);
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
