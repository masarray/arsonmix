// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "BrowserWorkspaceLayout.h"
#include "../../engine/browser/BrowserEngineIngress.h"
#if defined(_WIN32)
#include "../../engine/browser/BrowserViewportMailboxWin.h"
#include "../../engine/browser/BrowserProcessJobWin.h"
#endif
#include "../native_mixer/NativePanelLook.h"
#include "../NativeOwnedFloatingWindow.h"
#include "../ArSonFloatingCloseButton.h"
#include <optional>
#include <functional>
#include <memory>
#include <new>
#include <cstring>
#include <cmath>
namespace armix::native_mixer {
using BrowserLayout=armix::browser::BrowserWorkspaceLayout;
using BrowserDock=armix::browser::DockSide;
class BrowserRuntimeSession final : private juce::Timer {
public:
    ~BrowserRuntimeSession(){
        stop();stopTimer();
#if defined(_WIN32)
        releaseProcess(); // closing was signalled; broker also watches parent exit
#endif
    }
    void configure(armix::browser::BrowserEngineIngress& ingress,juce::File profile){ingress_=&ingress;profile_=std::move(profile);}
    bool start(){
#if defined(_WIN32)
        if(process_){
            if(running())return true;
            restart_=true;return true; // wait for old tree and ingress to retire
        }
        if(!ingress_){status="Audio ingress unavailable";return false;}
        const auto exe=juce::File::getSpecialLocation(juce::File::currentExecutableFile)
            .getSiblingFile("BrowserRuntime").getChildFile("ArSonBrowser.exe");
        if(!exe.existsAsFile()){status="Browser runtime not installed in this build";return false;}
        const auto id=juce::Uuid().toDashedString();
        const juce::String pcmName="Local\\ArSonMix.PCM."+id,uiName="Local\\ArSonMix.View."+id;
        if(!pcm_.create(pcmName.toWideCharPointer())||!ui_.create(uiName.toWideCharPointer())){
            status="Unable to create browser session";stop();return false;
        }
        resize(desiredWidth_,desiredHeight_,desiredScale_,desiredVisible_);
        if(profile_.getFullPathName().isNotEmpty()&&profile_.createDirectory().failed()){
            status="Unable to open browser profile";stop();return false;
        }
        auto command=exe.getFullPathName().quoted()+" --armix-pcm-map="+pcmName.quoted()+
            " --armix-ui-map="+uiName.quoted()+" --armix-parent-pid="+juce::String(GetCurrentProcessId());
        if(profile_.getFullPathName().isNotEmpty())command+=" --armix-profile="+profile_.getFullPathName().quoted();
        std::wstring writable(command.toWideCharPointer());
        PROCESS_INFORMATION pi{};
        if(!job_.launch(exe.getFullPathName().toWideCharPointer(),writable.data(),
                        exe.getParentDirectory().getFullPathName().toWideCharPointer(),pi)){
            status="Browser isolation could not start - retry";stop();return false;
        }
        CloseHandle(pi.hThread);process_=pi.hProcess;
        ++generation_;startedAt_=GetTickCount64();startTimer(100);
        if(!ingress_->attach(pcmName.toWideCharPointer(),process_)){
            status="Unable to attach browser audio";stop();return false;
        }
        attached_=true;status="Starting Browser";
        if(pendingUrl_.isNotEmpty()){
            auto url=std::move(pendingUrl_);pendingUrl_.clear();
            send(Action::navigate,0,0,0,0,0,url);
        }
        return true;
#else
        status="Browser runtime is available in Windows FIELD only";return false;
#endif
    }
    bool running()const noexcept{
#if defined(_WIN32)
        return process_&&!stopping_&&WaitForSingleObject(process_,0)==WAIT_TIMEOUT;
#else
        return false;
#endif
    }
    void stop()noexcept{
#if defined(_WIN32)
        restart_=false;pendingUrl_.clear();
        if(process_&&!stopping_){
            stopping_=true;stopAt_=GetTickCount64();
            if(auto* m=ui_.get())Mail::store(m->closing,1);
            startTimer(100);
        }
        detachAudio();
        if(!process_)releaseProcess();
#endif
    }
    std::uint64_t generation()const noexcept{return generation_;}
    void resize(int w,int h,float scale,bool show)noexcept{
#if defined(_WIN32)
        desiredWidth_=std::max(1,w);desiredHeight_=std::max(1,h);desiredScale_=scale;desiredVisible_=show;
        if(auto* m=ui_.get()){
            m->resize(w,h,int(std::lround(scale*1000.f)));
            const LONG64 visible=show?1:0;
            if(Mail::load(m->visible)!=visible)Mail::store(m->visible,visible);
        }
#else
        juce::ignoreUnused(w,h,scale,show);
#endif
    }
    // Frames/commands are UI-only. A missed busy frame is retried on the
    // next UI tick; no producer or realtime callback is blocked.
    bool frame(juce::Image& image,std::int64_t& serial,juce::String& url){
#if defined(_WIN32)
        auto* m=ui_.get();
        if(!m||!running()||Mail::load(m->frameSerial)==serial||!m->tryFrame())return false;
        struct Guard{Mail& m;~Guard(){m.releaseFrame();}} guard{*m};
        const auto next=Mail::load(m->frameSerial);
        const int w=m->frameWidth,h=m->frameHeight;
        if(next==serial||w<1||h<1||w>Mail::maxWidth||h>Mail::maxHeight)return false;
        if(image.getWidth()!=w||image.getHeight()!=h){
            try{
                juce::Image nextImage(juce::Image::ARGB,w,h,true);
                if(!nextImage.isValid()){status="Browser viewport memory unavailable";return false;}
                image=std::move(nextImage);
            }catch(const std::bad_alloc&){status="Browser viewport memory unavailable";return false;}
        }
        juce::Image::BitmapData dest(image,juce::Image::BitmapData::writeOnly);
        for(int y=0;y<h;++y)std::memcpy(dest.getLinePointer(y),m->pixels+std::size_t(y)*w,std::size_t(w)*4);
        url=juce::String::fromUTF8(m->url,int(strnlen(m->url,Mail::textSize)));
        serial=next;status="Browser ready";return true;
#else
        juce::ignoreUnused(image,serial,url);return false;
#endif
    }
    enum class Action {navigate,back,forward,reload,mouseMove,mouseDown,mouseUp,mouseLeave,wheel,key,focus,zoom};
    bool send(Action action,int a=0,int b=0,int c=0,int d=0,int mods=0,const juce::String& value={}){
#if defined(_WIN32)
        if(restart_&&!running()&&action==Action::navigate){
            if(value.getNumBytesAsUTF8()>=Mail::textSize){status="Address too long";return false;}
            pendingUrl_=value;return true;
        }
        if(auto* m=ui_.get();m&&running()){
            Mail::Event e{};e.op=static_cast<Mail::Op>(action);e.a=a;e.b=b;e.c=c;e.d=d;e.modifiers=mods;
            if(value.getNumBytesAsUTF8()>=Mail::textSize){status="Address too long";return false;}
            if(value.isNotEmpty())std::memcpy(e.text,value.toRawUTF8(),value.getNumBytesAsUTF8());
            if(m->push(e))return true;
            if(action!=Action::mouseMove)status="Browser input busy; retry";
            return false;
        }
#else
        juce::ignoreUnused(action,a,b,c,d,mods,value);
#endif
        return false;
    }
    juce::String status{"Browser idle"};
private:
    void timerCallback()override{
#if defined(_WIN32)
        if(!process_){stopTimer();return;}
        if(WaitForSingleObject(process_,0)==WAIT_OBJECT_0){
            detachAudio();
            if(!job_.empty()){
                if(!terminationRequested_)terminationRequested_=job_.terminate();
                return;
            }
            if(ingress_&&!ingress_->tryReap())return;
            const bool reopen=restart_,wasStopping=stopping_;
            releaseProcess();
            if(reopen){start();return;}
            if(!wasStopping)status="Browser closed - reopen to retry";
            return;
        }
        const auto now=GetTickCount64();
        if(stopping_){
            if(now-stopAt_>=5000&&!terminationRequested_){
                terminationRequested_=job_.terminate(); // isolated browser tree only
            }
        }else if(auto* m=ui_.get();m&&now-startedAt_>=25000&&
                 (Mail::load(m->ready)==0||Mail::load(m->heartbeat)==0||(desiredVisible_&&Mail::load(m->frameSerial)==0))){
            stop();status="Browser startup timed out - reopen to retry";
        }else if(auto* m=ui_.get();m&&armix::browser::browserHeartbeatExpired(
                     now,static_cast<ULONGLONG>(Mail::load(m->heartbeat)))){
            stop();status="Browser unresponsive - reopen to retry";
        }
#endif
    }
    std::uint64_t generation_{};
    armix::browser::BrowserEngineIngress* ingress_=nullptr;
    juce::File profile_;
#if defined(_WIN32)
    using Mail=armix::browser::BrowserViewportMailbox;
    armix::browser::BrowserViewportMapping ui_;
    armix::browser::BrowserPcmMapping pcm_;
    HANDLE process_{};
    armix::browser::BrowserProcessJob job_;
    bool attached_{},stopping_{},restart_{},terminationRequested_{},desiredVisible_{};
    int desiredWidth_=800,desiredHeight_=600;
    float desiredScale_=1.f;
    ULONGLONG startedAt_{},stopAt_{};
    juce::String pendingUrl_;
    void detachAudio()noexcept{if(attached_&&ingress_)ingress_->requestDetach();attached_=false;}
    void releaseProcess()noexcept{
        stopTimer();detachAudio();
        if(process_)CloseHandle(process_);
        process_=nullptr;job_.close();ui_.close();pcm_.close();
        stopping_=false;restart_=false;terminationRequested_=false;
    }
#endif
};

class BrowserViewport final:public juce::Component,private juce::Timer{
public:
    using Action=BrowserRuntimeSession::Action;
    explicit BrowserViewport(BrowserRuntimeSession& session):session_(session){
        setOpaque(true);setWantsKeyboardFocus(true);setTitle("Browser website viewport");
    }
    ~BrowserViewport()override{stopTimer();}
    std::function<void(const juce::String&)> onAddress;
    std::function<void()> onStatus,onAddressFocus;
    void refreshSession(){serial_=0;generation_=session_.generation();image_=juce::Image{};pendingMove_.reset();repaint();sync();if(isShowing())startTimerHz(30);}
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff111719));
        if(image_.isValid())g.drawImage(image_,getLocalBounds().toFloat(),juce::RectanglePlacement::stretchToFit);
        else {g.setColour(juce::Colour(0xffa8bac4));g.setFont(juce::FontOptions(12.f));
            g.drawFittedText(session_.status,getLocalBounds().reduced(20),juce::Justification::centred,2);}
    }
    void resized()override{sync();}
    void visibilityChanged()override{sync();if(isShowing())startTimerHz(30);else{pendingMove_.reset();stopTimer();}}
    void parentHierarchyChanged()override{visibilityChanged();}
    void focusGained(FocusChangeType)override{session_.send(Action::focus,1);}
    void focusLost(FocusChangeType)override{pendingMove_.reset();session_.send(Action::focus,0);}
    void mouseMove(const juce::MouseEvent& e)override{pendingMove_=Pointer{e.x,e.y,modifiers(e.mods)};}
    void mouseDrag(const juce::MouseEvent& e)override{mouseMove(e);}
    void mouseExit(const juce::MouseEvent& e)override{pendingMove_.reset();mouse(Action::mouseLeave,e);}
    void mouseDown(const juce::MouseEvent& e)override{
        pendingMove_.reset();grabKeyboardFocus();button_=e.mods.isRightButtonDown()?2:e.mods.isMiddleButtonDown()?1:0;
        session_.send(Action::mouseDown,e.x,e.y,button_,e.getNumberOfClicks(),modifiers(e.mods));
    }
    void mouseUp(const juce::MouseEvent& e)override{pendingMove_.reset();session_.send(Action::mouseUp,e.x,e.y,button_,e.getNumberOfClicks(),modifiers(e.mods));}
    void mouseWheelMove(const juce::MouseEvent& e,const juce::MouseWheelDetails& wheel)override{
        pendingMove_.reset();session_.send(Action::wheel,e.x,e.y,int(std::lround(wheel.deltaX*360.f)),int(std::lround(wheel.deltaY*360.f)),modifiers(e.mods));
    }
    bool keyPressed(const juce::KeyPress& key)override{
        const auto m=key.getModifiers();const auto code=key.getKeyCode();
        if(m.isCtrlDown()&&(code=='L'||code=='l')){if(onAddressFocus)onAddressFocus();return true;}
        if(m.isAltDown()&&code==juce::KeyPress::leftKey){session_.send(Action::back);return true;}
        if(m.isAltDown()&&code==juce::KeyPress::rightKey){session_.send(Action::forward);return true;}
#if defined(_WIN32)
        int vk=0;
        if(code==juce::KeyPress::returnKey)vk=VK_RETURN;
        else if(code==juce::KeyPress::escapeKey)vk=VK_ESCAPE;
        else if(code==juce::KeyPress::backspaceKey)vk=VK_BACK;
        else if(code==juce::KeyPress::deleteKey)vk=VK_DELETE;
        else if(code==juce::KeyPress::tabKey)vk=VK_TAB;
        else if(code==juce::KeyPress::leftKey)vk=VK_LEFT;
        else if(code==juce::KeyPress::rightKey)vk=VK_RIGHT;
        else if(code==juce::KeyPress::upKey)vk=VK_UP;
        else if(code==juce::KeyPress::downKey)vk=VK_DOWN;
        else if(code==juce::KeyPress::homeKey)vk=VK_HOME;
        else if(code==juce::KeyPress::endKey)vk=VK_END;
        else if(code==juce::KeyPress::pageUpKey)vk=VK_PRIOR;
        else if(code==juce::KeyPress::pageDownKey)vk=VK_NEXT;
        else if(code>0&&code<128){const SHORT scan=VkKeyScanW(static_cast<wchar_t>(code));vk=scan==-1?code:(scan&255);}
        else if(key.getTextCharacter())vk=VK_PACKET;
        if(!vk)return false;
        return session_.send(Action::key,vk,int(key.getTextCharacter()),0,0,modifiers(m));
#else
        return false;
#endif
    }
