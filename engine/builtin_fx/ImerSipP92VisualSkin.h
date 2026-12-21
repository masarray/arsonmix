// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../src/NativeBuiltInFxBypassOverlay.h"
// Only six approved concert venue photographs; all controls rendered by JUCE.
// The rejected speaker/button/knob PNG kit must never return.
#include <BinaryData.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace armix::builtin_fx {

class ImerSipP92VisualSkin final : public juce::LookAndFeel_V4 {
public:
    // Fixed pixel master matches the 1100x461 logical stage exactly (2x).
    static constexpr int photoWidth=2200;
    static constexpr int photoHeight=922;
    ImerSipP92VisualSkin() {
        // Defer photo decode until paint(): first editor only needs one
        // scene, not six 2200x922 images. Existing ImageCache stays shared.
        setColour(juce::ComboBox::textColourId,juce::Colour(0xffdce8e9));
        setColour(juce::ComboBox::outlineColourId,juce::Colours::transparentBlack);
        setColour(juce::ComboBox::arrowColourId,juce::Colour(0xff55dad0));
        setColour(juce::PopupMenu::backgroundColourId,juce::Colour(0xff202224));
        setColour(juce::PopupMenu::textColourId,juce::Colour(0xffe0edee));
        setColour(juce::PopupMenu::highlightedBackgroundColourId,juce::Colour(0xff214f4b));
        setColour(juce::TextButton::textColourOffId,juce::Colour(0xffeef3f3));
        setColour(juce::TextButton::textColourOnId,juce::Colour(0xffefffff));
    }
    // Explicit native QA can validate all six. Constructor loads none.
    bool ready() const {
        return allValid({&sceneImage(0),&sceneImage(1),&sceneImage(2),
                         &sceneImage(3),&sceneImage(4),&sceneImage(5)});
    }
    bool hasScenes() const { return ready(); }
    std::size_t residentVenueCount() const noexcept {
        return static_cast<std::size_t>(std::count_if(
            sceneImages_.begin(),sceneImages_.end(),
            [](const juce::Image& photo){return !photo.isNull();}));
    }
    void drawScene(juce::Graphics& g,int presetId) const {
        std::size_t sceneIndex=0;
        switch(presetId){
            case 3: sceneIndex=1; break;
            case 4: sceneIndex=2; break;
            case 5: sceneIndex=3; break;
            case 6: sceneIndex=4; break;
            case 7: sceneIndex=5; break;
            case 8: sceneIndex=0; break; // XL shares Live Concert photo
            default: break; // Custom retains selected photo.
        }
        const auto& art=sceneImage(sceneIndex);
        // Fail closed on an absent/mismatched scene rather than allowing
        // centered 2:1 art to create black matte on either side.
        if(art.isNull() || art.getWidth()!=photoWidth ||
           art.getHeight()!=photoHeight) {
            jassertfalse;
            return;
        }
        // The approved 2x PNG has the exact logical viewport ratio.
        // Centred placement now fills edge-to-edge, without distortion.
        juce::Graphics::ScopedSaveState state(g);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.reduceClipRegion(0,0,1100,461);
        g.setColour(juce::Colour(0xff0e161c));
        g.fillRect(0,0,1100,461);
        g.drawImageWithin(art,0,0,1100,461,
                          juce::RectanglePlacement::centred);
    }
    void drawBypassedVenueOverlay(juce::Graphics& g) const {
        // A strong but restrained mute treatment: the six approved concert
        // photos remain visible, but stage lights and colours recede into
        // charcoal. No new PNGs, image processing, bloom or animation.
        g.setColour(juce::Colour(0xb803060a)); // ~72% near-black charcoal veil
        g.fillRect(0,0,1100,461);

        // One dominant, unmistakable state label. This deliberately has
        // more hierarchy than the original tiny 40px regular typography.
        // Keep the entire word inside the scene safe area on every DPI.
        const auto label=juce::Rectangle<int>(110,153,880,150);
        auto font=juce::Font(juce::FontOptions(76.f,juce::Font::bold));
        font.setExtraKerningFactor(0.055f);
        g.setFont(font);
        g.setColour(juce::Colour(0xb8000307));
        g.drawText("BYPASSED",label.translated(0,4),
                   juce::Justification::centred,false);
        g.setColour(juce::Colour(armix::ui::builtInFxBypassAmber)); // Same accepted-bypass amber as Power
        g.drawText("BYPASSED",label,juce::Justification::centred,false);
    }
    void drawUnavailableVenueOverlay(juce::Graphics& g) const {
        // A retired processor lease is neither FX ON nor an accepted
        // BYPASSED state. Its last concert scene remains a recognisable
        // photograph, but the host readback is explicitly unavailable.
        g.setColour(juce::Colour(0xc003060a));
        g.fillRect(0,0,1100,461);
        auto headline=juce::Font(juce::FontOptions(49.f));
        headline.setExtraKerningFactor(0.035f);
        g.setFont(headline);
        g.setColour(juce::Colour(0xffd0dce1));
        g.drawText("FX UNAVAILABLE",110,166,880,100,
                   juce::Justification::centred,false);
        g.setFont(juce::FontOptions(20.f));
        g.setColour(juce::Colour(0xff87b8bc));
        g.drawText("REOPEN FROM FX RACK",110,267,880,45,
                   juce::Justification::centred,false);
    }
    void drawPanel(juce::Graphics& g) const {
        juce::Graphics::ScopedSaveState state(g);
        g.setOpacity(1.f);
        g.drawImageAt(controlDeck(),0,461);
    }
    void drawLinearSlider(juce::Graphics& g,int x,int y,int width,int height,
                          float sliderPos,float minSliderPos,float maxSliderPos,
                          const juce::Slider::SliderStyle style,
                          juce::Slider& slider) override {
        if(style!=juce::Slider::LinearHorizontal){
            juce::LookAndFeel_V4::drawLinearSlider(g,x,y,width,height,
                sliderPos,minSliderPos,maxSliderPos,style,slider);
            return;
        }
        const float left=float(x+6),right=float(x+width-6);
        const float cy=float(y)+float(height)*.5f;
        const float thumb=std::clamp(sliderPos,left,right);
        g.setColour(juce::Colour(0x555d6263));
        g.fillRoundedRectangle(left-1.f,cy-3.f,right-left+2.f,8.f,4.f);
        g.setColour(juce::Colour(0xff0a0d0e));
        g.fillRoundedRectangle(left,cy-3.f,right-left,6.f,3.f);
        if(thumb>left){
            g.setColour(juce::Colour(0x302dffd4));
            g.fillRoundedRectangle(left,cy-4.f,thumb-left,8.f,4.f);
            g.setColour(juce::Colour(0xff41ece0));
            g.fillRoundedRectangle(left,cy-1.5f,thumb-left,3.f,1.5f);
        }
        g.setColour(juce::Colour(0xb5000000));
        g.fillEllipse(thumb-8.f,cy-5.f,16.f,16.f);
        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xff98a6aa),thumb,cy-7.5f,
            juce::Colour(0xff303438),thumb,cy+7.5f,false));
        g.fillEllipse(thumb-7.5f,cy-7.5f,15.f,15.f);
        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xff1d2124),thumb,cy-6.f,
            juce::Colour(0xff656b6c),thumb,cy+6.f,false));
        g.fillEllipse(thumb-6.f,cy-6.f,12.f,12.f);
        g.setColour(slider.hasKeyboardFocus(false)
            ?juce::Colour(0xffb7ffef):juce::Colour(0xff62ebda));
        g.fillEllipse(thumb-2.f,cy-2.f,4.f,4.f);
    }
    void drawRotarySlider(juce::Graphics& g,int x,int y,int width,int height,
                          float proportion,float start,float end,
                          juce::Slider&) override {
        // Native JUCE satin-metal control. No rejected knob PNG.
        const float size=std::max(8.f,std::min(float(width),float(height))-5.f);
        const float cx=float(x)+float(width)*.5f;
        const float cy=float(y)+float(height)*.5f;
        const float radius=size*.405f;
        const float angle=start+std::clamp(proportion,0.f,1.f)*(end-start);
        const float rail=std::min(radius+6.f,size*.48f);
        juce::Path slot;
        slot.addCentredArc(cx,cy,rail,rail,0.f,start,end,true);
        g.setColour(juce::Colour(0xff0b0c0e));
        g.strokePath(slot,juce::PathStrokeType(4.f));
        juce::Path arc;
        arc.addCentredArc(cx,cy,rail,rail,0.f,start,angle,true);
        g.setColour(juce::Colour(0x53b97eff));
        g.strokePath(arc,juce::PathStrokeType(6.f));
        g.setColour(juce::Colour(0xffd7adff));
        g.strokePath(arc,juce::PathStrokeType(2.6f));

        // Stationary cap and contact shadow: only the value arc and index move.
        g.setColour(juce::Colour(0xb5000000));
        g.fillEllipse(cx-radius-1.f,cy-radius+2.f,2.f*radius+2.f,2.f*radius+3.f);
        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xff9da3a4),cx,cy-radius,
            juce::Colour(0xff1a1b1e),cx,cy+radius,false));
        g.fillEllipse(cx-radius,cy-radius,2.f*radius,2.f*radius);
        const float inner=radius*.86f;
        juce::ColourGradient satin(juce::Colour(0xff6f7778),cx-inner*.35f,cy-inner,
            juce::Colour(0xff181a1d),cx+inner*.35f,cy+inner,false);
        satin.addColour(.42,juce::Colour(0xff2f3336));
        satin.addColour(.55,juce::Colour(0xff4d5255));
        g.setGradientFill(satin);
        g.fillEllipse(cx-inner,cy-inner,2.f*inner,2.f*inner);
        const float pointer=radius*.74f;
        g.setColour(juce::Colour(0xfff0f7f8));
        g.drawLine(cx+std::sin(angle)*pointer*.49f,
                   cy-std::cos(angle)*pointer*.49f,
                   cx+std::sin(angle)*pointer,
                   cy-std::cos(angle)*pointer,2.4f);
    }
    void drawComboBox(juce::Graphics& g,int width,int height,bool,
                      int,int,int,int,juce::ComboBox&) override {
        const auto bounds=juce::Rectangle<float>(.5f,.5f,
              float(width)-1.f,float(height)-1.f);
        g.setColour(juce::Colour(0x506d7577));
        g.fillRoundedRectangle(bounds.translated(0.f,1.f),4.f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff101214),0.f,0.f,
            juce::Colour(0xff282b2d),0.f,float(height),false));
        g.fillRoundedRectangle(bounds,4.f);
        juce::Path arrow;
        const float cx=float(width)-16.f,cy=float(height)*.52f;
        arrow.startNewSubPath(cx-4.f,cy-2.f);
        arrow.lineTo(cx,cy+2.f);
        arrow.lineTo(cx+4.f,cy-2.f);
        g.setColour(juce::Colour(0xff73c5c1));
        g.strokePath(arrow,juce::PathStrokeType(1.4f));
    }
    void drawButtonBackground(juce::Graphics& g,juce::Button& button,
                              const juce::Colour&,bool hover,bool down) override {
        const auto r=juce::Rectangle<float>(.5f,.5f,
                   float(button.getWidth()-1),float(button.getHeight()-1));
        const auto background=!button.isEnabled()?juce::Colour(0xff18252b):
            down?juce::Colour(0xff28505a):
            hover?juce::Colour(0xff29404b):juce::Colour(0xff203039);
        g.setColour(background);
        g.fillRoundedRectangle(r,5.f);
        g.setColour(button.isEnabled()
            ?juce::Colour(hover?0xff6fa6aa:0xff455963)
            :juce::Colour(0xff34454b));
        g.drawRoundedRectangle(r,5.f,1.f);
    }
