// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "ARMixReverbInterBinary.h"

namespace armix::ui {
// One UI-thread font owner. WebView CSS and its font stack are independent.
class EmbeddedInterLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    // Explicit, byte-backed Inter for optical readouts and scale glyphs.
    // This bypasses platform aliases and default typeface cache ordering.
    static juce::Font font(float height,bool semibold=false,bool tabular=false) {
        const auto& face=assets();
        const auto selected=semibold&&face.semibold?face.semibold:face.regular;
        auto options=selected?juce::FontOptions(selected).withHeight(height):juce::FontOptions(height);
        if(tabular)options=options.withFeatureEnabled(juce::FontFeatureTag("tnum"));
        return juce::Font(options);
    }
    // WebView CSS px specify the font's em, not JUCE's ascent+descent.
    // Use this for measured SVG mixer captions to avoid smaller glyphs.
    static juce::Font cssSize(float em,bool semibold=false,bool tabular=false) {
        auto result=font(em,semibold,tabular);
        result.setPointHeight(em);
        return result;
    }
    // Tabs and ribbon controls share the same optical Inter em.
    static const juce::Font& mixerHeaderCaption(){
        static const auto caption=cssSize(12.f);
        return caption;
    }
    void install() noexcept { juce::LookAndFeel::setDefaultLookAndFeel(this); }
    ~EmbeddedInterLookAndFeel() override {
        if (&juce::LookAndFeel::getDefaultLookAndFeel() == this)
            juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }
    juce::Typeface::Ptr getTypefaceForFont(const juce::Font& font) override {
        // Explicit specialist faces (e.g. signature Doto segment displays)
        // keep their approved art. Main type and the known platform-specific
        // default resolve directly to packaged bytes, never a system alias.
        const auto name=font.getTypefaceName();
        if(name==juce::Font::getDefaultSansSerifFontName() ||
           name.equalsIgnoreCase("Inter") || name.equalsIgnoreCase("Segoe UI")) {
            const auto requested=font.getTypefaceStyle();
            const auto& faces=assets();
            const bool italic=font.isItalic()||requested.containsIgnoreCase("Italic");
            const bool heavy=font.isBold()||requested.containsIgnoreCase("Bold");
            const auto selected=italic?faces.italic:heavy?faces.semibold:faces.regular;
            if(selected)return selected;
            if(faces.regular)return faces.regular;
        }
        return juce::LookAndFeel_V4::getTypefaceForFont(font);
    }
private:
    struct Faces { juce::Typeface::Ptr regular,semibold,italic; };
    static const Faces& assets() {
        using namespace ARMixReverbInter;
        static const Faces loaded {
            juce::Typeface::createSystemTypefaceFor(InterRegular_ttf,InterRegular_ttfSize),
            juce::Typeface::createSystemTypefaceFor(InterSemiBold_otf,InterSemiBold_otfSize),
            juce::Typeface::createSystemTypefaceFor(InterItalic_otf,InterItalic_otfSize)
        };
        return loaded;
    }
};
} // namespace armix::ui