private:
    static int modifiers(const juce::ModifierKeys& m)noexcept{
        // cef_event_flags_t stable wire values, no CEF headers in mixer.
        return (m.isShiftDown()?2:0)|(m.isCtrlDown()?4:0)|(m.isAltDown()?8:0)|
            (m.isLeftButtonDown()?16:0)|(m.isMiddleButtonDown()?32:0)|(m.isRightButtonDown()?64:0);
    }
    void mouse(Action op,const juce::MouseEvent& e){session_.send(op,e.x,e.y,0,0,modifiers(e.mods));}
    void sync(){
        const auto* d=juce::Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds());
        session_.resize(getWidth(),getHeight(),d?float(d->scale):1.f,isShowing());
    }
    void timerCallback()override{
        if(generation_!=session_.generation())refreshSession();
        if(++dpiTick_>=8){dpiTick_=0;sync();}
        if(pendingMove_){const auto p=*pendingMove_;pendingMove_.reset();session_.send(Action::mouseMove,p.x,p.y,0,0,p.mods);}
        juce::String url;
        if(session_.frame(image_,serial_,url)){if(onAddress)onAddress(url);repaint();}
        else if(!session_.running()&&image_.isValid()){image_=juce::Image{};repaint();}
        if(lastStatus_!=session_.status){lastStatus_=session_.status;if(!image_.isValid())repaint();}
        if(onStatus)onStatus();
    }
    struct Pointer{int x,y,mods;};
    std::optional<Pointer> pendingMove_;
    BrowserRuntimeSession& session_;juce::Image image_;std::int64_t serial_{};int button_{},dpiTick_{};
    std::uint64_t generation_{};juce::String lastStatus_;
};

