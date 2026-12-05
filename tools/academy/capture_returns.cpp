// SPDX-License-Identifier: AGPL-3.0-only
// Genuine component captures from the production wet-only registry.
#include "../../src/NativeBuiltInFx.h"
#include <iostream>
#include <stdexcept>
using namespace armix::builtin_fx;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
static void save(juce::AudioProcessorEditor& ui,const juce::File& path,float scale,int w,int h){
    const auto im=ui.createComponentSnapshot(ui.getLocalBounds(),true,scale);
    require(im.isValid()&&im.getWidth()==w&&im.getHeight()==h,"editor geometry");
    require(im.getPixelAt(16,16)!=im.getPixelAt(w/2,h/2),"blank image");
    auto out=path.createOutputStream();
    require(out&&juce::PNGImageFormat().writeImageToStream(im,*out),"PNG write");
    out->flush();
}
int main(int argc,char** argv){
    try{
        juce::ScopedJuceInitialiser_GUI init;
        require(argc==2,"output directory");
        const auto out=juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
        require(out.createDirectory().wasOk(),"mkdir");
        {
            auto* row=findNativeBuiltInFx(VocalReverbProcessor::wetReturnIdentity);
            require(row&&!row->showInPicker,"legacy reverb return registry");
            auto owner=row->prepare(48000.,128,nullptr,0);
            auto* p=dynamic_cast<VocalReverbProcessor*>(owner.get());
            require(p&&p->wetReturnMode()&&p->bypassToSilence()&&p->desiredSettings().values[0]==1.f,"reverb wet authority");
            std::unique_ptr<juce::AudioProcessorEditor> ui(p->createEditor());
            require(bool(ui),"reverb editor");
            auto* title=dynamic_cast<juce::Label*>(ui->findChildWithID("armix.reverb.title"));
            auto* mix=dynamic_cast<juce::Slider*>(ui->findChildWithID("armix.reverb.param.0"));
            require(title&&title->getText()=="REVERB-SIS RETURN"&&mix&&!mix->isEnabled(),"wet-only editor title/mix");
            save(*ui,out.getChildFile("reverb-sis-return.png"),1.f,1120,430);
            std::cout<<"ACADEMY_RETURN_CAPTURE_PASS reverb-sis-return\n";
        }
        {
            using Delay=vocal_delay::JuceVocalDelayProcessor;
            auto* row=findNativeBuiltInFx(Delay::wetReturnIdentity);
            require(row&&row->showInPicker,"delay return registry");
            auto owner=row->prepare(48000.,128,nullptr,0);
            auto* p=dynamic_cast<Delay*>(owner.get());
            require(p&&p->getName()=="Vocal Delay Return"&&p->bypassToSilence(),"delay wet authority");
            std::unique_ptr<juce::AudioProcessorEditor> ui(p->createEditor());
            require(bool(ui),"delay editor");
            save(*ui,out.getChildFile("vocal-delay-return.png"),2.f,1240,600);
            std::cout<<"ACADEMY_RETURN_CAPTURE_PASS vocal-delay-return\n";
        }
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