private:
    static const juce::Image& controlDeck() {
        // Shared static finish: no generated texture or blur in a live repaint.
        static const auto deck=[] {
            juce::Image image(juce::Image::RGB,1100,219,true);
            juce::Graphics g(image);
            juce::ColourGradient metal(juce::Colour(0xff202224),0.f,0.f,
                juce::Colour(0xff191a1c),0.f,219.f,false);
            metal.addColour(.15,juce::Colour(0xff3a3c3e));
            metal.addColour(.38,juce::Colour(0xff2b2d2f));
            metal.addColour(.90,juce::Colour(0xff242527));
            g.setGradientFill(metal);
            g.fillRect(0,0,1100,219);
            for(int row=9;row<215;++row) {
                const auto grain=static_cast<unsigned>(row*137+row*row*71);
                g.setColour(((grain&8u)!=0u?juce::Colours::white:juce::Colours::black)
                    .withAlpha(float(1u+(grain&3u))/255.f));
                g.fillRect(0,row,1100,1);
            }
            // The stage glass sits behind this machined lip; no box outlines.
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0b0c0e),0.f,0.f,
                juce::Colour(0x00696d6e),0.f,8.f,false));
            g.fillRect(0,0,1100,8);
            g.setColour(juce::Colour(0x666a7071));
            g.fillRect(0,8,1100,1);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0x00101518),0.f,205.f,
                juce::Colour(0x9b090a0c),0.f,219.f,false));
            g.fillRect(0,205,1100,14);
            return image;
        }();
        return deck;
    }
    static bool allValid(std::initializer_list<const juce::Image*> images) noexcept {
        for(const auto* image:images)
            if(image->isNull() || image->getWidth()!=photoWidth ||
               image->getHeight()!=photoHeight) return false;
        return true;
    }
    static juce::Image load(const void* bytes,int size) {
        return juce::ImageCache::getFromMemory(bytes,size);
    }
    // Acquired on JUCE message thread only, never from PCM callback.
    // Index maps approved seven presets onto six immutable photos.
    const juce::Image& sceneImage(std::size_t index) const {
        jassert(index<sceneImages_.size());
        auto& image=sceneImages_[index];
        if(!image.isNull())return image;
        switch(index) {
            case 0: image=load(BinaryData::scene_live_concert_png,BinaryData::scene_live_concert_pngSize);break;
            case 1: image=load(BinaryData::scene_royal_concert_hall_png,BinaryData::scene_royal_concert_hall_pngSize);break;
            case 2: image=load(BinaryData::scene_arena_thunder_png,BinaryData::scene_arena_thunder_pngSize);break;
            case 3: image=load(BinaryData::scene_front_row_power_png,BinaryData::scene_front_row_power_pngSize);break;
            case 4: image=load(BinaryData::scene_symphonic_palace_png,BinaryData::scene_symphonic_palace_pngSize);break;
            case 5: image=load(BinaryData::scene_velvet_cinema_png,BinaryData::scene_velvet_cinema_pngSize);break;
            default: jassertfalse; break;
        }
        return image;
    }
    mutable std::array<juce::Image,6> sceneImages_{};
};
} // namespace armix::builtin_fx