class BrowserPanel final:public juce::Component {
public:
    BrowserPanel():viewport(session){
        setOpaque(true);
        for(auto* b:buttons()){
            b->setLookAndFeel(&look);panelRibbonGlass(*b);addAndMakeVisible(*b);
        }
        addAndMakeVisible(address);addAndMakeVisible(viewport);addAndMakeVisible(status);
        address.setMultiLine(false);address.setReturnKeyStartsNewLine(false);address.setSelectAllWhenFocused(true);
        address.setFont(juce::FontOptions(12.f));address.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff10191e));
        address.setColour(juce::TextEditor::textColourId,juce::Colour(0xffd9e5ec));
        address.setColour(juce::TextEditor::outlineColourId,juce::Colour(0xff43545c));
        address.setColour(juce::TextEditor::focusedOutlineColourId,juce::Colour(0xff637c85));
        address.setTitle("Browser address or search");address.setText("https://www.youtube.com/",false);
        address.onReturnKey=[this]{navigate(address.getText());};
        viewport.onAddress=[this](const auto& url){
            if(url.isNotEmpty()&&currentUrl!=url){
                currentUrl=url;
                if(!address.hasKeyboardFocus(false)&&address.getText()!=url)address.setText(url,false);
            }
        };
        viewport.onAddressFocus=[this]{address.grabKeyboardFocus();address.selectAll();};
        viewport.onStatus=[this]{updateStatus();};
        back.onClick=[this]{send(Action::back);};forward.onClick=[this]{send(Action::forward);};
        reload.onClick=[this]{send(Action::reload);};home.onClick=[this]{navigate("https://www.youtube.com/");};
        youtube.onClick=[this]{navigate("https://www.youtube.com/");};google.onClick=[this]{navigate("https://www.google.com/");};
        soundcloud.onClick=[this]{navigate("https://soundcloud.com/");};
        dockL.onClick=[this]{if(onDock)onDock(BrowserDock::left);};dockR.onClick=[this]{if(onDock)onDock(BrowserDock::right);};
        floatButton.onClick=[this]{if(onFloat)onFloat();};
        zoomMinus.onClick=[this]{session.send(Action::zoom,-1);};zoomPlus.onClick=[this]{session.send(Action::zoom,1);};
        star.onClick=[this]{const auto u=currentUrl.isNotEmpty()?currentUrl:address.getText();if(u.isEmpty())return;
            if(bookmarks.contains(u))bookmarks.removeString(u);else if(bookmarks.size()<64)bookmarks.add(u);if(onPreferences)onPreferences();};
        bookmarkList.onClick=[this]{juce::PopupMenu m;m.setLookAndFeel(&look);const auto saved=bookmarks;
            if(saved.isEmpty())m.addItem(1,"No saved bookmarks",false);
            else for(int i=0;i<saved.size();++i)m.addItem(i+1,saved[i]);
            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&bookmarkList),
                [safe=juce::Component::SafePointer<BrowserPanel>(this),saved](int i){if(safe&&i>0&&i<=saved.size())safe->navigate(saved[i-1]);});};
        more.onClick=[this]{juce::PopupMenu m;m.setLookAndFeel(&look);m.addItem(1,"Copy current address");m.addItem(2,"Reload");m.addItem(3,"Stop Browser (including audio)");
            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&more),[safe=juce::Component::SafePointer<BrowserPanel>(this)](int i){
                if(!safe)return;if(i==1)juce::SystemClipboard::copyTextToClipboard(safe->address.getText());else if(i==2)safe->send(Action::reload);
                else if(i==3){safe->session.stop();safe->session.status="Browser stopped";safe->viewport.refreshSession();safe->updateStatus();}});};
        status.setFont(juce::FontOptions(10.f));status.setColour(juce::Label::textColourId,juce::Colour(0xff94aab5));
        back.setTitle("Back");forward.setTitle("Forward");reload.setTitle("Reload");home.setTitle("Home");star.setTitle("Toggle bookmark");more.setTitle("Browser menu");
    }
    ~BrowserPanel()override{for(auto* b:buttons())b->setLookAndFeel(nullptr);}
    std::function<void(BrowserDock)> onDock;std::function<void()> onFloat,onPreferences;
    void configure(armix::browser::BrowserEngineIngress& input,juce::File profile){session.configure(input,std::move(profile));}
    void syncPresentation(){viewport.visibilityChanged();}
    void ensureStarted(){if(!session.running()){session.start();viewport.refreshSession();updateStatus();}}
    void setPresentation(bool floating,BrowserDock side){
        dockL.setToggleState(!floating&&side==BrowserDock::left,juce::dontSendNotification);
        dockR.setToggleState(!floating&&side==BrowserDock::right,juce::dontSendNotification);
        floatButton.setButtonText(floating?"Dock back":"Float");
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff131e23));
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff34464f),0,0,juce::Colour(0xff1d2a31),0,38,false));
        g.fillRect(0,0,getWidth(),38);
        g.setColour(juce::Colour(0xff34444b));g.drawHorizontalLine(63,0,float(getWidth()));
        g.setColour(juce::Colour(0xff25363e));g.fillRect(getLocalBounds().removeFromBottom(20));
    }
    void resized()override{
        auto r=getLocalBounds();auto nav=r.removeFromTop(38).reduced(8,6);
        for(auto* b:{&back,&forward,&reload,&home}){b->setBounds(nav.removeFromLeft(28));nav.removeFromLeft(4);}
        floatButton.setBounds(nav.removeFromRight(juce::jmin(72,nav.getWidth())));nav.removeFromRight(5);
        dockR.setBounds(nav.removeFromRight(58));nav.removeFromRight(4);dockL.setBounds(nav.removeFromRight(58));nav.removeFromRight(6);
        more.setBounds(nav.removeFromRight(28));nav.removeFromRight(4);star.setBounds(nav.removeFromRight(28));nav.removeFromRight(6);
        address.setBounds(nav);
        auto marks=r.removeFromTop(26).reduced(6,1);
        youtube.setBounds(marks.removeFromLeft(76));google.setBounds(marks.removeFromLeft(64));soundcloud.setBounds(marks.removeFromLeft(92));
        bookmarkList.setBounds(marks.removeFromRight(90));
        auto foot=r.removeFromBottom(20).reduced(4,0);
        zoomPlus.setBounds(foot.removeFromRight(24));zoomMinus.setBounds(foot.removeFromRight(24));status.setBounds(foot);
        viewport.setBounds(r.reduced(5,4));
    }
    BrowserRuntimeSession session;juce::StringArray bookmarks;
