// SPDX-License-Identifier: AGPL-3.0-only
#include "OpticalEditor.h"
namespace rappson {
class Window final : public DocumentWindow {
public:
    Window():DocumentWindow("RappSon UI Preview",colour(0x202832),DocumentWindow::closeButton) {
        setUsingNativeTitleBar(true);setContentOwned(new Editor(port),true);setResizable(false,false);centreWithSize(860,510);setVisible(true);
    }
    ~Window() override { clearContentComponent(); }
    void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
private: PreviewPort port;
};
class App final : public JUCEApplication {
public:
    const String getApplicationName() override{return "RappSon UI Preview";}
    const String getApplicationVersion() override{return "0.1.0";}
    void initialise(const String&) override{window=std::make_unique<Window>();}
    void shutdown() override{window.reset();}
private:std::unique_ptr<Window> window;
};
}
START_JUCE_APPLICATION(rappson::App)
