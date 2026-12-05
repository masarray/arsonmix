// SPDX-License-Identifier: AGPL-3.0-only
#include "OpticalEditor.h"
namespace rappson {
class Window final : public DocumentWindow {
public:
    Window():DocumentWindow("RappSon UI Preview",colour(0x202832),DocumentWindow::closeButton),
        storage(File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("RappSon").getChildFile("Preview")) {
        port.restore(cleanStartSnapshot());
        Snapshot restored{};if(storage.loadSession(restored)){restored[index(Param::play)]=0;restored[index(Param::learn)]=0;restored[index(Param::solo)]=0;port.restore(restored);}
        setUsingNativeTitleBar(true);setContentOwned(new Editor(port,&storage),true);setResizable(true,true);setResizeLimits(688,408,1720,1100);centreWithSize(860,510);setVisible(true);
    }
    ~Window() override {clearContentComponent();if(!storage.saveSession(port.capture()))Logger::writeToLog("RappSon: session save failed");}
    void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
private: PreviewPort port;PresetFiles storage;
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