private:
    using Action=BrowserRuntimeSession::Action;
    // These compact navigation faces reuse the native hardware look.
    std::array<juce::TextButton*,15> buttons(){return {&back,&forward,&reload,&home,&star,&more,&dockL,&dockR,&floatButton,
        &youtube,&google,&soundcloud,&bookmarkList,&zoomMinus,&zoomPlus};}
    void navigate(juce::String raw){
        raw=raw.trim();if(raw.isEmpty())return;
        if(!raw.startsWithIgnoreCase("https://")&&!raw.startsWithIgnoreCase("http://")){
            if(raw.contains(".")&&!raw.containsChar(' ')&&!raw.contains("://"))raw="https://"+raw;
            else raw="https://www.google.com/search?q="+juce::URL::addEscapeChars(raw,true);
        }
        ensureStarted();if(session.send(Action::navigate,0,0,0,0,0,raw)){address.setText(raw,false);viewport.grabKeyboardFocus();}updateStatus();
    }
    void send(Action a){ensureStarted();session.send(a);updateStatus();}
    void updateStatus(){const auto next=session.status+(currentUrl.isNotEmpty()?" | "+currentUrl:juce::String{});if(status.getText()!=next)status.setText(next,juce::dontSendNotification);}
    NativePanelLook look;
    juce::TextButton back{juce::String::fromUTF8("\xe2\x80\xb9")},forward{juce::String::fromUTF8("\xe2\x80\xba")},
        reload{juce::String::fromUTF8("\xe2\x86\xbb")},home{"Home"},star{"+"},more{"..."},dockL{"Dock L"},dockR{"Dock R"},floatButton{"Float"},
        youtube{"YouTube"},google{"Google"},soundcloud{"SoundCloud"},bookmarkList{"Bookmarks"},zoomMinus{"-"},zoomPlus{"+"};
    juce::TextEditor address;juce::Label status;BrowserViewport viewport;juce::String currentUrl;
};

