// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <BinaryData.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace armix::browser {
// Local rendering of the official site/index.html hero, using its original
// brand and console photo. No WebView, navigation, scripts, or remote assets.
inline void paintBrowserLanding(juce::Graphics& g,juce::Rectangle<int> area,
                                const juce::String& status) {
    if(area.isEmpty())return;
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1b2633),0.f,0.f,
        juce::Colour(0xff0c0d10),float(area.getWidth())*.55f,float(area.getHeight()),false));
    g.fillRect(area);
    const int margin=juce::jlimit(10,34,area.getWidth()/22);
    auto content=area.reduced(margin,juce::jlimit(8,24,area.getHeight()/18));
    if(content.isEmpty())return;
    auto header=content.removeFromTop(juce::jmin(34,content.getHeight()));
    static const auto brand=juce::ImageCache::getFromMemory(BinaryData::arsonmix256_png,
                                                           BinaryData::arsonmix256_pngSize);
    auto badge=header.removeFromLeft(30).withSizeKeepingCentre(28,28);
    g.setOpacity(1.f);
    if(brand.isValid())g.drawImage(brand,badge.toFloat(),juce::RectanglePlacement::centred);
    header.removeFromLeft(8);
    g.setColour(juce::Colour(0xfff3f7fb));g.setFont(juce::FontOptions(18.f,juce::Font::bold));
    g.drawFittedText("ArSonMix",header,juce::Justification::centredLeft,1);
    auto footer=content.removeFromBottom(juce::jmin(33,content.getHeight()));
    g.setColour(juce::Colour(0xff8ddde7));g.setFont(juce::FontOptions(12.f));
    g.drawFittedText(status,footer,juce::Justification::centredLeft,2);
    if(content.getHeight()<30)return;
    content.removeFromTop(juce::jmin(18,content.getHeight()/12));
    const bool wide=content.getWidth()>=710&&content.getHeight()>=210;
    auto hero=wide?content.removeFromLeft(content.getWidth()*42/100):content.removeFromTop(
        juce::jmin(content.getHeight(),juce::jlimit(62,150,content.getHeight()*42/100)));
    if(wide)content.removeFromLeft(22);
    const float headline=float(juce::jlimit(17,wide?43:34,hero.getWidth()/14));
    g.setFont(juce::FontOptions(headline,juce::Font::bold));
    g.setColour(juce::Colour(0xfff4f7fb));
    g.drawFittedText("Your live sound.",hero.removeFromTop(juce::jmin(int(headline*1.2f),hero.getHeight())),
                     juce::Justification::centredLeft,1);
    g.setColour(juce::Colour(0xff8de5f4));
    g.drawFittedText("Under your control.",hero.removeFromTop(juce::jmin(int(headline*1.2f),hero.getHeight())),
                     juce::Justification::centredLeft,1);
    g.setColour(juce::Colour(0xffb9c6d0));g.setFont(juce::FontOptions(13.f));
    g.drawFittedText("Mix your voice, music and instruments for karaoke, live vocals and streaming.",
                     hero,juce::Justification::centredLeft,2);
    if(content.getHeight()<30||content.getWidth()<30)return;
    static const auto console=juce::ImageCache::getFromMemory(BinaryData::consoleoverview960_jpg,
                                                             BinaryData::consoleoverview960_jpgSize);
    if(console.isValid()){
        auto photo=juce::RectanglePlacement(juce::RectanglePlacement::centred).appliedTo(
            console.getBounds().toFloat(),content.reduced(1,4).toFloat());
        g.setColour(juce::Colour(0xff364954));g.drawRect(photo.expanded(1.f),1.f);
        g.setOpacity(1.f);g.drawImage(console,photo,juce::RectanglePlacement::stretchToFit);
    }
}
} // namespace armix::browser
