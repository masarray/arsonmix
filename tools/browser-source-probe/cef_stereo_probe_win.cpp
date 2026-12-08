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
#include "../../engine/browser/BrowserPcmSource.h"
#include "../../engine/browser/BrowserPcmMailboxWin.h"
#include <thread>
#include <chrono>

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
    Client(armix::browser_probe::StereoProbe& meter,armix::browser::BrowserPcmSource& source,armix::browser::BrowserPcmMailbox* mailbox):meter_(meter),source_(source),mailbox_(mailbox) {}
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
        source_.start(channels,p.sample_rate);
        if(mailbox_)mailbox_->transition(channels==2&&p.sample_rate==48000);
    }
    void OnAudioStreamPacket(CefRefPtr<CefBrowser>,const float** data,int frames,int64_t) override {
        meter_.packet(data,frames);
        source_.push(data,frames);
        if(mailbox_)mailbox_->push(data,frames);
    }
    void OnAudioStreamStopped(CefRefPtr<CefBrowser>) override {source_.stop();if(mailbox_)mailbox_->transition(false);}
    void OnAudioStreamError(CefRefPtr<CefBrowser>,const CefString&) override {source_.stop();if(mailbox_)mailbox_->transition(false);}
    void OnAfterCreated(CefRefPtr<CefBrowser> b) override {
        CefPostDelayedTask(TID_UI,new CloseProbe(b),7000);
    }
    void OnBeforeClose(CefRefPtr<CefBrowser>) override {CefQuitMessageLoop();}
private:
    armix::browser_probe::StereoProbe& meter_;
    armix::browser::BrowserPcmSource& source_;
    armix::browser::BrowserPcmMailbox* mailbox_;
    IMPLEMENT_REFCOUNTING(Client);
};

class App final : public CefApp, public CefBrowserProcessHandler {
public:
    App(armix::browser_probe::StereoProbe& meter,armix::browser::BrowserPcmSource& source,armix::browser::BrowserPcmMailbox* mailbox):meter_(meter),source_(source),mailbox_(mailbox) {}
    CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override {return this;}
    void OnBeforeCommandLineProcessing(const CefString& process,CefRefPtr<CefCommandLine> command) override {
        if (process.empty()) command->AppendSwitchWithValue("autoplay-policy","no-user-gesture-required");
    }
    void OnContextInitialized() override {
        CefWindowInfo window;
        window.SetAsPopup(nullptr,L"ArSonMix CEF stereo probe");
        window.runtime_style=CEF_RUNTIME_STYLE_ALLOY;
        const auto url="data:text/html;base64,"+CefBase64Encode(tonePage,sizeof(tonePage)-1).ToString();
        if (!CefBrowserHost::CreateBrowser(window,new Client(meter_,source_,mailbox_),url,CefBrowserSettings{},nullptr,nullptr))
            CefQuitMessageLoop();
    }
private:
    armix::browser_probe::StereoProbe& meter_;
    armix::browser::BrowserPcmSource& source_;
    armix::browser::BrowserPcmMailbox* mailbox_;
    IMPLEMENT_REFCOUNTING(App);
};
}

CEF_BOOTSTRAP_EXPORT int RunWinMain(HINSTANCE instance,LPWSTR,int,void* sandbox,
                                    cef_version_info_t*) {
    if (!sandbox) return 2; // never fall back to unsandboxed CEF
    CefMainArgs args(instance);
    const int subprocess=CefExecuteProcess(args,nullptr,sandbox);
    if (subprocess>=0) return subprocess;

    auto command=CefCommandLine::CreateCommandLine();
    command->InitFromString(GetCommandLineW());
    armix::browser::BrowserPcmMapping mailbox;
    if(command->HasSwitch("armix-pcm-map")){
        const auto name=command->GetSwitchValue("armix-pcm-map").ToWString();
        if(!mailbox.open(name.c_str()))return 6;
    }
    CefSettings settings;
    settings.no_sandbox=false;
    armix::browser_probe::StereoProbe meter;
    armix::browser::BrowserPcmSource source;
    if(!source.prepare(44100,441))return 5;
    armix::browser_probe::StereoProbe rendered(44100);
    rendered.start(2,44100);
    if (!CefInitialize(args,settings,new App(meter,source,mailbox.get()),sandbox)) return 3;
    // Simulated independent render clock, no physical device opened.
    std::jthread render([&](std::stop_token token){
        using namespace std::chrono;
        std::array<float,441> l{},r{};
        const float* pcm[]={l.data(),r.data()};
        auto next=steady_clock::now();
        while(!token.stop_requested()){
            source.pull(l.data(),r.data(),441);
            rendered.packet(pcm,441);
            next+=milliseconds(10);
            std::this_thread::sleep_until(next);
        }
    });
    CefRunMessageLoop();
    CefShutdown();
    render.request_stop();render.join();
    const auto status=source.status();
    std::ofstream report("cef-stereo-receipt.json",std::ios::trunc);
    report << "{\"sandboxBootstrap\":true,\"stereoTone\":" << (meter.pass()?"true":"false")
           << ",\"capturedFrames\":" << meter.activeFrames()
           << ",\"leftHz\":" << meter.frequency(0) << ",\"rightHz\":" << meter.frequency(1)
           << ",\"asrc44100\":" << (rendered.pass()?"true":"false")
           << ",\"renderFrames\":" << rendered.activeFrames()
           << ",\"renderLeftHz\":" << rendered.frequency(0)
           << ",\"renderRightHz\":" << rendered.frequency(1)
           << ",\"overflowFrames\":" << status.overflowFrames
           << ",\"underflowFrames\":" << status.underflowFrames << "}\n";
    report.close();
    return meter.pass()&&rendered.pass()&&status.overflowFrames==0&&report.good()?0:4;
}
