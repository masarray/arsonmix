// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeMixerPilotWindow.h"
#include "NativeRemoteHelpCoordinator.h"
#include "../src/EmbeddedInterLookAndFeel.h"
#include <iostream>
#include <cstdlib>
using namespace armix::native_mixer;
namespace {
void require(bool ok,const char* message){if(!ok){std::cerr<<message<<'\n';std::abort();}}
NativeFaderPanel* firstFader(juce::Component& c){
    if(auto* f=dynamic_cast<NativeFaderPanel*>(&c))return f;
    for(int i=0;i<c.getNumChildComponents();++i)if(auto* f=firstFader(*c.getChildComponent(i)))return f;
    return nullptr;
}
void keys(juce::Component& c,std::vector<HardwareKey*>& out){
    if(auto* key=dynamic_cast<HardwareKey*>(&c);key&&key->getTitle()=="MUTE")out.push_back(key);
    for(int i=0;i<c.getNumChildComponents();++i)keys(*c.getChildComponent(i),out);
}
void png(juce::Component& c,const juce::File& f){
    auto image=c.createComponentSnapshot(c.getLocalBounds(),true,1.f);
    require(image.isValid()&&image.getWidth()==c.getWidth(),"actual native raster");
    auto out=f.createOutputStream();require(bool(out),"raster stream");
    require(juce::PNGImageFormat().writeImageToStream(image,*out),"PNG write");
}
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    armix::ui::EmbeddedInterLookAndFeel typography;typography.install();
    require(argc==2,"output folder");
    const juce::File out(juce::String::fromUTF8(argv[1]));
    NativeMixerHostSurface mixer([](juce::var){});
    juce::DocumentWindow parent("Native test mixer",juce::Colours::black,0);
    parent.setContentNonOwned(&mixer,false);parent.centreWithSize(1120,700);parent.setVisible(true);
    mixer.setSize(1120,700);
    auto& art=mixer.nativeSurface().artwork();
    NativeRemoteHelpCoordinator coordinator(mixer,art,[]{return juce::var{};},[](const juce::var&){});
    mixer.setRemoteHelpToolbar(&coordinator.toolbar());
    require(coordinator.toolbar().isVisible()&&!coordinator.toolbar().getBounds().isEmpty(),"real host toolbar mounted");
    auto popup=[]()->juce::DocumentWindow*{
        for(int i=0;i<juce::TopLevelWindow::getNumTopLevelWindows();++i)
            if(auto* w=dynamic_cast<juce::DocumentWindow*>(juce::TopLevelWindow::getTopLevelWindow(i));w&&w->getName()=="ArSonLink")return w;
        return nullptr;
    };
    coordinator.open();auto* first=popup();require(first&&first->isVisible(),"actual modeless owner popup");
    coordinator.open();require(popup()==first,"duplicate open retained same native window");
    first->closeButtonPressed();require(!first->isVisible(),"close hides, not destroys");
    coordinator.open();require(popup()==first&&first->isVisible(),"reopen same native owner window");
    first->closeButtonPressed();
    // Local physical gesture owner is queried by exact strip parameter and edge.
    NativeFaderPanel fader(art);fader.setSize(180,360);
    FaderProjection a;a.channel=1;a.db=-10;a.available=true;a.readable=true;
    a.meterEpoch=2;a.meterWorkspace=3;a.roster=4;fader.setAccepted(a);
    auto source=juce::Desktop::getInstance().getMainMouseSource();
    const auto now=juce::Time::getCurrentTime();const auto start=fader.travel().getCentre();
    auto event=[&](bool pressed){return juce::MouseEvent(source,start,juce::ModifierKeys(pressed?juce::ModifierKeys::leftButtonModifier:0),
        0,0,0,0,0,&fader,&fader,now,start,now,1,false);};
    fader.mouseDown(event(true));
    require(fader.localGestureOwns(1,0)&&!fader.localGestureOwns(2,0)&&!fader.localGestureOwns(1,9),"only exact local fader target held");
    fader.mouseUp(event(false));require(!fader.localGestureOwns(1,0),"release unlocks exact target");
    fader.mouseDown(event(true));fader.cancelGesture();require(!fader.localGestureOwns(1,0),"cancel unlocks target");

    NativeRemoteHelpPanel owner(art);owner.setSize(492,464);
    armix::remote::HelpPresentation presentation;RemoteHelpViewData data;
    owner.refresh(true,true,presentation,data,NativeRemoteHelpPresentation::Side::owner,false);
    png(owner,out.getChildFile("arsonlink-owner.png"));

