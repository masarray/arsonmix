// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerPilotWindow.h"
#include "../remote/NativeRemoteSurfaceBridge.h"
#include "NativeRemoteHeaderDrag.h"

namespace armix::native_mixer {
// A second *view* of the host mixer, never a second local audio engine.
// It owns the exact native bank/surface, independent artwork and bridge.
// All network/engine authority still belongs to the original authenticated host.
class NativeRemoteFullMixerWindow final:public juce::DocumentWindow {
    using View=armix::remote::HelperAuxView;
    using Helper=armix::remote::NativeRemoteHelper;
    using Bridge=armix::remote::NativeRemoteSurfaceBridge;
    class Content final:public juce::Component{
    public:
        Content(std::shared_ptr<Helper> helper,juce::String id,bool silver):
            client(std::move(helper)),identity(std::move(id)),
            surface([this](juce::var request){if(bridge)bridge->dispatch(request);}) {
            setOpaque(true);
            surface.setRemoteSessionMode(true);
            surface.setSilverSkin(silver);
            surface.setHostStatus("Remote mixer - menunggu data host");
            bridge=std::make_unique<Bridge>(*client,[this](const juce::var& ack){surface.ack(ack);});
            bridge->onOpenFx=[this](auto ch,auto instance,auto catalog){
                return onOpenFx&&onOpenFx(ch,std::move(instance),std::move(catalog));
            };
            surface.setFxCatalogReader([this](bool){
                return latest&&latest->live?latest->data.getProperty("remoteFxCatalog",{}):juce::var{};
            });
            surface.setOpenAudioIo([this]{if(active&&onDevice)onDevice();});
            for(auto* button:{&io,&routes,&channels,&end}){
                addAndMakeVisible(*button);button->setLookAndFeel(&look);panelRibbonGlass(*button);
                button->getProperties().set("armixGlassPill",true);
                button->getProperties().set("armixDesktopV6",true);
            }
            panelDanger(end);
            io.setComponentID("arsonlink.full.io");routes.setComponentID("arsonlink.full.routing");
            channels.setComponentID("arsonlink.full.channels");end.setComponentID("arsonlink.full.end");
            io.onClick=[this]{if(active&&onDevice)onDevice();};
            routes.onClick=[this]{if(active)surface.openRouting();};
            channels.onClick=[this]{if(active&&onRoster)onRoster();};
            end.onClick=[this]{if(active&&onStop)onStop();};
            addAndMakeVisible(surface);setSize(1280,990);
        }
        ~Content()override{if(bridge)bridge->reset();for(auto* b:{&io,&routes,&channels,&end})b->setLookAndFeel(nullptr);}
        std::function<void()> onDevice,onRoster,onStop;
        std::function<bool(std::uint64_t,juce::String,juce::String)> onOpenFx;
        NativeMixerSurface& mixer()noexcept{return surface;}
        void setSilverSkin(bool silver){if(surface.setSilverSkin(silver))repaint();}
        void setActive(bool value,bool canDevice=false,bool canRoster=false){
            if(active&&!value){
                bridge->reset();surface.closeRouting();freezeProjection();
                surface.setHostStatus("Koneksi remote berakhir");
            }
            const bool changed=active!=value;active=value;
            refreshAvailability();
            io.setEnabled(active&&canDevice);channels.setEnabled(active&&canRoster);
            end.setEnabled(active);
            if(changed)repaint(getLocalBounds().withHeight(headerHeight));
        }
        void observe(std::shared_ptr<const View> view){
            if(!active||!view)return;
            if(latest&&view->revision==latest->revision){bridge->pump();return;}
            const bool wasLive=latest&&latest->live;
            latest=std::move(view);
            if(latest->data.isObject())lastDrawable=latest;
            bridge->observeNativeSnapshot(latest);
            if(wasLive&&!latest->live)surface.closeRouting();
            refreshAvailability();visibleRefresh();
        }
        void visibleRefresh(){
            if(!isShowing())return;
            if(active&&latest&&latest->data.isObject()){
                surface.snapshot(latest->data);
                surface.setHostStatus(latest->live?"Remote mixer - terhubung":"Audio belum tersambung - buka Audio I/O");
            }else{
                if(lastDrawable)freezeProjection();
                surface.setHostStatus(active?"Menunggu pengaturan mixer teman":"Koneksi remote berakhir");
            }
        }
        void scalarAck(const armix::remote::HelperAck& ack){bridge->acceptScalarAck(ack);}
        void detailAck(const armix::remote::HelperDetailAck& ack){bridge->acceptDetailAck(ack);}
        void rosterAck(const armix::remote::HelperDetailAck& ack){bridge->acceptRosterAck(ack);}
        void service(){if(active)bridge->pump();}
        void resized()override{
            auto r=getLocalBounds();auto h=r.removeFromTop(headerHeight).reduced(10,7);
            end.setBounds(h.removeFromRight(106));h.removeFromRight(7);
            channels.setBounds(h.removeFromRight(100));h.removeFromRight(7);
            routes.setBounds(h.removeFromRight(94));h.removeFromRight(7);
            io.setBounds(h.removeFromRight(92));
            surface.setBounds(r);
        }
        void mouseDown(const juce::MouseEvent& e)override{headerDrag.down(*this,e,headerHeight);}
        void mouseDrag(const juce::MouseEvent& e)override{headerDrag.drag(*this,e);}
        void mouseUp(const juce::MouseEvent&)override{headerDrag.up();}
        void paint(juce::Graphics& g)override{
            surface.artwork().drawChassisMaterial(g,getLocalBounds());
            const bool silver=surface.silverSkin();
            auto header=getLocalBounds().withHeight(headerHeight);
            g.setColour(juce::Colour(silver?0xff53636d:0xff15191c));g.drawHorizontalLine(header.getBottom()-1,0,float(header.getRight()));
            g.setColour(juce::Colour(silver?0xff20313a:0xffe6ecee));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(16.f,true));
            auto caption=header.reduced(13,0).withTrimmedRight(450);
            auto status=caption.removeFromRight(std::min(91,caption.getWidth()/3));
            g.drawFittedText("ArSonMix Remote  |  "+identity,caption,juce::Justification::centredLeft,1,.78f);
            g.setColour(juce::Colour(silver?(active?0xff18604c:0xff9c3239):(active?0xff9eddb7:0xfff3a6a6)));
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,true));
            // Only actual connection state, no fabricated local audio status.
            g.drawFittedText(active?"Terhubung":"Terputus",status,juce::Justification::centredRight,1,.8f);
        }
    private:
        void refreshAvailability(){
            const bool live=active&&latest&&latest->live;
            surface.setEnabled(active&&latest&&latest->data.isObject());routes.setEnabled(live);
        }
        void freezeProjection(){
            if(!lastDrawable||!lastDrawable->data.isObject()||!isShowing())return;
            auto frozen=juce::JSON::parse(juce::JSON::toString(lastDrawable->data,true));
            if(auto* root=frozen.getDynamicObject()){
                root->setProperty("telemetry",juce::var(new juce::DynamicObject()));
                auto graph=frozen.getProperty("graph",{}),caps=graph.getProperty("capabilities",{});
                if(auto* c=caps.getDynamicObject()){
                    c->setProperty("callbackOwnsChannelIds",false);
                    c->setProperty("supportedOps",juce::var(juce::Array<juce::var>{}));
                }
                root->setProperty("remoteViewScope",juce::var(new juce::DynamicObject()));
            }
            surface.snapshot(frozen);
        }
        static constexpr int headerHeight=44;
        std::shared_ptr<Helper> client;
        juce::String identity;
        NativeMixerSurface surface;
        std::unique_ptr<Bridge> bridge;
        NativePanelLook look;
        juce::TextButton io{"Audio I/O"},routes{"Routing"},channels{"Channels"},end{"Akhiri"};
        std::shared_ptr<const View> latest,lastDrawable;
        bool active=false;
        NativeRemoteHeaderDrag headerDrag;
    };
