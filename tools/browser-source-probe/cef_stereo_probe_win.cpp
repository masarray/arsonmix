// SPDX-License-Identifier: AGPL-3.0-only
// Standalone feasibility probe; not linked into ArSonMix.
#include <windows.h>
#include <fstream>
#include "include/cef_app.h"
#include "include/cef_audio_handler.h"
#include "include/cef_command_line.h"
#include "include/cef_parser.h"
#include "include/cef_browser.h"
#include "include/cef_client.h"
#include "include/cef_sandbox_win.h"
#include "include/cef_task.h"
#include "stereo_probe.h"

namespace {
constexpr char tonePage[] = R"(
<!doctype html><title>ArSonMix CEF stereo probe</title>
<script>
window.addEventListener('load', async () => {
  const ac = new AudioContext({sampleRate:48000});
  await ac.resume();
  const mix = ac.createChannelMerger(2);
  mix.connect(ac.destination);
  for (const [channel, hz] of [440,660].entries()) {
    const osc = new OscillatorNode(ac, {frequency:hz});
    const gain = new GainNode(ac, {gain:.18});
    osc.connect(gain).connect(mix, 0, channel);
    osc.start(ac.currentTime+.05);
    osc.stop(ac.currentTime+2);
  }
});
</script>
<p>Playing offline synthetic stereo probe.</p>
)";

class CloseProbe final : public CefTask {
public:
    explicit CloseProbe(CefRefPtr<CefBrowser> browser):browser_(browser) {}
    void Execute() override {
        if (browser_ && browser_->IsValid()) browser_->GetHost()->CloseBrowser(true);
    }
private:
    CefRefPtr<CefBrowser> browser_;
    IMPLEMENT_REFCOUNTING(CloseProbe);
};

class Client final : public CefClient, public CefAudioHandler, public CefLifeSpanHandler {
public:
    explicit Client(armix::browser_probe::StereoProbe& meter):meter_(meter) {}
    CefRefPtr<CefAudioHandler> GetAudioHandler() override {return this;}
    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override {return this;}
    bool GetAudioParameters(CefRefPtr<CefBrowser>, CefAudioParameters& p) override {
        p.sample_rate=48000;
        p.channel_layout=CEF_CHANNEL_LAYOUT_STEREO;
        p.frames_per_buffer=480;
        return true;
    }
    void OnAudioStreamStarted(CefRefPtr<CefBrowser>,const CefAudioParameters& p,int channels) override {
        meter_.start(channels,p.sample_rate);
    }
    void OnAudioStreamPacket(CefRefPtr<CefBrowser>,const float** data,int frames,int64_t) override {
        meter_.packet(data,frames);
    }
    void OnAudioStreamStopped(CefRefPtr<CefBrowser>) override {}
    void OnAudioStreamError(CefRefPtr<CefBrowser>,const CefString&) override {}
    void OnAfterCreated(CefRefPtr<CefBrowser> b) override {
        CefPostDelayedTask(TID_UI,new CloseProbe(b),7000);
    }
    void OnBeforeClose(CefRefPtr<CefBrowser>) override {CefQuitMessageLoop();}
private:
    armix::browser_probe::StereoProbe& meter_;
    IMPLEMENT_REFCOUNTING(Client);
};

class App final : public CefApp, public CefBrowserProcessHandler {
public:
    explicit App(armix::browser_probe::StereoProbe& meter):meter_(meter) {}
    CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override {return this;}
    void OnBeforeCommandLineProcessing(const CefString& process,CefRefPtr<CefCommandLine> command) override {
        if (process.empty()) command->AppendSwitchWithValue("autoplay-policy","no-user-gesture-required");
    }
    void OnContextInitialized() override {
        CefWindowInfo window;
        window.SetAsPopup(nullptr,L"ArSonMix CEF stereo probe");
        window.runtime_style=CEF_RUNTIME_STYLE_ALLOY;
        const auto url="data:text/html;base64,"+CefBase64Encode(tonePage,sizeof(tonePage)-1).ToString();
        if (!CefBrowserHost::CreateBrowser(window,new Client(meter_),url,CefBrowserSettings{},nullptr,nullptr))
            CefQuitMessageLoop();
    }
private:
    armix::browser_probe::StereoProbe& meter_;
    IMPLEMENT_REFCOUNTING(App);
};
}

CEF_BOOTSTRAP_EXPORT int RunWinMain(HINSTANCE instance,LPWSTR,int,void* sandbox,
                                    cef_version_info_t*) {
    if (!sandbox) return 2; // never fall back to unsandboxed CEF
    CefMainArgs args(instance);
    const int subprocess=CefExecuteProcess(args,nullptr,sandbox);
    if (subprocess>=0) return subprocess;

    CefSettings settings;
    settings.no_sandbox=false;
    armix::browser_probe::StereoProbe meter;
    if (!CefInitialize(args,settings,new App(meter),sandbox)) return 3;
    CefRunMessageLoop();
    CefShutdown();
    std::ofstream report("cef-stereo-receipt.json",std::ios::trunc);
    report << "{\"sandboxBootstrap\":true,\"stereoTone\":" << (meter.pass()?"true":"false")
           << ",\"capturedFrames\":" << meter.activeFrames()
           << ",\"leftHz\":" << meter.frequency(0) << ",\"rightHz\":" << meter.frequency(1) << "}\n";
    report.close();
    return meter.pass()&&report.good()?0:4;
}
