// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace armix::native_mixer {
// Double-rim security crest based on the 22 Dec owner reference. Green
// check is only shown for acknowledged active network protection.
struct BrowserShieldsChrome final:juce::LookAndFeel_V4 {
    static std::unique_ptr<juce::Drawable> createIcon(bool active){
        static constexpr const char* on=R"SHIELD(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24"><path d="M12 1.3C8.7 3.5 5.3 4.8 1.8 5.7v7.1c0 5.3 4.2 9.1 10.2 10.7 6-1.6 10.2-5.4 10.2-10.7V5.7C18.7 4.8 15.3 3.5 12 1.3Z" fill="#11191c" stroke="#29F960" stroke-width="1.25" stroke-linejoin="round"/><path d="M12 4.5C9.4 6 6.9 7 4.8 7.6v5.1c0 3.9 3 6.8 7.2 8.1 4.2-1.3 7.2-4.2 7.2-8.1V7.6C17.1 7 14.6 6 12 4.5Z" fill="none" stroke="#A3EBF5" stroke-width="1.15" stroke-linejoin="round"/><path d="M7.8 12.4l2.8 2.8 5.7-6" fill="none" stroke="#29F960" stroke-width="2.35" stroke-linecap="round" stroke-linejoin="round"/></svg>)SHIELD";
        static constexpr const char* off=R"SHIELD(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24"><path d="M12 1.3C8.7 3.5 5.3 4.8 1.8 5.7v7.1c0 5.3 4.2 9.1 10.2 10.7 6-1.6 10.2-5.4 10.2-10.7V5.7C18.7 4.8 15.3 3.5 12 1.3Z" fill="#11191c" stroke="#859397" stroke-width="1.25" stroke-linejoin="round"/><path d="M12 4.5C9.4 6 6.9 7 4.8 7.6v5.1c0 3.9 3 6.8 7.2 8.1 4.2-1.3 7.2-4.2 7.2-8.1V7.6C17.1 7 14.6 6 12 4.5Z" fill="none" stroke="#59656A" stroke-width="1.15" stroke-linejoin="round"/></svg>)SHIELD";
        if(auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(active?on:off)))
            return juce::Drawable::createFromSVG(*xml);
        return {};
    }
    void drawCallOutBoxBackground(juce::CallOutBox& box,juce::Graphics& g,const juce::Path& path,juce::Image& cache)override{
        if(cache.isNull()){
            cache=juce::Image(juce::Image::ARGB,box.getWidth(),box.getHeight(),true);
            juce::Graphics shadow(cache);
            juce::DropShadow(juce::Colours::black.withAlpha(.45f),8,{0,3}).drawForPath(shadow,path);
            // Cached soft cyan under-glow: no per-refresh blur or GPU effects.
            shadow.setColour(juce::Colour(0xff36dcff).withAlpha(.045f));
            shadow.strokePath(path,juce::PathStrokeType(8.f));
            shadow.setColour(juce::Colour(0xff36dcff).withAlpha(.09f));
            shadow.strokePath(path,juce::PathStrokeType(4.f));
        }
        g.drawImageAt(cache,0,0);
        g.setColour(juce::Colour(0xff292d2f));g.fillPath(path);
        g.setColour(juce::Colour(0xff36dcff).withAlpha(.65f));
        g.strokePath(path,juce::PathStrokeType(1.15f));
    }
    int getCallOutBoxBorderSize(const juce::CallOutBox&)override{return 12;}
    float getCallOutBoxCornerSize(const juce::CallOutBox&)override{return 12.f;}
    static constexpr float arrowSize=10.f;
};
}
