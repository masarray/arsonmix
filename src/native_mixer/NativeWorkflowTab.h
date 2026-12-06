// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "NativeMixerArtworkBinary.h"
#include <array>

namespace armix::native_mixer {
class NativeWorkflowTab final : public juce::Button {
public:
    enum class Workflow : std::size_t { mixer, player, fx, routing, scenes, audioIo };
    static constexpr int svgWidth=126,svgHeight=32,overlap=22,designAdvance=svgWidth-overlap;
    NativeWorkflowTab(const char* title,Workflow workflow)
        :juce::Button(title),workflow_(workflow){setTitle(title);setWantsKeyboardFocus(true);setToggleable(true);}

    // The host composes the SVG layers in Figma's stacking order. Hit
    // targets remain disjoint, so an overhanging bevel is never a second control.
    juce::Rectangle<int> faceBounds()const{return getBounds().withWidth(getWidth()+overlap);}
    bool hasArtwork()const{return face(false)!=nullptr&&face(true)!=nullptr;}
    void paintFace(juce::Graphics& g)const{
        const auto bounds=faceBounds();
        if(auto* art=face(getToggleState());art&&bounds.getWidth()>overlap)
            art->draw(g,1.f,juce::AffineTransform::scale(float(bounds.getWidth())/svgWidth,
                float(bounds.getHeight())/svgHeight).translated(float(bounds.getX()),float(bounds.getY())));
    }
private:
    const Workflow workflow_;
    const juce::Drawable* face(bool active)const{
        static const auto artwork=[]{
            constexpr std::array<const char*,12> names{"mixer_idle_svg","mixer_active_svg",
                "player_idle_svg","player_active_svg","fx_idle_svg","fx_active_svg",
                "routing_idle_svg","routing_active_svg","scenes_idle_svg","scenes_active_svg",
                "audio_io_idle_svg","audio_io_active_svg"};
            std::array<std::unique_ptr<juce::Drawable>,names.size()> layers;
            for(std::size_t i=0;i<names.size();++i){
                int size=0;
                if(const auto* bytes=NativeMixerArtworkBinary::getNamedResource(names[i],size);bytes&&size>0)
                    if(auto xml=juce::parseXML(juce::String::fromUTF8(bytes,size)))
                        layers[i]=juce::Drawable::createFromSVG(*xml);
            }
            return layers;
        }();
        return artwork[2*static_cast<std::size_t>(workflow_)+(active?1:0)].get();
    }
    void paintButton(juce::Graphics& g,bool hover,bool down)override{
        const bool selected=getToggleState();
        const auto bounds=getLocalBounds();
        if(hasKeyboardFocus(false)){
            const auto centre=bounds.toFloat().getCentre();
            const auto light=juce::Colour(0x326ee6fc);
            g.setGradientFill(juce::ColourGradient(light,centre,light.withAlpha(0.f),
                centre.translated(27.f,0.f),true));
            g.fillEllipse(bounds.toFloat().reduced(5.f,3.f));
        }
        g.setFont(juce::FontOptions(12.f));
        g.setColour(juce::Colour(selected||hover||down?0xffeefaff:0xffe0ecf2));
        g.drawFittedText(getButtonText(),bounds.reduced(4,0),juce::Justification::centred,1,.83f);
    }
};
}
