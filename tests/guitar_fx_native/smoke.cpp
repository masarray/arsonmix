// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/GuitarRigFieldQualification.h"
int main(int argc,char** argv){
 juce::ScopedJuceInitialiser_GUI gui;
 try{if(argc!=2)return 2;armix::builtin_fx::Forge65RuntimeProbe::run(juce::File(juce::String::fromUTF8(argv[1])));std::cout<<"FORGE65_NATIVE_PASS\n";return 0;}
 catch(const std::exception& ex){std::cerr<<ex.what()<<'\n';return 1;}
}