// The model remains the only layout state; presentation never owns audio.
class NativeBrowserWorkspace final {
    class FloatWindow final:public juce::DocumentWindow{
    public:
        FloatWindow(juce::Component& owner,BrowserPanel& content):
            juce::DocumentWindow("ArSon Browser",juce::Colour(0xff1e2b31),
                juce::DocumentWindow::allButtons,true),owner_(owner){
            setUsingNativeTitleBar(false);setLookAndFeel(&caption_);
            setTitleBarButtonsRequired(juce::DocumentWindow::allButtons,false);
            setTitleBarHeight(34);setResizable(true,false);setResizeLimits(480,340,3840,2160);
            setContentNonOwned(&content,false);centreWithSize(980,680);
        }
        ~FloatWindow()override{clearContentComponent();setLookAndFeel(nullptr);}
        std::function<void()> onClose,onSave;
        std::function<void(std::optional<BrowserDock>)> onPreview;
        std::function<void(BrowserDock)> onDock;
        void closeButtonPressed()override{if(onClose)onClose();}
        void mouseDown(const juce::MouseEvent& e)override{drag_=e.eventComponent==this&&e.y<34;juce::DocumentWindow::mouseDown(e);}
        void mouseDrag(const juce::MouseEvent& e)override{
            juce::DocumentWindow::mouseDrag(e);
            if(drag_&&onPreview)onPreview(target(e.getScreenPosition()));
        }
        void mouseUp(const juce::MouseEvent& e)override{
            juce::DocumentWindow::mouseUp(e);const auto dock=drag_?target(e.getScreenPosition()):std::nullopt;
            drag_=false;if(onPreview)onPreview({});if(onSave)onSave();if(dock&&onDock)onDock(*dock);
        }
        bool keyPressed(const juce::KeyPress& k)override{
            if(k.getKeyCode()==juce::KeyPress::escapeKey&&drag_){drag_=false;if(onPreview)onPreview({});return true;}
            return juce::DocumentWindow::keyPressed(k);
        }
        void moved()override{juce::DocumentWindow::moved();if(onSave)onSave();}
        void resized()override{juce::DocumentWindow::resized();if(onSave)onSave();}
    private:
        std::optional<BrowserDock> target(juce::Point<int> p)const{
            const auto b=owner_.getScreenBounds().withTrimmedTop(76);
            if(!b.contains(p)||b.getWidth()<776)return {};
            if(p.x<b.getX()+48)return BrowserDock::left;
            if(p.x>b.getRight()-48)return BrowserDock::right;
            return {};
        }
        juce::Component& owner_;armix::ui::FloatingCaptionLookAndFeel caption_;bool drag_{};
    };
    class Divider final:public juce::Component{
    public:
        explicit Divider(NativeBrowserWorkspace& workspace):w(workspace){setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);setWantsKeyboardFocus(true);setTitle("Resize browser workspace");}
        void paint(juce::Graphics& g)override{
            g.setColour(juce::Colour(0xff18252d));g.fillAll();
            g.setColour(juce::Colour(isMouseOverOrDragging()?0xff6ab0c2:0xff415862));
            auto r=getLocalBounds().withSizeKeepingCentre(2,48);g.fillRect(r);
        }
        void mouseDown(const juce::MouseEvent& e)override{grabKeyboardFocus();original=w.model.browserRatio;offset=e.x;drag=true;repaint();}
        void mouseDrag(const juce::MouseEvent& e)override{if(drag){const auto x=w.owner_.getLocalPoint(this,e.getPosition()).x-w.body_.getX()-offset;
            const auto next=w.model.ratioForDivider(w.body_.getWidth(),x);if(next!=w.model.browserRatio){w.model.browserRatio=next;w.change();}}}
        void mouseUp(const juce::MouseEvent&)override{if(drag){drag=false;w.save();repaint();}}
        void mouseDoubleClick(const juce::MouseEvent&)override{drag=false;w.model.resetSplit();w.change();w.save();}
        bool keyPressed(const juce::KeyPress& k)override{if(drag&&k.getKeyCode()==juce::KeyPress::escapeKey){cancel();return true;}return false;}
        void focusLost(FocusChangeType)override{cancel();}
        void mouseEnter(const juce::MouseEvent&)override{repaint();}
        void mouseExit(const juce::MouseEvent&)override{repaint();}
    private:
        void cancel(){if(drag){drag=false;w.model.browserRatio=original;w.change();repaint();}}
        NativeBrowserWorkspace& w;int original{},offset{};bool drag{};
    };
    class Preview final:public juce::Component{
    public:void paint(juce::Graphics& g)override{g.fillAll(juce::Colour(0x4054c5df));}
    };