public:
    NativeRemoteFullMixerWindow(std::shared_ptr<Helper> helper,const juce::String& identity,bool silver=true):
        juce::DocumentWindow("ArSonMix Remote - "+identity,juce::Colour(silver?0xffc2c9cb:0xff303132),juce::DocumentWindow::allButtons,true),
        content(std::move(helper),identity,silver){
        setUsingNativeTitleBar(true);setResizable(true,false);
        setContentNonOwned(&content,false);setResizeLimits(760,620,3840,2160);
        centreWithSize(1280,1032);
    }
    ~NativeRemoteFullMixerWindow()override{clearContentComponent();}
    void closeButtonPressed()override{setVisible(false);} // hide, never revoke implicitly
    void present(){if(!isVisible())setVisible(true);toFront(true);content.visibleRefresh();}
    void setSilverSkin(bool silver){content.setSilverSkin(silver);setBackgroundColour(juce::Colour(silver?0xffc2c9cb:0xff303132));}
    void useOppositeSkin(const HardwareArtwork& local){setSilverSkin(!local.silverSkin());}
    void setSessionActive(bool active,bool device=false,bool roster=false){content.setActive(active,device,roster);}
    void observe(std::shared_ptr<const View> view){content.observe(std::move(view));}
    void acceptScalarAck(const armix::remote::HelperAck& a){content.scalarAck(a);}
    void acceptDetailAck(const armix::remote::HelperDetailAck& a){content.detailAck(a);}
    void acceptRosterAck(const armix::remote::HelperDetailAck& a){content.rosterAck(a);}
    void service(){content.service();}
    NativeMixerSurface& nativeSurface(){return content.mixer();}
    std::function<void()>& onStop(){return content.onStop;}
    std::function<void()>& onOpenDevice(){return content.onDevice;}
    std::function<void()>& onOpenRoster(){return content.onRoster;}
    std::function<bool(std::uint64_t,juce::String,juce::String)>& onOpenFx(){return content.onOpenFx;}
private:
    Content content;
};
} // namespace armix::native_mixer
