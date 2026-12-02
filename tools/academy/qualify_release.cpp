// SPDX-License-Identifier: AGPL-3.0-only
// Read the exact published .smix bytes with the release-tag native codec.
#include "../../src/NativeLogicalMixerWorkspace.h"
#include "../../src/NativeMixerSessionStore.h"
#include <iostream>
#include <stdexcept>
using namespace armix::session;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){
    try{
        require(argc==2,"sample dir");
        const auto dir=juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
        for(const char* name:{"first-mix.smix","vocal-compressor.smix"}){
            MixerSessionDocument doc;std::vector<armix::shows::BinaryState> states;
            const auto error=NativeMixerSessionStore::readFile(dir.getChildFile(name),doc,states);
            if(error.isNotEmpty())throw std::runtime_error(error.toStdString());
            require(doc.logicalOnly&&doc.masterMute&&doc.binding.playback.isEmpty()&&doc.binding.capture.isEmpty()&&doc.outputs.activeOutputChannels==0&&doc.request.sources.empty()&&states.empty(),"unsafe sample");
            NativeLogicalMixerWorkspace w;require(w.load(doc,states),"workspace reopen");
            const auto* vocal=w.document().roster.find({1});const auto* backing=w.document().roster.find({2});
            require(vocal&&vocal->name=="Vocal"&&backing&&backing->name=="Backing","names");
            require(vocal->insertCatalogIds.size()==(std::string(name)=="vocal-compressor.smix"?1u:0u),"insert");
            require(!static_cast<bool>(w.snapshot().getProperty("outputArmed",true)),"armed");
            std::cout<<"ACADEMY_RELEASE_READ_PASS "<<name<<"\n";
        }
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