public:
    explicit NativeBrowserWorkspace(juce::Component& owner,juce::File preferences):owner_(owner),prefs_(std::move(preferences)),divider_(*this){
        owner_.addChildComponent(panel_);owner_.addChildComponent(divider_);owner_.addChildComponent(preview_);
        preview_.setInterceptsMouseClicks(false,false);
        panel_.onDock=[this](auto side){model.dock(side);change();save();};
        panel_.onFloat=[this]{if(floating_||model.placement==armix::browser::Placement::floating)model.dockBack();else model.undock();change();save();};
        panel_.onPreferences=[this]{save();};
        if(prefs_.getFullPathName().isNotEmpty()){
            const auto p=juce::JSON::parse(prefs_);
            model.side=p.getProperty("side","left").toString()=="right"?BrowserDock::right:BrowserDock::left;
            model.restoreRatio(int(p.getProperty("ratio",BrowserLayout::defaultRatio)));
            model.placement=p.getProperty("floating",false)==juce::var(true)?armix::browser::Placement::floating:armix::browser::Placement::docked;
            normalBounds_=juce::Rectangle<int>::fromString(p.getProperty("bounds","").toString());
            const auto savedBookmarks=p.getProperty("bookmarks",{});
            if(const auto* list=savedBookmarks.getArray())for(const auto& v:*list)
                if(panel_.bookmarks.size()<64)panel_.bookmarks.addIfNotAlreadyThere(v.toString());
        }
    }
    ~NativeBrowserWorkspace(){if(window_){window_->onSave={};window_->onClose={};window_->clearContentComponent();window_.reset();}}
    std::function<void()> onLayoutChanged;
    void configure(armix::browser::BrowserEngineIngress& ingress,juce::File profile){panel_.configure(ingress,std::move(profile));}
    void toggle(){model.toggle();change();if(model.visible)panel_.ensureStarted();save();}
    void hide(){if(model.visible){model.hide();change();save();}}
    bool visible()const noexcept{return model.visible;}
    armix::browser::WorkspaceGeometry geometry(juce::Rectangle<int> body)const noexcept{return model.geometry(body.getWidth(),body.getHeight());}
    void place(juce::Rectangle<int> body,const armix::browser::WorkspaceGeometry& g){
        body_=body;
        if(!model.visible){preview_.setVisible(false);panel_.setVisible(false);panel_.syncPresentation();divider_.setVisible(false);if(window_)window_->setVisible(false);floating_=false;return;}
        if(g.floating){
            divider_.setVisible(false);
            if(!window_){
                window_=std::make_unique<FloatWindow>(owner_,panel_);
                if(!normalBounds_.isEmpty())window_->setBounds(normalBounds_);
                window_->onClose=[this]{hide();};window_->onSave=[this]{scheduleSave();};
                window_->onDock=[this](auto side){model.dock(side);change();save();};
                window_->onPreview=[this](auto side){preview_.setVisible(side.has_value());if(side){auto r=body_;preview_.setBounds(*side==BrowserDock::left?r.removeFromLeft(48):r.removeFromRight(48));preview_.toFront(false);}};
            }else if(window_->getContentComponent()!=&panel_)window_->setContentNonOwned(&panel_,false);
            panel_.setPresentation(true,model.side);panel_.setVisible(true);
            if(!window_->isVisible()){
                armix::ui::placeFloatingEditor(*window_,owner_,false);window_->setVisible(true);
                armix::ui::attachOwnedFloatingWindow(*window_,owner_);window_->toFront(true);
            }
            panel_.syncPresentation();floating_=true;return;
        }
        if(window_&&window_->getContentComponent()==&panel_){if(!window_->isFullScreen()&&!window_->isMinimised())normalBounds_=window_->getBounds();window_->clearContentComponent();window_->setVisible(false);}
        if(panel_.getParentComponent()!=&owner_)owner_.addChildComponent(panel_);
        const auto rect=[&](armix::browser::Bounds b){return juce::Rectangle<int>(b.x+body.getX(),b.y+body.getY(),b.w,b.h);};
        panel_.setPresentation(false,model.side);panel_.setBounds(rect(g.browser));panel_.setVisible(true);
        panel_.syncPresentation();divider_.setBounds(rect(g.splitter));divider_.setVisible(true);floating_=false;
    }
private:
    void change(){if(onLayoutChanged)onLayoutChanged();}
    void scheduleSave(){if(window_&&window_->isVisible()&&!window_->isFullScreen()&&!window_->isMinimised())normalBounds_=window_->getBounds();
        // Only persist on a completed gesture or explicit presentation command.
    }
    void save(){
        scheduleSave();if(prefs_.getFullPathName().isEmpty())return;
        auto p=std::make_unique<juce::DynamicObject>();p->setProperty("side",model.side==BrowserDock::left?"left":"right");
        p->setProperty("ratio",model.browserRatio);p->setProperty("floating",model.placement==armix::browser::Placement::floating);
        p->setProperty("bounds",normalBounds_.toString());juce::Array<juce::var> urls;for(const auto& u:panel_.bookmarks)urls.add(u);p->setProperty("bookmarks",urls);
        prefs_.replaceWithText(juce::JSON::toString(juce::var(p.release()),true));
    }
    juce::Component& owner_;juce::File prefs_;BrowserLayout model;BrowserPanel panel_;
    Divider divider_;Preview preview_;std::unique_ptr<FloatWindow> window_;
    juce::Rectangle<int> body_,normalBounds_;bool floating_{};
};
}
