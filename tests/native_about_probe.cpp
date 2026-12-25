// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeAuxiliaryWindow.h"
#include "NativeAboutPanel.h"
#include <iostream>
#include <cstdlib>

using namespace armix::native_mixer;
static void check(bool ok,const char* what){
    if(!ok){std::cerr<<"FAIL: "<<what<<'\n';std::exit(1);}
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    juce::Component owner;
    owner.setBounds(15,15,768,680);
    owner.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    owner.setVisible(true);
    HardwareArtwork art;
    const juce::String source="0123456789abcdef0123456789abcdef01234567";
    NativeAuxiliaryWindow<NativeAboutPanel> about(owner,"About ArSonMix",
        NativeAboutPanel::windowWidth,NativeAboutPanel::windowHeight,art,
        juce::String("v0.5.0-beta.13"),source,juce::String("ArSonMix v0.5.0-beta.13\nBuild source: ")+source);
    about.setResizable(false,false);
    about.panel.onClose=[&]{about.hide();};
    check(about.present()&&about.ready(),"About opens a real owned modeless peer without audio");
    auto* version=dynamic_cast<juce::Label*>(about.panel.findChildWithID("about.version"));
    auto* build=dynamic_cast<juce::Label*>(about.panel.findChildWithID("about.build"));
    auto* copy=dynamic_cast<juce::Button*>(about.panel.findChildWithID("about.copy"));
    auto* website=dynamic_cast<juce::Button*>(about.panel.findChildWithID("about.website"));
    check(version&&build&&copy&&website&&version->getText()=="v0.5.0-beta.13"&&
          build->getText()=="Build 0123456789ab","About renders the supplied exact identity");
    const auto children=about.panel.getChildren();
    for(auto* first:children){
        check(first->isVisible()&&!first->getBounds().isEmpty()&&
              about.panel.getLocalBounds().contains(first->getBounds()),"About controls stay inside panel");
        for(auto* second:children)if(first!=second)
            check(!first->getBounds().intersects(second->getBounds()),"About labels and buttons never collide");
    }
    check(about.getCloseButton()&&about.getCloseButton()->isEnabled(),"About close uses shared peer caption");
    const auto raster=about.createComponentSnapshot(about.getLocalBounds(),true,1.f);
    check(raster.isValid(),"About native window raster");
    if(argc>1){
        const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));
        check(!file.exists()||file.deleteFile(),"replace About window raster");
        juce::FileOutputStream out(file);
        check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(raster,out),"capture native About window");
    }
    auto* peer=about.getPeer();
    check(about.panel.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey))&&!about.ready(),"Escape closes About only");
    check(about.present()&&about.getPeer()==peer,"About reuses the same peer on reopen");
    about.closeButtonPressed();check(!about.ready(),"About close hides without touching mixer");
    check(owner.isShowing(),"owner stays visible");
    std::cout<<"NATIVE_ABOUT_OWNED_WINDOW_PASS\n";
    return 0;
}
