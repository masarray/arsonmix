// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/AntiValsProcessor.h"
#include "../../engine/core/LiveChannelFxGraph.h"
#include "../../engine/core/DynamicChannelFxLeaseBank.h"
#include "../../engine/builtin_fx/harmony_v2/HarmonyV2Processor.h"
#include "../../src/NativeFxFaceplateWindow.h"
#include <cmath>
#include <numbers>
#include <tests/music_fixture.hpp>
#include <iostream>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <vector>
#include <gdiplus.h>
using armix::builtin_fx::AntiValsProcessor;
using antivals::ParameterId;
void require(bool ok,const char* msg){if(!ok){std::cerr<<"FAIL "<<msg<<'\n';std::exit(1);}}
void setHard(AntiValsProcessor& p){
    p.beginGroup();p.performEdit(unsigned(ParameterId::Speed),0);p.performEdit(unsigned(ParameterId::Amount),1);
    p.performEdit(unsigned(ParameterId::Sustain),.5);p.performEdit(unsigned(ParameterId::Stabilizer),0);
    p.performEdit(unsigned(ParameterId::ManualMask),float(1<<9)/4095.f);p.finishGroup();
}
BOOL CALLBACK child(HWND h,LPARAM flag){
    wchar_t c[128]{};if(GetClassNameW(h,c,128)&&std::wcsncmp(c,L"AntiValsEditor_",15)==0){*reinterpret_cast<bool*>(flag)=true;return FALSE;}return TRUE;
}
BOOL CALLBACK findAntiValsChild(HWND h,LPARAM addr){
    wchar_t c[128]{};
    if(GetClassNameW(h,c,128)&&std::wcsncmp(c,L"AntiValsEditor_",15)==0){
        *reinterpret_cast<HWND*>(addr)=h;return FALSE;
    }return TRUE;
}
void clickLogical(HWND hwnd,int x,int y){
    RECT r{};require(GetClientRect(hwnd,&r)!=FALSE,"native caption client");
    const auto pos=MAKELPARAM(MulDiv(x,r.right,antivals::ui::width),MulDiv(y,r.bottom,antivals::ui::height));
    SendMessageW(hwnd,WM_MOUSEMOVE,0,pos);
    SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,pos);
    SendMessageW(hwnd,WM_LBUTTONUP,0,pos);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
}
void captureNativeCaption(HWND hwnd,const wchar_t* path){
    RECT r{};require(GetClientRect(hwnd,&r)!=FALSE&&r.right>0&&r.bottom>0,"caption raster geometry");
    const int w=r.right,h=r.bottom;
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=w;
    info.bmiHeader.biHeight=-h;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
    info.bmiHeader.biCompression=BI_RGB;
    void* bits=nullptr;const HDC dc=CreateCompatibleDC(nullptr);
    const auto dib=dc?CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0):nullptr;
    require(dc&&dib&&bits,"caption raster DIB");
    const auto previous=SelectObject(dc,dib);require(previous!=nullptr,"caption raster DC");
    std::memset(bits,0,std::size_t(w)*h*4);
    SendMessageW(hwnd,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT);
    bool saved=false,nonblank=false;
    Gdiplus::GdiplusStartupInput input;ULONG_PTR token=0;
    if(Gdiplus::GdiplusStartup(&token,&input,nullptr)==Gdiplus::Ok){
        {
            Gdiplus::Bitmap image(w,h,w*4,PixelFormat32bppRGB,static_cast<BYTE*>(bits));
            // Sample actual rendered client, not a recreated sketch.
            Gdiplus::Color a,b,c;
            image.GetPixel(w/6,h/3,&a);image.GetPixel(w/2,h/2,&b);image.GetPixel(w/2,h*9/10,&c);
            nonblank=(a.GetR()+a.GetG()+a.GetB()>0)&&(b.GetR()+b.GetG()+b.GetB()>0)&&
                     (a.GetValue()!=b.GetValue()||a.GetValue()!=c.GetValue());
            UINT count=0,nbytes=0;Gdiplus::GetImageEncodersSize(&count,&nbytes);
            if(count&&nbytes){
                std::vector<unsigned char> encoders(nbytes);
                auto* entries=reinterpret_cast<Gdiplus::ImageCodecInfo*>(encoders.data());
                if(Gdiplus::GetImageEncoders(count,nbytes,entries)==Gdiplus::Ok)
                    for(UINT i=0;i<count;++i)if(std::wcscmp(entries[i].MimeType,L"image/png")==0){
                        saved=image.Save(path,&entries[i].Clsid,nullptr)==Gdiplus::Ok;break;
                    }
            }
        }
        Gdiplus::GdiplusShutdown(token);
    }
    SelectObject(dc,previous);DeleteObject(dib);DeleteDC(dc);
    require(saved&&nonblank,"actual WM_PRINTCLIENT caption raster");
}
void nativeChromeProbe(AntiValsProcessor& p){
    using E=armix::builtin_fx::AntiValsNativeEditor;
    // Real child HWND + existing host chrome and exact accepted power callbacks.
    // No actual audio/device or full mixer launch required.
    struct Window final:armix::ui::NativeFxFaceplateWindow{
        Window():NativeFxFaceplateWindow("AntiVals caption test",juce::Colours::black,0,true){
            setContentOwnsChrome(true);setUsingNativeTitleBar(false);setTitleBarHeight(0);setResizable(false,false);
        }
        int closed=0;
        void closeButtonPressed()override{++closed;setVisible(false);}
    };
    std::unique_ptr<juce::AudioProcessorEditor> owned(p.createEditorIfNeeded());
    auto* editor=dynamic_cast<E*>(owned.get());require(editor!=nullptr,"native caption editor");
    Window host;
    const juce::Component::SafePointer<Window> safe(&host);
    editor->bindHostCaption([safe]{juce::MessageManager::callAsync([safe]{if(safe)safe->closeButtonPressed();});},[]{});
    int rack=0,calls=0;bool allow=true;
    editor->bindHostPower([&](bool off){++calls;if(!allow)return false;rack=off?1:0;return true;},[&]{return rack;});
    require(p.hasHostCaption()&&p.hostCaptionPower()==0,"accepted caption enabled");
    // Sprites come from actual shared JUCE renderers; distinguish all states
    // and ensure repeated paints return the same cached bitmap.
    const auto* idle=p.hostCaptionPixels(true,0,false,false);
    const auto* hover=p.hostCaptionPixels(true,0,true,false);
    const auto* down=p.hostCaptionPixels(true,0,true,true);
    const auto* green=p.hostCaptionPixels(false,0,false,false);
    const auto* orange=p.hostCaptionPixels(false,1,false,false);
    constexpr auto size=armix::builtin_fx::antivals_caption::spriteExtent*armix::builtin_fx::antivals_caption::spriteExtent;
    require(idle&&hover&&down&&green&&orange&&idle==p.hostCaptionPixels(true,0,false,false),"caption cache");
    require(!std::equal(idle,idle+size,hover)&&!std::equal(hover,hover+size,down)&&
            !std::equal(green,green+size,orange),"real shared caption state sprites");
    host.setContentNonOwned(editor,true);host.setVisible(true);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    require(host.getLocalBounds()==editor->getBounds(),"single faceplate owns full rectangle");
    auto hwnd=HWND{};require(host.getPeer()!=nullptr,"caption owner peer");
    EnumChildWindows(static_cast<HWND>(host.getPeer()->getNativeHandle()),findAntiValsChild,reinterpret_cast<LPARAM>(&hwnd));
    require(hwnd!=nullptr,"real caption child HWND");
    SendMessageW(hwnd,WM_MOUSELEAVE,0,0);
    // No audio callback in this interval: verify the real HWND continues
    // its slow idle animation, independently of pitch/PCM activity.
    juce::MessageManager::getInstance()->runDispatchLoopUntil(650);
    captureNativeCaption(hwnd,L"ui-host-caption-compact.png");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(900);
    captureNativeCaption(hwnd,L"ui-host-idle-later-compact.png");
    RECT view{};require(GetClientRect(hwnd,&view)!=FALSE,"hover client");
    const auto hoverPos=MAKELPARAM(MulDiv(139,view.right,antivals::ui::width),MulDiv(293,view.bottom,antivals::ui::height));
    const double speedBefore=p.config().get(ParameterId::Speed);
    SendMessageW(hwnd,WM_MOUSEMOVE,0,hoverPos);
    captureNativeCaption(hwnd,L"ui-host-hover-compact.png");
    require(p.config().get(ParameterId::Speed)==speedBefore,"hover never changes knob");
    SendMessageW(hwnd,WM_MOUSELEAVE,0,0);
    clickLogical(hwnd,950,102);clickLogical(hwnd,940,137);
    for(wchar_t c:{L'-',L'2',L'5',wchar_t(13)})SendMessageW(hwnd,WM_CHAR,c,0);
    require(std::abs(p.config().get(ParameterId::Sustain)+25.)<.01,"Advanced Sustain remains editable");
    p.performEdit(unsigned(ParameterId::Sustain),.7);

    clickLogical(hwnd,1001,30);require(rack==1&&calls==1&&p.hostCaptionPower()==1,"power accepted rack bypass");
    SendMessageW(hwnd,WM_MOUSELEAVE,0,0);
    captureNativeCaption(hwnd,L"ui-host-caption-bypass-compact.png");
    clickLogical(hwnd,1001,30);require(rack==0&&calls==2&&p.hostCaptionPower()==0,"power accepted rack enabled");
    allow=false;clickLogical(hwnd,1001,30);require(rack==0&&calls==3&&p.hostCaptionPower()==0,"refused request keeps accepted lamp");
    rack=2;juce::MessageManager::getInstance()->runDispatchLoopUntil(100);clickLogical(hwnd,1001,30);require(calls==3&&p.hostCaptionPower()==2,"inherited bypass cannot toggle");
    rack=-1;juce::MessageManager::getInstance()->runDispatchLoopUntil(100);clickLogical(hwnd,1001,30);require(calls==3&&p.hostCaptionPower()==-1,"retired lease cannot toggle");
    rack=0;allow=true;
    // Legacy saved private bypass is real and must not show a misleading green.
    p.performEdit(unsigned(ParameterId::Bypass),1);
    require(p.hostCaptionPower()==1,"legacy bypass visual");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    clickLogical(hwnd,1001,30);
    require(p.config().get(ParameterId::Bypass)==0&&p.hostCaptionPower()==0,"explicit enable clears legacy bypass");
    clickLogical(hwnd,1038,30);
    require(host.closed==1&&!host.isVisible()&&p.isReady(),"close hides only owning editor");
    host.setVisible(true);juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    require(host.isVisible()&&p.isReady(),"close/reopen preserves ready processor");
    host.setVisible(false);host.clearContentComponent();
    p.editorBeingDeleted(editor);owned.reset();
    require(!p.hasHostCaption(),"caption callback lifetime released");
    std::cout<<"ANTIVALS_SHARED_CAPTION_PASS"<<'\n';
}
int main(){
    juce::ScopedJuceInitialiser_GUI gui;
    for(double rate:{44100.,48000.,96000.}){
        constexpr int frames=128;
        auto p=std::make_unique<AntiValsProcessor>();
        p->prepareToPlay(rate,frames);require(p->isReady(),"prepare");
        if(rate==48000.){auto chrome=std::make_unique<AntiValsProcessor>();chrome->prepareToPlay(rate,frames);nativeChromeProbe(*chrome);}
        const auto delay=int(std::lround(rate*.008));require(p->getLatencySamples()==delay,"PDC");
        setHard(*p);
        auto oracle=std::make_unique<antivals::EngineCore>();require(oracle->prepare(rate),"core oracle");
        for(auto& s:antivals::parameterSchema)oracle->set(s.id,p->config().get(s.id));
        juce::AudioBuffer<float> buf(2,frames);juce::MidiBuffer midi;
        int crossings=0,samples=0;float previous=0;
        for(int b=0;b<int(rate*2/frames);++b){
            for(int i=0;i<frames;++i){auto x=float(.35*std::sin(2*std::numbers::pi*233*(b*frames+i)/rate));buf.setSample(0,i,x);buf.setSample(1,i,.8f*x);}
            std::array<std::pair<float,float>,frames> expected{};
            for(int i=0;i<frames;++i)expected[i]=oracle->pushStereo(buf.getSample(0,i),buf.getSample(1,i));
            p->processBlock(buf,midi);
            for(int i=0;i<frames;++i){
                const auto x=buf.getSample(0,i);
                require(x==expected[i].first&&buf.getSample(1,i)==expected[i].second,"bit-exact native core PCM");
                if(b>int(rate/frames)){if(previous<=0&&x>0)++crossings;++samples;}previous=x;
            }
        }
        const double f=rate*crossings/samples;require(f>215&&f<225,"audible hard correction");
        require(p->telemetry().live!=0,"actual telemetry");
        juce::MemoryBlock state;p->getStateInformation(state);require(state.getSize()==176,"state size");
        auto restored=std::make_unique<AntiValsProcessor>();
        restored->prepareToPlay(rate,frames);
        require(restored->restoreUnpublishedState(state.getData(),int(state.getSize())),"state restore");
        require(antivals::ui::equalConfig(p->config(),restored->config()),"parameter recall");
        require(!restored->restoreUnpublishedState(state.getData(),int(state.getSize())-1),"bad state rejected");
        for(int i=0;i<3;++i){
            std::unique_ptr<juce::AudioProcessorEditor> editor(restored->createEditorIfNeeded());
            require(bool(editor),"editor create");
            require(editor->getWidth()<=int(std::lround(antivals::ui::width*.75))&&editor->getHeight()<=int(std::lround(antivals::ui::height*.75)),"compact native face");editor->addToDesktop(0);editor->setVisible(true);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
            bool found=false;require(editor->getPeer()!=nullptr,"editor peer");
            EnumChildWindows(static_cast<HWND>(editor->getPeer()->getNativeHandle()),child,reinterpret_cast<LPARAM>(&found));
            require(found,"canonical native editor HWND");
            editor->setVisible(false);editor->removeFromDesktop();
            restored->editorBeingDeleted(editor.get());
        }
        using Fx=armix::mixer::LiveChannelFxGraph::FxInstance;
        auto fx=std::make_shared<Fx>(std::move(restored),AntiValsProcessor::catalogIdentity,"AntiVals",frames);
        require(fx->latencySamples==delay&&fx->supportsLiveStateSnapshot(),"actual lease PDC and nonblocking capture");
        std::array<float,frames> l{},r{};fx->bypassRequested.store(true);
        for(int b=0;b<100;++b)fx->render(l.data(),r.data(),frames);
        int first=-1,nonzero=0;
        for(int b=0;b<32;++b){
            l.fill(0);r.fill(0);if(!b){l[0]=.25f;r[0]=-.25f;}
            fx->render(l.data(),r.data(),frames);
            for(int i=0;i<frames;++i)if(l[i]!=0||r[i]!=0){if(first<0)first=b*frames+i;++nonzero;require(l[i]==.25f&&r[i]==-.25f,"aligned dry");}
        }
        require(first==delay&&nonzero==1&&!fx->processFaulted(),"actual lease dry PDC");
        juce::MemoryBlock captured;require(fx->captureLiveState(captured)&&captured==state,"live snapshot");
        // Linking is control-only and explicitly scoped by GUID. An
        // unrelated instance must not receive the linked correction edit.
        auto linkA=std::make_unique<AntiValsProcessor>();auto linkB=std::make_unique<AntiValsProcessor>();
        const auto code=linkA->linkCode(true);require(!code.empty()&&linkB->joinLink(code),"explicit link");
        const auto before=linkA->config();linkA->performEdit(unsigned(ParameterId::Amount),.3);linkA->publishLink(before);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(240);
        require(std::abs(linkB->config().get(ParameterId::Amount)-30)<.01,"closed-editor link");
        linkA->leaveLink();linkB->leaveLink();
        // Real native lease bank, source and target have independent IDs;
        // feed the reference with tonal content and verify route telemetry
        // then lose the source tap, suspending correction until reacquired.
        auto guide=std::make_unique<AntiValsProcessor>();guide->prepareToPlay(rate,frames);
        guide->setMusicSourceChannel(42);setHard(*guide);guide->performEdit(unsigned(ParameterId::Source),2./3);
        auto* guideRaw=guide.get();
        auto guideLease=std::make_shared<Fx>(std::move(guide),AntiValsProcessor::catalogIdentity,"AntiVals",frames);
        using Bank=armix::mixer::DynamicChannelFxLeaseBank;
        Bank bank;Bank::Assignment assignment;assignment.id={41};assignment.format=armix::mixer::ProcessingFormat::mono;assignment.inserts={guideLease};
        Bank::Assignment backing;backing.id={42};backing.format=armix::mixer::ProcessingFormat::stereo;
        const std::array<Bank::Assignment,2> assignments{assignment,backing};
        require(Bank::prepare(1,1,assignments,bank)==Bank::Fault::none,"native guide bank");
        require(bank.latencySamples({41})==delay&&bank.latencySamples({42})==0,"source latency isolation");
        std::array<float,frames> ml{},mr{};
        for(int b=0;b<int(rate*6/frames)+1;++b){
            for(int i=0;i<frames;++i){const int k=b*frames+i;
                ml[i]=antivals::test::backingSample(int(rate),0,k);mr[i]=-ml[i];
                l[i]=r[i]=float(.25*std::sin(2*std::numbers::pi*233*k/rate));}
            const auto sourceL=ml,sourceR=mr;
            bank({42},ml.data(),mr.data(),frames);
            require(ml==sourceL&&mr==sourceR,"reference is read-only");
            bank({41},l.data(),r.data(),frames);
        }
        const auto music=antivals::ui::unpackMusic(guideRaw->telemetry().music);
        require(music.routed&&music.following&&music.mask==antivals::diatonicMask(0),"actual ChannelId key authority");
        for(int b=0;b<int(rate*.45/frames);++b){
            for(int i=0;i<frames;++i)l[i]=r[i]=float(.25*std::sin(2*std::numbers::pi*233*(b*frames+i)/rate));
            bank({41},l.data(),r.data(),frames);
        }
        const auto lost=antivals::ui::unpackMusic(guideRaw->telemetry().music);
        require(!lost.routed&&!lost.following&&lost.mask==0,"removed guide suspends correction");
        // Actual two-insert lease chain: live Harmony is separate+sum and
        // may not add delay to AntiVals's 8ms corrected lead.
        using Harmony=arsonmix::harmony_v2::HarmonyV2Processor;
        auto av=std::make_unique<AntiValsProcessor>();av->prepareToPlay(rate,frames);
        av->performEdit(unsigned(ParameterId::Bypass),1);
        auto harmony=std::make_unique<Harmony>();harmony->prepareToPlay(rate,frames);
        auto values=arsonmix::harmony_v2::defaultValues();values[9]=0;values[10]=0;
        require(harmony->isReady()&&harmony->hasLiveLead()&&harmony->getLatencySamples()==0&&harmony->applyValues(values),"Harmony V2 zero added dry latency");
        auto avLease=std::make_shared<Fx>(std::move(av),AntiValsProcessor::catalogIdentity,"AntiVals",frames);
        auto hLease=std::make_shared<Fx>(std::move(harmony),Harmony::catalogIdentity,"Harmony V2",frames);
        Bank chain;Bank::Assignment vocal;vocal.id={71};vocal.format=armix::mixer::ProcessingFormat::mono;vocal.inserts={avLease,hLease};
        const std::array<Bank::Assignment,1> chainAssignments{vocal};
        require(Bank::prepare(2,1,chainAssignments,chain)==Bank::Fault::none,"actual native chain");
        require(chain.latencySamples({71})==delay&&chain.latencySamples({72})==0,"combined latency independent");
        int chainFirst=-1,chainCount=0;
        for(int b=0;b<100;++b){
            l.fill(0);r.fill(0);if(b==30){l[0]=.25f;r[0]=-.25f;}
            ml.fill(.125f);mr.fill(-.125f);chain({72},ml.data(),mr.data(),frames);
            require(ml.front()==.125f&&mr.front()==-.125f,"unrelated strip untouched");
            chain({71},l.data(),r.data(),frames);
            for(int i=0;i<frames;++i)if(std::abs(l[i])+std::abs(r[i])>1e-7f){
                if(chainFirst<0)chainFirst=(b-30)*frames+i;++chainCount;
                require(std::abs(l[i]-.25f)<1e-6f&&std::abs(r[i]+.25f)<1e-6f,"chain dry identity");
            }
        }
        require(chainFirst==delay&&chainCount==1&&!avLease->processFaulted()&&!hLease->processFaulted(),"AntiVals+Harmony actual chain impulse");
        std::cout<<"M9_CHAIN PASS rate="<<rate<<" latency="<<chainFirst<<" harmony_added=0 independent=0"<<'\n';
        std::cout<<"M8_NATIVE PASS rate="<<rate<<" delay="<<delay<<" corrected="<<f<<" editor_cycles=3 parity=exact state="<<captured.getSize()<<" impulse="<<first<<'\n';
    }
}

