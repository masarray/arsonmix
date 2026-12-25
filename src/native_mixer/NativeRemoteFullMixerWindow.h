// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerPilotWindow.h"
#include "../remote/NativeRemoteSurfaceBridge.h"
#include "NativeRemoteHeaderDrag.h"
#include <charconv>
#include <cmath>

namespace armix::native_mixer {
// A second *view* of the host mixer, never a second local audio engine.
// It owns the exact native bank/surface, independent artwork and bridge.
// All network/engine authority still belongs to the original authenticated host.
class NativeRemoteFullMixerWindow final:public juce::DocumentWindow {
    using View=armix::remote::HelperAuxView;
    using Helper=armix::remote::NativeRemoteHelper;
    using Bridge=armix::remote::NativeRemoteSurfaceBridge;
    using Workflow=NativeWorkflowTab::Workflow;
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
                return active?client->pluginCatalogView():juce::var{};
            });
            surface.setOpenAudioIo([this]{if(active&&onDevice)onDevice();});
            addAndMakeVisible(surface);
            // Exactly the local console's tab component and glass ribbon.
            // Presentation only: no local browser, driver or plugin owner.
            for(auto* tab:tabs()){
                addAndMakeVisible(*tab);
                tab->onClick=[this,tab]{selectWorkflow(tab->workflow());};
            }
            mixerTab.setComponentID("arsonlink.full.tab.mixer");
            browserTab.setComponentID("arsonlink.full.tab.browser");
            ioTab.setComponentID("arsonlink.full.io"); // stable accessible ID
            fxTab.setComponentID("arsonlink.full.tab.effects");
            routingTab.setComponentID("arsonlink.full.tab.routing");
            scenesTab.setComponentID("arsonlink.full.tab.scenes");
            playerTab.setComponentID("arsonlink.full.tab.player");
            recordTab.setComponentID("arsonlink.full.tab.record");
            dlmsTab.setComponentID("arsonlink.full.tab.dlms");
            remoteTab.setComponentID("arsonlink.full.tab.remote");
            addChildComponent(ribbon);
            for(auto* button:commands()){
                ribbon.addChildComponent(*button);button->setLookAndFeel(&look);panelRibbonGlass(*button);
                button->getProperties().set("armixGlassPill",true);
                button->getProperties().set("armixDesktopV6",true);
            }
            for(auto* key:playerKeys())ribbon.addChildComponent(*key);
            ribbon.addChildComponent(browserToggle);
            ribbon.addChildComponent(sceneChoices);
            sceneChoices.setLookAndFeel(&look);sceneChoices.setTextWhenNothingSelected("Choose a Show");
            sceneChoices.setComponentID("arsonlink.full.scene.choices");sceneChoices.onChange=[this]{refreshScenes();};
            sceneBrowse.setComponentID("arsonlink.full.scene.browse");sceneSave.setComponentID("arsonlink.full.scene.save");sceneRecall.setComponentID("arsonlink.full.scene.recall");
            using SceneAction=armix::remote::SceneAction;
            sceneBrowse.onClick=[this]{submitScene(SceneAction::browse);};sceneSave.onClick=[this]{submitScene(SceneAction::save);};
            sceneRecall.onClick=[this]{submitScene(SceneAction::recall,selectedSceneToken());};
            recordStart.setComponentID("arsonlink.full.record.start");recordStop.setComponentID("arsonlink.full.record.stop");
            recordStart.setTitle("Start recording to the open host project");recordStop.setTitle("Stop recording on host");
            recordStart.setToggleable(true);recordStart.setClickingTogglesState(false);
            panelDanger(recordStart);
            recordStart.onClick=[this]{submitRecord(armix::remote::RecordOperation::start);};
            recordStop.onClick=[this]{submitRecord(armix::remote::RecordOperation::stop);};
            ribbon.addChildComponent(dlmsChoices);dlmsChoices.setLookAndFeel(&look);dlmsChoices.setTextWhenNothingSelected("Choose output");
            dlmsChoices.setComponentID("arsonlink.full.dlms.output");dlmsChoices.onChange=[this]{refreshDlms();};
            dlmsPrepare.setComponentID("arsonlink.full.dlms.prepare");
            dlmsPrepare.onClick=[this]{
                const auto view=client->dlmsView();
                if(active&&workflow==Workflow::dlms&&!dlmsTicket&&view&&view->preparable){dlmsTicket=client->submitDlmsPrepare();dlmsResultKnown=false;refreshDlms();}
            };
            const auto setupDlms=[this](juce::Label& label,juce::TextEditor& field,const char* caption,const char* id,armix::remote::DlmsField kind){
                ribbon.addChildComponent(label);label.setText(caption,juce::dontSendNotification);label.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f));
                label.setColour(juce::Label::textColourId,juce::Colour(0xffc1d6dc));label.setInterceptsMouseClicks(false,false);
                ribbon.addChildComponent(field);field.setLookAndFeel(&look);panelCenteredSearch(field);field.setTitle(caption);field.setComponentID(id);
                field.setInputRestrictions(10,"-0123456789.");field.setTooltip("Enter untuk menerapkan nilai ke host");
                field.onReturnKey=[this,&field,kind]{submitDlms(field,kind);};
                field.onEscapeKey=[this,&field]{field.giveAwayKeyboardFocus();refreshDlms();};
            };
            setupDlms(dlmsGainLabel,dlmsGain,"Gain dB","arsonlink.full.dlms.gain",armix::remote::DlmsField::gain);
            setupDlms(dlmsDelayLabel,dlmsDelay,"Delay ms","arsonlink.full.dlms.delay",armix::remote::DlmsField::delay);
            setupDlms(dlmsCeilingLabel,dlmsCeiling,"Limit dBFS","arsonlink.full.dlms.ceiling",armix::remote::DlmsField::ceiling);
            playerPrevious.setComponentID("arsonlink.full.player.previous");playerToggle.setComponentID("arsonlink.full.player.toggle");
            playerStop.setComponentID("arsonlink.full.player.stop");playerNext.setComponentID("arsonlink.full.player.next");
            using PlayerOp=armix::remote::PlayerTransportOperation;
            playerPrevious.onClick=[this]{submitPlayer(PlayerOp::previous);};playerNext.onClick=[this]{submitPlayer(PlayerOp::next);};
            playerStop.onClick=[this]{submitPlayer(PlayerOp::stop);};
            playerToggle.onClick=[this]{const auto v=client->playerTransportView();
                if(v)submitPlayer(v->state==armix::remote::PlayerTransportState::playing?PlayerOp::pause:PlayerOp::play);};
            addAndMakeVisible(end);end.setLookAndFeel(&look);panelDanger(end);
            end.getProperties().set("armixGlassPill",true);end.getProperties().set("armixDesktopV6",true);
            end.setComponentID("arsonlink.full.end");
            io.setComponentID("arsonlink.full.audioSetup");
            routes.setComponentID("arsonlink.full.routing");
            channels.setComponentID("arsonlink.full.channels");
            plugins.setComponentID("arsonlink.full.plugins");
            wire.setComponentID("arsonlink.full.wire");
            sof.setComponentID("arsonlink.full.sof");
            browserToggle.setComponentID("arsonlink.full.browser.playPause");
            io.onClick=[this]{if(active&&deviceAvailable&&onDevice)onDevice();};
            routes.onClick=[this]{if(live())surface.openRouting();};
            channels.onClick=[this]{if(active&&rosterAvailable&&onRoster)onRoster();};
            plugins.onClick=[this]{if(hasFxCatalog())surface.showFxManager();};
            wire.onClick=[this]{if(live())surface.toggleRoutesNavigator();};
            sof.onClick=[this]{if(live())surface.toggleSof(sof);};
            browserToggle.onClick=[this]{
                if(workflow!=Workflow::browser||!active||browserTicket)return;
                const auto view=client->browserTransportView();
                if(!view||!view->ready||view->busy)return;
                browserTicket=client->submitBrowserToggle();
                if(browserTicket){browserWorkspace=view->workspace;browserContext=view->context;browserReceipt=armix::remote::BrowserTransportResult::idle;}
                refreshBrowser();
            };
            end.onClick=[this]{if(active&&onStop)onStop();};
            ribbon.addAndMakeVisible(ribbonStatus);
            ribbonStatus.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));
            ribbonStatus.setColour(juce::Label::textColourId,juce::Colour(0xffc1d6dc));
            ribbonStatus.setInterceptsMouseClicks(false,false);
            selectWorkflow(Workflow::mixer,false);
            setSize(1280,990);
        }
        ~Content()override{
            if(browserSubscribed)client->selectBrowserTransport(false);
            if(playerSubscribed)client->selectPlayerTransport(false);
            if(sceneSubscribed)client->selectScenes(false);
            if(dlmsSubscribed)client->selectDlms(false);
            if(recordSubscribed)client->selectRecord(false);
            dlmsChoices.setLookAndFeel(nullptr);for(auto* f:dlmsFields())f->setLookAndFeel(nullptr);
            sceneChoices.setLookAndFeel(nullptr);
            if(bridge)bridge->reset();
            for(auto* b:commands())b->setLookAndFeel(nullptr);
            end.setLookAndFeel(nullptr);
        }
        std::function<void()> onDevice,onRoster,onStop;
        std::function<bool(std::uint64_t,juce::String,juce::String)> onOpenFx;
        NativeMixerSurface& mixer()noexcept{return surface;}
        void setSilverSkin(bool silver){if(surface.setSilverSkin(silver))repaint();}
        void setActive(bool value,bool canDevice=false,bool canRoster=false){
            if(active&&!value){
                bridge->reset();surface.closeRouting();surface.closeFxManager();freezeProjection();
                surface.setHostStatus("Koneksi remote berakhir");
            }
            const bool changed=active!=value;active=value;
            deviceAvailable=canDevice;rosterAvailable=canRoster;
            if(!active){browserTicket=0;playerTicket=0;sceneTicket=0;dlmsTicket=0;recordTicket=0;recordWatch=false;}
            syncSubscriptions();refreshAvailability();
            if(changed)repaint(getLocalBounds().withHeight(headerHeight));
        }
        void observe(std::shared_ptr<const View> view){
            if(!active||!view)return;
            if(latest&&view->revision==latest->revision){bridge->pump();return;}
            const bool wasLive=latest&&latest->live;
            latest=std::move(view);
            if(latest->data.isObject())lastDrawable=latest;
            bridge->observeNativeSnapshot(latest);
            if(wasLive&&!latest->live)surface.closeRouting(); // host catalog/scan remains available offline
            refreshAvailability();visibleRefresh();
        }
        void visibleRefresh(){
            if(!isShowing())return;
            syncSubscriptions();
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
        void service(){
            syncSubscriptions();
            if(!active)return;
            bridge->pump();
            armix::remote::BrowserTransportAck ack;
            while(client->takeBrowserTransportAck(ack))if(ack.ticket==browserTicket){
                browserTicket=0;browserReceipt=ack.result;
            }
            armix::remote::PlayerTransportAck playerAck;
            while(client->takePlayerTransportAck(playerAck))if(playerAck.ticket==playerTicket){
                playerTicket=0;playerReceipt=playerAck.result;
            }
            if(workflow==Workflow::browser&&isShowing())refreshBrowser();
            armix::remote::SceneAck sceneAck;
            while(client->takeSceneAck(sceneAck))if(sceneAck.ticket==sceneTicket){sceneTicket=0;sceneReceipt=sceneAck.result;}
            if(workflow==Workflow::player&&isShowing())refreshPlayer();
            if(workflow==Workflow::scenes&&isShowing())refreshScenes();
            armix::remote::DlmsAck dlmsAck;
            while(client->takeDlmsAck(dlmsAck))if(dlmsAck.ticket==dlmsTicket){dlmsTicket=0;dlmsLastAccepted=dlmsAck.accepted;dlmsResultKnown=true;}
            if(workflow==Workflow::dlms&&isShowing())refreshDlms();
            armix::remote::RecordAck recordAck;
            while(client->takeRecordAck(recordAck))if(recordAck.ticket==recordTicket){recordTicket=0;recordReceipt=recordAck.result;}
            if((workflow==Workflow::record||recordWatch)&&isShowing())refreshRecord();
        }
        void resized()override{
            auto r=getLocalBounds();auto h=r.removeFromTop(headerHeight).reduced(10,7);
            end.setBounds(h.removeFromRight(106));
            auto bar=r.removeFromTop(tabHeight);
            // Paint overlap in the parent (same as the original mixer);
            // hit rectangles never overlap, at minimum 760px all ten fit.
            const auto advance=std::min(NativeWorkflowTab::designAdvance,
                std::max(0,bar.getWidth()-NativeWorkflowTab::overlap)/int(tabs().size()));
            for(auto* tab:tabs())
                tab->setBounds(bar.removeFromLeft(advance).withSizeKeepingCentre(advance,NativeWorkflowTab::svgHeight));
            surface.setBounds(r);
            ribbon.setBounds(r.withHeight(std::min(r.getHeight(),NativeMixerBank::workflowRibbonHeight)));
            layoutCommands();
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
            auto caption=header.reduced(13,0).withTrimmedRight(116);
            auto status=caption.removeFromRight(std::min(91,caption.getWidth()/3));
            g.drawFittedText("ArSonMix Remote  |  "+identity,caption,juce::Justification::centredLeft,1,.78f);
            g.setColour(juce::Colour(silver?(active?0xff18604c:0xff9c3239):(active?0xff9eddb7:0xfff3a6a6)));
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,true));
            // Only actual connection state, no fabricated local audio status.
            g.drawFittedText(active?"Terhubung":"Terputus",status,juce::Justification::centredRight,1,.8f);
            const auto rail=getLocalBounds().withTrimmedTop(headerHeight).withHeight(tabHeight);
            g.setColour(juce::Colour(0xff101519));g.fillRect(rail);
            const auto all=tabs();for(auto it=all.rbegin();it!=all.rend();++it)(*it)->paintFace(g);
            g.setColour(juce::Colour(0xff2fa9c8));g.drawHorizontalLine(rail.getBottom()-1,0,float(getWidth()));
        }
    private:
        class Ribbon final:public juce::Component {
            void paint(juce::Graphics& g)override{armix::ribbon_glass::drawDesktopRibbon(g,getLocalBounds());}
        };
        std::array<NativeWorkflowTab*,10> tabs(){return {&mixerTab,&browserTab,&ioTab,&fxTab,&routingTab,&scenesTab,&playerTab,&recordTab,&dlmsTab,&remoteTab};}
        std::array<juce::TextButton*,12> commands(){return {&io,&routes,&channels,&plugins,&wire,&sof,&sceneBrowse,&sceneSave,&sceneRecall,&dlmsPrepare,&recordStart,&recordStop};}
        std::array<prism::OpticalKey*,4> playerKeys(){return {&playerPrevious,&playerToggle,&playerStop,&playerNext};}
        std::array<juce::TextEditor*,3> dlmsFields(){return {&dlmsGain,&dlmsDelay,&dlmsCeiling};}
        std::array<juce::Label*,3> dlmsLabels(){return {&dlmsGainLabel,&dlmsDelayLabel,&dlmsCeilingLabel};}
        bool live()const noexcept{return active&&latest&&latest->live;}
        bool hasFxCatalog()const{return active&&latest&&latest->data.getProperty("remoteFxCatalog",{}).isObject();}
        void selectWorkflow(Workflow next,bool present=true){
            if(next!=workflow){
                if(workflow==Workflow::routing)surface.closeRouting();
                workflow=next;
            }
            for(auto* tab:tabs())tab->setToggleState(tab->workflow()==workflow,juce::dontSendNotification);
            if(workflow!=Workflow::record)ribbonStatus.setColour(juce::Label::textColourId,juce::Colour(0xffc1d6dc));
            surface.setMixerRibbonVisible(workflow==Workflow::mixer);
            ribbon.setVisible(workflow!=Workflow::mixer);
            layoutCommands();syncSubscriptions();refreshAvailability();
            repaint(getLocalBounds().withTrimmedTop(headerHeight).withHeight(tabHeight));
            if(present&&workflow==Workflow::audioIo&&active&&deviceAvailable&&onDevice)onDevice();
        }
        void layoutCommands(){
            auto lane=ribbon.getLocalBounds().reduced(13,7);
            // Resize does not hide and re-show the very same controls.
            // Only an actual workflow transition changes their visibility.
            const auto place=[&](juce::Component& button,int width){
                button.setBounds(lane.removeFromLeft(std::min(width,lane.getWidth())));lane.removeFromLeft(std::min(7,lane.getWidth()));
            };
            const bool ioMode=workflow==Workflow::audioIo,routeMode=workflow==Workflow::routing;
            const bool fxMode=workflow==Workflow::fx,browserMode=workflow==Workflow::browser,playerMode=workflow==Workflow::player;
            io.setVisible(ioMode);channels.setVisible(ioMode||routeMode);routes.setVisible(routeMode);
            wire.setVisible(routeMode);sof.setVisible(routeMode);plugins.setVisible(fxMode);
            browserToggle.setVisible(browserMode);
            const bool sceneMode=workflow==Workflow::scenes;
            sceneChoices.setVisible(sceneMode);sceneBrowse.setVisible(sceneMode);sceneSave.setVisible(sceneMode);sceneRecall.setVisible(sceneMode);
            const bool dlmsMode=workflow==Workflow::dlms;const bool showDlmsFields=dlmsMode&&!dlmsPrepareMode;
            dlmsPrepare.setVisible(dlmsMode&&dlmsPrepareMode);dlmsChoices.setVisible(showDlmsFields);
            for(auto* field:dlmsFields())field->setVisible(showDlmsFields);for(auto* label:dlmsLabels())label->setVisible(showDlmsFields);
            for(auto* key:playerKeys())key->setVisible(playerMode);
            const bool recordMode=workflow==Workflow::record;recordStart.setVisible(recordMode);recordStop.setVisible(recordMode);
            if(ioMode){place(io,103);place(channels,100);}
            else if(routeMode){place(routes,104);place(wire,118);place(sof,94);place(channels,100);}
            else if(fxMode)place(plugins,123);
            else if(browserMode)place(browserToggle,lane.getHeight());
            else if(playerMode)for(auto* key:playerKeys())place(*key,lane.getHeight());
            else if(recordMode){place(recordStart,92);place(recordStop,74);}
            else if(sceneMode){place(sceneChoices,juce::jlimit(140,245,lane.getWidth()/3));place(sceneBrowse,86);place(sceneSave,94);place(sceneRecall,76);}
            else if(dlmsMode&&dlmsPrepareMode)place(dlmsPrepare,118);
            else if(dlmsMode){place(dlmsChoices,155);place(dlmsGainLabel,48);place(dlmsGain,65);place(dlmsDelayLabel,54);place(dlmsDelay,65);place(dlmsCeilingLabel,62);place(dlmsCeiling,65);}
            ribbonStatus.setBounds(lane);
        }
        void ribbonNotice(juce::String next){
            if(ribbonStatus.getText()!=next)ribbonStatus.setText(std::move(next),juce::dontSendNotification);
        }
        void refreshAvailability(){
            const bool connected=active&&latest&&latest->data.isObject();
            surface.setEnabled(connected);
            // Viewing/navigation remains independent of live audio authority.
            // Only actual operations are enabled by host capabilities.
            ioTab.setEnabled(true); // tab navigation never grants hardware authority
            io.setEnabled(active&&deviceAvailable&&bool(onDevice));
            channels.setEnabled(active&&rosterAvailable&&bool(onRoster));
            routes.setEnabled(live());wire.setEnabled(live());sof.setEnabled(live());
            plugins.setEnabled(hasFxCatalog());
            refreshBrowser();refreshPlayer();refreshScenes();refreshDlms();refreshRecord();
            end.setEnabled(active);
            if(!active){ribbonNotice("Koneksi berakhir");return;}
            switch(workflow){
                case Workflow::mixer:ribbonNotice({});break;
                case Workflow::audioIo:ribbonNotice(deviceAvailable?"Pengaturan perangkat host":"Pengaturan I/O belum tersedia");break;
                case Workflow::routing:ribbonNotice(live()?"Routing host":"Hubungkan perangkat audio terlebih dahulu");break;
                case Workflow::fx:ribbonNotice(hasFxCatalog()?"Katalog FX host":"Katalog FX belum tersedia");break;
                case Workflow::browser:case Workflow::player:case Workflow::scenes:case Workflow::dlms:case Workflow::record:break; // already refreshed above
                case Workflow::remote:ribbonNotice("Sesi bantuan aktif");break;
                default:ribbonNotice("Kontrol host belum tersedia");break;
            }
        }
        void syncSubscriptions(){
            const bool want=active&&isShowing()&&workflow==Workflow::browser;
            if(want!=browserSubscribed){
                browserSubscribed=want;client->selectBrowserTransport(want);
            }
            const bool wantPlayer=active&&isShowing()&&workflow==Workflow::player;
            if(wantPlayer!=playerSubscribed){playerSubscribed=wantPlayer;client->selectPlayerTransport(wantPlayer);}
            const bool wantScenes=active&&isShowing()&&workflow==Workflow::scenes;
            if(wantScenes!=sceneSubscribed){sceneSubscribed=wantScenes;client->selectScenes(wantScenes);}
            const bool wantDlms=active&&isShowing()&&workflow==Workflow::dlms;
            if(wantDlms!=dlmsSubscribed){dlmsSubscribed=wantDlms;client->selectDlms(wantDlms);}
            const bool wantRecord=active&&isShowing()&&(workflow==Workflow::record||recordWatch||recordTicket);
            if(wantRecord!=recordSubscribed){recordSubscribed=wantRecord;client->selectRecord(wantRecord);}
        }
        void refreshBrowser(){
            using Result=armix::remote::BrowserTransportResult;
            const auto view=client->browserTransportView();
            const bool available=active&&client->browserTransportAvailable()&&bool(view);
            browserToggle.setEnabled(available&&view->ready&&!view->busy&&!browserTicket);
            if(workflow!=Workflow::browser)return;
            if(!active){ribbonNotice("Koneksi berakhir");return;}
            if(!available){ribbonNotice("Kontrol Browser belum tersedia");return;}
            if(browserTicket||view->busy){ribbonNotice("Menunggu konfirmasi Browser");return;}
            if(!view->ready){ribbonNotice("Buka Browser dan mulai media di host");return;}
            const bool sameReceipt=browserWorkspace==view->workspace&&browserContext==view->context;
            const auto result=sameReceipt&&browserReceipt!=Result::idle?browserReceipt:view->result;
            switch(result){
                case Result::playing:ribbonNotice("Browser: perintah Play berhasil");break;
                case Result::paused:ribbonNotice("Browser: perintah Pause berhasil");break;
                case Result::rejected:case Result::blocked:ribbonNotice("Browser menolak perintah");break;
                case Result::outcomeUnknown:ribbonNotice("Browser belum memberi konfirmasi");break;
                default:ribbonNotice("Browser host siap");break;
            }
        }
        void submitPlayer(armix::remote::PlayerTransportOperation op){
            if(!active||workflow!=Workflow::player||playerTicket)return;
            const auto view=client->playerTransportView();
            if(!view||view->busy||!view->allows(op))return;
            playerTicket=client->submitPlayerTransport(op);
            if(playerTicket){playerWorkspace=view->workspace;playerContext=view->context;playerReceipt=armix::remote::PlayerTransportResult::idle;}
            refreshPlayer();
        }
        void refreshPlayer(){
            using Op=armix::remote::PlayerTransportOperation;
            using State=armix::remote::PlayerTransportState;
            using Result=armix::remote::PlayerTransportResult;
            const auto view=client->playerTransportView();
            const bool available=active&&client->playerTransportAvailable()&&bool(view);
            const bool playing=available&&view->state==State::playing;
            if(playerPlaying!=playing){playerPlaying=playing;playerToggle.setButtonText(playing?"Pause":"Play");playerToggle.showPause(playing);}
            const bool ready=available&&!view->busy&&!playerTicket;
            playerPrevious.setEnabled(ready&&view->allows(Op::previous));
            playerNext.setEnabled(ready&&view->allows(Op::next));
            playerStop.setEnabled(ready&&view->allows(Op::stop));
            playerToggle.setEnabled(ready&&view->allows(playing?Op::pause:Op::play));
            if(workflow!=Workflow::player)return;
            if(!active){ribbonNotice("Koneksi berakhir");return;}
            if(!available){ribbonNotice("Kontrol Player belum tersedia");return;}
            if(playerTicket||view->busy){ribbonNotice("Menunggu konfirmasi Player");return;}
            const bool sameReceipt=playerWorkspace==view->workspace&&playerContext==view->context;
            if(sameReceipt&&playerReceipt==Result::outcomeUnknown){ribbonNotice("Player belum memberi konfirmasi");return;}
            if(sameReceipt&&(playerReceipt==Result::rejected||playerReceipt==Result::superseded)){ribbonNotice("Perintah Player tidak diterapkan");return;}
            switch(view->state){
                case State::playing:ribbonNotice("Player sedang berjalan");break;
                case State::paused:ribbonNotice("Player dijeda");break;
                case State::preparing:ribbonNotice("Menyiapkan Player");break;
                case State::empty:ribbonNotice("Belum ada media di Player host");break;
                case State::error:ribbonNotice("Player mengalami kendala");break;
                default:ribbonNotice("Player host siap");break;
            }
        }
        std::uint64_t selectedSceneToken()const noexcept{
            const auto i=sceneChoices.getSelectedId()-1;
            return i>=0&&std::size_t(i)<sceneRows.size()?sceneRows[std::size_t(i)].token:0;
        }
        void submitScene(armix::remote::SceneAction action,std::uint64_t token=0){
            if(!active||workflow!=Workflow::scenes||sceneTicket)return;
            const auto view=client->sceneView();if(!view||!view->allows(action,token))return;
            sceneTicket=client->submitSceneAction(action,token);
            if(sceneTicket)sceneReceipt=armix::remote::SceneResult::idle;
            refreshScenes();
        }
        void refreshScenes(){
            using Action=armix::remote::SceneAction;using Result=armix::remote::SceneResult;
            const auto view=client->sceneView();
            const bool available=active&&client->sceneViewAvailable()&&bool(view);
            const bool ready=available&&!view->busy&&!sceneTicket;
            if(workflow==Workflow::scenes&&available){
                const auto& rows=view->rows;
                const bool changed=rows.size()!=sceneRows.size()||!std::equal(rows.begin(),rows.end(),sceneRows.begin(),
                    [](const auto& a,const auto& b){return a.token==b.token&&a.name==b.name&&a.needsRecovery==b.needsRecovery;});
                if(changed){
                    const auto old=selectedSceneToken();sceneRows=rows;sceneChoices.clear(juce::dontSendNotification);
                    int i=0,keep=0;
                    for(const auto& row:sceneRows){sceneChoices.addItem(row.name+(row.needsRecovery?" (Recovery)":""),++i);if(row.token==old)keep=i;}
                    sceneChoices.setSelectedId(keep,juce::dontSendNotification);
                }
            }
            sceneChoices.setEnabled(ready&&view->verifiedList);
            sceneBrowse.setEnabled(ready&&view->allows(Action::browse));
            sceneSave.setEnabled(ready&&view->allows(Action::save));
            sceneRecall.setEnabled(ready&&selectedSceneToken()&&view->allows(Action::recall,selectedSceneToken()));
            if(workflow!=Workflow::scenes)return;
            if(!active){ribbonNotice("Koneksi berakhir");return;}
            if(!available){ribbonNotice("Kontrol Scenes belum tersedia");return;}
            if(sceneTicket||view->busy){ribbonNotice("Menunggu konfirmasi Scenes");return;}
            if(sceneReceipt==Result::outcomeUnknown){ribbonNotice("Status belum diketahui; Browse untuk cek");return;}
            if(sceneReceipt==Result::rejected){ribbonNotice("Operasi Scenes ditolak oleh host");return;}
            if(!view->outputsDisarmed){ribbonNotice("Browse tersedia; output harus dinonaktifkan sebelum Save/Recall");return;}
            if(sceneReceipt==Result::accepted){ribbonNotice("Operasi Scenes selesai");return;}
            ribbonNotice(view->verifiedList?"Pilih Show":"Browse Show host");
        }
        std::uint64_t selectedDlmsToken()const noexcept{
            const auto i=dlmsChoices.getSelectedId()-1;
            return i>=0&&std::size_t(i)<dlmsRows.size()?dlmsRows[std::size_t(i)].token:0;
        }
        void submitDlms(juce::TextEditor& field,armix::remote::DlmsField kind){
            if(!active||workflow!=Workflow::dlms||dlmsTicket)return;
            const auto token=selectedDlmsToken();const auto view=client->dlmsView();
            if(!token||!view||!view->editable)return;
            const auto raw=field.getText().trim().toStdString();double value=0.;
            const auto parsed=std::from_chars(raw.data(),raw.data()+raw.size(),value);
            if(parsed.ec!=std::errc{}||parsed.ptr!=raw.data()+raw.size()||!std::isfinite(value)){
                ribbonNotice("Masukkan angka yang benar");return;
            }
            using Kind=armix::remote::DlmsField;
            const double lo=kind==Kind::delay?0.:-60.;
            const double hi=kind==Kind::gain?6.:kind==Kind::delay?500.:0.;
            if(value<lo||value>hi){ribbonNotice("Nilai di luar rentang");return;}
            dlmsTicket=client->submitDlms(kind,token,value);dlmsResultKnown=false;
            if(!dlmsTicket){ribbonNotice("Pengaturan DLMS belum diterima");return;}
            refreshDlms();
        }
        void refreshDlms(){
            const auto view=client->dlmsView();
            const bool available=active&&client->dlmsAvailable()&&bool(view);
            const bool prepareMode=available&&view->preparable;
            if(dlmsPrepareMode!=prepareMode){dlmsPrepareMode=prepareMode;if(workflow==Workflow::dlms)layoutCommands();}
            dlmsPrepare.setEnabled(prepareMode&&!dlmsTicket);
            if(workflow==Workflow::dlms&&available){
                const auto& rows=view->rows;
                const bool changed=rows.size()!=dlmsRows.size()||!std::equal(rows.begin(),rows.end(),dlmsRows.begin(),
                    [](const auto& a,const auto& b){return a.token==b.token&&a.section==b.section&&a.side==b.side;});
                if(changed){
                    const auto old=selectedDlmsToken();
                    const auto previous=std::find_if(dlmsRows.begin(),dlmsRows.end(),[&](const auto& x){return x.token==old;});
                    const int section=previous==dlmsRows.end()?-1:previous->section,side=previous==dlmsRows.end()?-1:previous->side;
                    dlmsRows=rows;dlmsChoices.clear(juce::dontSendNotification);
                    int i=0,keep=0;
                    for(const auto& row:rows){dlmsChoices.addItem("OUT "+juce::String(int(row.token))+"  Band "+juce::String(row.section+1)+(row.side?" R":" L"),++i);if(row.token==old&&row.section==section&&row.side==side)keep=i;}
                    dlmsChoices.setSelectedId(keep,juce::dontSendNotification);
                }else{
                    for(std::size_t i=0;i<rows.size();++i)dlmsRows[i]=rows[i];
                }
            }
            const auto token=selectedDlmsToken();
            const auto row=std::find_if(dlmsRows.begin(),dlmsRows.end(),[&](const auto& x){return x.token==token;});
            const bool ready=available&&view->editable&&!dlmsTicket;
            dlmsChoices.setEnabled(ready&&!dlmsRows.empty());
            for(auto* field:dlmsFields())field->setEnabled(ready&&row!=dlmsRows.end());
            if(workflow!=Workflow::dlms)return;
            if(!active){ribbonNotice("Koneksi berakhir");return;}
            if(!available){ribbonNotice("Kontrol DLMS belum tersedia");return;}
            if(row!=dlmsRows.end()){
                const auto set=[](juce::TextEditor& f,double value){
                    if(!f.hasKeyboardFocus(false)){const juce::String next(value,1);if(f.getText()!=next)f.setText(next,false);}
                };
                set(dlmsGain,row->gainDb);set(dlmsDelay,row->delayMs);set(dlmsCeiling,row->ceilingDbfs);
            }
            if(dlmsTicket){ribbonNotice("Menunggu konfirmasi DLMS");return;}
            if(view->preparable){ribbonNotice("Siapkan desain DLMS host");return;}
            if(!view->editable){ribbonNotice("Desain DLMS host belum dapat diubah");return;}
            if(dlmsResultKnown){ribbonNotice(dlmsLastAccepted?"DLMS diperbarui":"DLMS tidak berubah");return;}
            ribbonNotice(row!=dlmsRows.end()&&!row->limiterEnabled?"Output DLMS · Limiter OFF":"Pengaturan output DLMS");
        }
        void submitRecord(armix::remote::RecordOperation op){
            if(!active||workflow!=Workflow::record||recordTicket)return;
            const auto view=client->recordView();
            if(!view||view->busy||!view->allows(op))return;
            recordTicket=client->submitRecord(op);
            if(recordTicket){recordWorkspace=view->workspace;recordContext=view->context;recordReceipt=armix::remote::RecordResult::idle;recordWatch=true;}
            refreshRecord();
        }
        void refreshRecord(){
            using Op=armix::remote::RecordOperation;using State=armix::remote::RecordState;using Result=armix::remote::RecordResult;
            const auto view=client->recordView();
            const bool available=active&&client->recordViewAvailable()&&bool(view);
            const bool recording=available&&view->state==State::recording;
            const bool paused=available&&view->state==State::paused;
            const bool transition=available&&(view->state==State::starting||view->state==State::stopping);
            // Only actual host capture state drives presentation (never the
            // pressed Start button). An active host recording remains
            // observable across tabs, but not when the remote window hides.
            if(!active)recordWatch=false;
            else if(available)recordWatch=recording||paused||transition||recordTicket;
            else if(!recordTicket&&workflow!=Workflow::record)recordWatch=false;
            recordTab.setActivityIndicator(recording||paused);
            recordStart.setToggleState(recording||paused,juce::dontSendNotification);
            const bool ready=available&&!view->busy&&!recordTicket;
            recordStart.setEnabled(ready&&view->allows(Op::start));
            recordStop.setEnabled(ready&&view->allows(Op::stop));
            if(workflow!=Workflow::record)return;
            const auto color=juce::Colour(recording?0xffff8c83:0xffc1d6dc);
            if(ribbonStatus.findColour(juce::Label::textColourId)!=color)ribbonStatus.setColour(juce::Label::textColourId,color);
            if(!active){ribbonNotice("Koneksi berakhir");return;}
            if(!available){ribbonNotice("Record belum tersedia pada host");return;}
            if(recordTicket||view->busy){ribbonNotice("Menunggu konfirmasi Record");return;}
            const bool same=recordWorkspace==view->workspace&&recordContext==view->context;
            if(same&&recordReceipt==Result::outcomeUnknown){ribbonNotice("Status rekaman belum diketahui");return;}
            if(same&&(recordReceipt==Result::rejected||recordReceipt==Result::superseded)){ribbonNotice("Perintah Record tidak diterapkan");return;}
            if(recording||paused){
                const auto seconds=view->seconds;
                const auto mm=juce::String(juce::int64(seconds/60)).paddedLeft('0',2);
                const auto ss=juce::String(int(seconds%60)).paddedLeft('0',2);
                ribbonNotice((recording?juce::String("REC  "):juce::String("Jeda  "))+mm+":"+ss+"  |  Host");return;
            }
            switch(view->state){
                case State::starting:ribbonNotice("Menyiapkan rekaman host");break;
                case State::stopping:ribbonNotice("Menyelesaikan rekaman host");break;
                case State::ready:ribbonNotice("Proyek host siap direkam");break;
                case State::error:ribbonNotice("Record mengalami kendala");break;
                default:ribbonNotice("Buka proyek rekaman pada host");break;
            }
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
        static constexpr int headerHeight=44,tabHeight=34;
        std::shared_ptr<Helper> client;
        juce::String identity;
        NativeMixerSurface surface;
        std::unique_ptr<Bridge> bridge;
        NativePanelLook look;
        NativeWorkflowTab mixerTab{"Mixer",Workflow::mixer},browserTab{"Browser",Workflow::browser},ioTab{"Audio I/O",Workflow::audioIo},
            fxTab{"Effects",Workflow::fx},routingTab{"Routing",Workflow::routing},scenesTab{"Scenes",Workflow::scenes},
            playerTab{"Player",Workflow::player},recordTab{"Record",Workflow::record},dlmsTab{"DLMS",Workflow::dlms},remoteTab{"Remote",Workflow::remote};
        Workflow workflow=Workflow::mixer;
        Ribbon ribbon;
        juce::Label ribbonStatus;
        juce::TextButton io{"Audio Setup"},routes{"Matrix"},channels{"Channels"},plugins{"Plugin Manager"},
            wire{"WIRE Navigator"},sof{"SOF"},end{"Akhiri"},sceneBrowse{"Browse"},sceneSave{"Save Show"},sceneRecall{"Recall"},dlmsPrepare{"Prepare DLMS"},recordStart{"Record"},recordStop{"Stop"};
        juce::ComboBox sceneChoices;std::vector<armix::remote::SceneRow> sceneRows;
        juce::ComboBox dlmsChoices;std::vector<armix::remote::DlmsOutputRow> dlmsRows;
        juce::Label dlmsGainLabel,dlmsDelayLabel,dlmsCeilingLabel;
        juce::TextEditor dlmsGain,dlmsDelay,dlmsCeiling;
        prism::OpticalKey browserToggle{"Play / Pause",NativeMixerArtworkBinary::player_optical_play_svg,NativeMixerArtworkBinary::player_optical_play_svgSize,19};
        std::shared_ptr<const View> latest,lastDrawable;
        prism::OpticalKey playerPrevious{"Previous",NativeMixerArtworkBinary::player_optical_prev_svg,NativeMixerArtworkBinary::player_optical_prev_svgSize,15},
            playerToggle{"Play",NativeMixerArtworkBinary::player_optical_play_svg,NativeMixerArtworkBinary::player_optical_play_svgSize,19},
            playerStop{"Stop",NativeMixerArtworkBinary::player_optical_stop_svg,NativeMixerArtworkBinary::player_optical_stop_svgSize,19},
            playerNext{"Next",NativeMixerArtworkBinary::player_optical_next_svg,NativeMixerArtworkBinary::player_optical_next_svgSize,15};
        bool active=false,deviceAvailable=false,rosterAvailable=false,browserSubscribed=false,playerSubscribed=false,playerPlaying=false,sceneSubscribed=false,dlmsSubscribed=false,dlmsResultKnown=false,dlmsLastAccepted=false,dlmsPrepareMode=false,recordSubscribed=false,recordWatch=false;
        std::uint64_t browserTicket=0,playerTicket=0,sceneTicket=0,dlmsTicket=0,browserWorkspace=0,browserContext=0,playerWorkspace=0,playerContext=0,recordTicket=0,recordWorkspace=0,recordContext=0;
        armix::remote::RecordResult recordReceipt=armix::remote::RecordResult::idle;
        armix::remote::SceneResult sceneReceipt=armix::remote::SceneResult::idle;
        armix::remote::PlayerTransportResult playerReceipt=armix::remote::PlayerTransportResult::idle;
        armix::remote::BrowserTransportResult browserReceipt=armix::remote::BrowserTransportResult::idle;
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
