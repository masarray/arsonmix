// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/VocalThrowAfterglowWindow.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "Vocal Throw line %d: %s\n", __LINE__, #expr); return EXIT_FAILURE; } } while (false)

int main(int argc, char** argv) {
    CHECK(argc == 2);
    juce::ScopedJuceInitialiser_GUI juceInit;
    using Window = armix::ui::VocalThrowAfterglowWindow;
    juce::Component mixer;
    mixer.setBounds(44, 44, 980, 600);
    mixer.addToDesktop(0);
    mixer.setVisible(true);

    Window::Snapshot state;
    state.sending = state.tail = state.canThrow = true;
    Window editor(mixer, [&]() -> std::optional<Window::Snapshot> { return state; },
                  {}, [&](bool bypass){ state.bypass = bypass; return true; }, {});
    CHECK(editor.present(true));
    auto* power = dynamic_cast<juce::TextButton*>(editor.getComponentAt(647, 34));
    auto* close = dynamic_cast<juce::Button*>(editor.getComponentAt(677, 34));
    CHECK(power && close && power != close);
    CHECK(power->getBounds() == juce::Rectangle<int>(635, 22, 24, 24));
    CHECK(close->getBounds() == juce::Rectangle<int>(665, 22, 24, 24));
    CHECK(editor.getComponentAt(662, 34) != close && editor.getComponentAt(662, 34) != power);
    CHECK(!editor.captionSurface({647, 34}) && !editor.captionSurface({677, 34}));

    const auto active = editor.createComponentSnapshot(editor.getLocalBounds());
    power->onClick();
    CHECK(state.bypass && editor.present(false));
    const auto bypass = editor.createComponentSnapshot(editor.getLocalBounds());
    CHECK(active.isValid() && bypass.isValid() && active.getWidth() == 715 && bypass.getHeight() == 289);
    int brighter = 0;
    for (int y = 103; y < 185; ++y)
        for (int x = 79; x < 161; ++x)
            brighter += int(active.getPixelAt(x, y).getRed()) > int(bypass.getPixelAt(x, y).getRed()) + 24;
    CHECK(brighter > 100); // the live emission changes, not a global editor tint
    CHECK(active.getPixelAt(350, 43) == bypass.getPixelAt(350, 43));
    const auto dir = juce::File(juce::String::fromUTF8(argv[1]));
    const auto save = [&](const juce::Image& im, const char* name){
        auto out = dir.getChildFile(name);
        if (out.existsAsFile() && !out.deleteFile()) return false;
        auto stream = out.createOutputStream();
        return stream && juce::PNGImageFormat{}.writeImageToStream(im, *stream);
    };
    CHECK(save(active, "vocal-throw-native-active.png") && save(bypass, "vocal-throw-native-bypass.png"));
    editor.hide();
    return EXIT_SUCCESS;
}
