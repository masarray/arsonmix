// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePanelLook.h"
#include "MixerHardwareArtwork.h"
#include <functional>
#include <utility>

namespace armix::native_mixer {
// Static, lazy-created product identity only. No audio owner, timer, lookup,
// telemetry, download or browser startup. The caller supplies the executable stamp.
class NativeAboutPanel final:public juce::Component{
public:
    static constexpr bool utilityCaption=true;
    static constexpr int windowWidth=468,windowHeight=286;
    NativeAboutPanel(const HardwareArtwork& artwork,juce::String version,
                     juce::String source,juce::String information):
        art(artwork),buildInfo(std::move(information)),
        logo(juce::ImageCache::getFromMemory(NativeMixerArtworkBinary::arsonmix_128_png,
                                              NativeMixerArtworkBinary::arsonmix_128_pngSize)){
        setOpaque(true);setWantsKeyboardFocus(true);
        prepare(brand,"ArSonMiX",30.f,true,0xffeef8fa);
        prepare(tagline,"Digital Mixer",14.f,false,0xffb9cbd1);
        prepare(versionLabel,version.isNotEmpty()?version:juce::String("Version unavailable"),18.f,true,0xff8ce9db);
        versionLabel.setComponentID("about.version");
        prepare(buildLabel,source.isNotEmpty()&&source!="unavailable"?
                    "Build "+source.substring(0,12):juce::String("Build source unavailable"),12.f,false,0xffd2e0e4);
        buildLabel.setComponentID("about.build");
        prepare(credit,"SonKuPik  |  Free & open source  |  GNU AGPL v3",11.f,false,0xffafc0c7);
        for(auto* b:{&copy,&website}){
            b->setLookAndFeel(&look);panelRibbonGlass(*b);addAndMakeVisible(*b);
        }
        copy.setComponentID("about.copy");website.setComponentID("about.website");
        copy.setTooltip("Copy the exact version and full source ID");
        copy.onClick=[this]{
            juce::SystemClipboard::copyTextToClipboard(buildInfo);
            copy.setButtonText("Copied");
        };
        website.onClick=[]{juce::URL("https://masarray.github.io/arsonmix/").launchInDefaultBrowser();};
    }
    ~NativeAboutPanel()override{
        copy.setLookAndFeel(nullptr);website.setLookAndFeel(nullptr);
    }
    std::function<void()> onClose;
    void reset(){copy.setButtonText("Copy build information");}
    bool keyPressed(const juce::KeyPress& key)override{
        if(key.getKeyCode()==juce::KeyPress::escapeKey&&onClose){onClose();return true;}
        return false;
    }
    void resized()override{
        auto area=getLocalBounds().reduced(20,15);
        auto buttons=area.removeFromBottom(34);
        website.setBounds(buttons.removeFromLeft(122));
        copy.setBounds(buttons.removeFromRight(192));
        area.removeFromBottom(10);
        auto hero=area.removeFromTop(104);
        logoBounds=hero.removeFromLeft(102).withSizeKeepingCentre(88,88);
        hero.removeFromLeft(12);
        hero=hero.reduced(0,5);
        brand.setBounds(hero.removeFromTop(38));
        tagline.setBounds(hero.removeFromTop(20));
        versionLabel.setBounds(hero.removeFromTop(28));
        buildLabel.setBounds(area.removeFromTop(25));
        credit.setBounds(area.removeFromTop(22));
    }
    void paint(juce::Graphics& g)override{
        art.drawUtilityMetal(g,getLocalBounds());
        if(logo.isValid())g.drawImageWithin(logo,logoBounds.getX(),logoBounds.getY(),
            logoBounds.getWidth(),logoBounds.getHeight(),juce::RectanglePlacement::centred,false);
    }
private:
    const HardwareArtwork& art;
    const juce::String buildInfo;
    juce::Image logo;
    juce::Rectangle<int> logoBounds;
    NativePanelLook look;
    juce::Label brand,tagline,versionLabel,buildLabel,credit;
    juce::TextButton copy{"Copy build information"},website{"Website"};
    void prepare(juce::Label& label,const juce::String& text,float size,bool bold,juce::uint32 colour){
        label.setText(text,juce::dontSendNotification);
        label.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(size,bold));
        label.setColour(juce::Label::textColourId,juce::Colour(colour));
        label.setJustificationType(juce::Justification::centredLeft);
        label.setBorderSize(juce::BorderSize<int>(0));
        label.setMinimumHorizontalScale(.85f);
        addAndMakeVisible(label);
    }
};
}