    NativeRemoteMixerDeck deck(art);deck.setSize(920,620);
    RemoteMixerSnapshot s;s.session=1;s.revision=1;s.live=true;
    for(std::uint64_t id=1;id<=5;++id){
        RemoteMixerRow row;row.channel=id;row.name=id==1?juce::String("MIC"):id==2?juce::String("Browser"):id==5?juce::String("MAIN"):juce::String("Channel ")+juce::String(int(id));row.role=id==5?"MAIN":"INPUT";
        row.faderDb=-float(id*2);row.pan=0;row.known=true;row.canFader=true;row.canMute=true;
        row.canPan=id!=5;row.canSolo=id!=5;row.stereo=id==2||id==5;
        if(id!=3){row.peakL=-float(8+id*3);if(row.stereo)row.peakR=-float(10+id*2);}
        s.rows.push_back(std::move(row));
    }
    int commands=0;std::vector<std::uint64_t> commanded;
    deck.onControl=[&](std::uint64_t id,armix::remote::Operation op,std::variant<double,bool> value){
        require(op==armix::remote::Operation::mute&&value==std::variant<double,bool>(true),"actual MUTE event typed");
        commanded.push_back(id);++commands;return std::uint64_t(commands);
    };
    deck.observe(s);require(commands==0,"actual readback has no intent feedback");
    std::vector<HardwareKey*> muteKeys;keys(deck,muteKeys);
    require(muteKeys.size()==5&&muteKeys[0]->isEnabled()&&muteKeys[1]->isEnabled(),"actual strip mute keys available");
    muteKeys[0]->onClick();
    require(commands==1&&commanded.back()==1&&muteKeys[0]->acceptedFace()==KeyFace::off,"no optimistic accepted LED");
    require(muteKeys[1]->isEnabled(),"unrelated channel remains interactive during pending native receipt");
    muteKeys[1]->onClick();
    require(commands==2&&commanded.back()==2,"two independent target intents");
    deck.ack(1,true,2);deck.ack(2,false,3);
    require(muteKeys[0]->acceptedFace()==KeyFace::off,"ACK alone not readback");
    auto older=s;s.revision=2;s.rows[0].mute=true;deck.observe(s);
    require(muteKeys[0]->acceptedFace()==KeyFace::on&&muteKeys[1]->acceptedFace()==KeyFace::off,"real accepted vs rejected readback");
    require(!muteKeys[1]->isEnabled(),"ACK2 cannot settle on older ACK1 snapshot");
    s.revision=3;deck.observe(s);require(muteKeys[1]->isEnabled(),"target releases on its required later readback");
    deck.observe(older);require(muteKeys[0]->acceptedFace()==KeyFace::on,"stale snapshot never rolls back accepted LED");
    auto* helperFader=firstFader(deck);require(helperFader!=nullptr,"actual helper native fader");
    double desired=0.;
    deck.onControl=[&](std::uint64_t id,armix::remote::Operation op,std::variant<double,bool> value){
        require(id==1&&op==armix::remote::Operation::faderDb&&std::holds_alternative<double>(value),"helper fader final typed control");
        desired=std::get<double>(value);++commands;return std::uint64_t(commands);
    };
    const auto hfStart=helperFader->travel().getCentre(),hfTarget=hfStart.translated(0.f,-37.f);
    auto hfEvent=[&](juce::Point<float> pt,bool pressed){return juce::MouseEvent(source,pt,juce::ModifierKeys(pressed?juce::ModifierKeys::leftButtonModifier:0),
        0,0,0,0,0,helperFader,helperFader,now,hfStart,now,1,pt!=hfStart);};
    helperFader->mouseDown(hfEvent(hfStart,true));helperFader->mouseDrag(hfEvent(hfTarget,true));
    require(commands==2,"no network command flood while helper fader moves");
    helperFader->mouseUp(hfEvent(hfTarget,false));require(commands==3,"single final helper fader command");
    deck.ack(3,true,4);s.revision=4;s.rows[0].faderDb=float(desired);deck.observe(s);
    require(std::abs(helperFader->displayedDb()-desired)<.01,"actual final fader readback");
    png(deck,out.getChildFile("arsonlink-helper.png"));
    s.revision=5;s.live=false;deck.observe(s);
    require(commands==3&&!muteKeys[0]->isEnabled(),"disconnected state has no new intent and controls disabled");
    png(deck,out.getChildFile("arsonlink-helper-ended.png"));
    mixer.setRemoteHelpToolbar(nullptr);
    parent.clearContentComponent();
    std::cout<<"ARSONLINK_NATIVE_UI_RASTER_LOCAL_FADER_PASS\n";
}
