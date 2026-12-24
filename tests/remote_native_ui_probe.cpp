// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeMixerPilotWindow.h"
#include "NativeRemoteHelpCoordinator.h"
#include "NativeRemoteInviteQr.h"
#include "NativeRemoteMixerDeck.h"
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
    if(auto* key=dynamic_cast<HardwareKey*>(&c);key&&key->getTitle().equalsIgnoreCase("MUTE"))out.push_back(key);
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
    parent.setContentNonOwned(&mixer,false);parent.centreWithSize(1078,890);parent.setVisible(true);
    mixer.setSize(1078,890);
    auto& art=mixer.nativeSurface().artwork();
    // Material is view-local; selecting one skin does not mutate another
    // view's assets. Test optical distinction and horizontal grain
    // in addition to the assembled native helper screenshots below.
    const auto material=[](const HardwareArtwork& artwork,int face){
        juce::Image image(juce::Image::RGB,128,256,true);juce::Graphics g(image);
        const auto b=image.getBounds();
        if(face==0)artwork.drawConsoleChassis(g,b);
        else if(face==1)artwork.drawFaderDeck(g,b);
        else artwork.drawFaderPocket(g,b.toFloat());
        return image;
    };
    const auto localMaterialBefore=material(art,0);
    HardwareArtwork remoteMaterial;remoteMaterial.setSilverSkin(true);
    const auto bodyMetal=material(remoteMaterial,0),seatMetal=material(remoteMaterial,1),pocketMetal=material(remoteMaterial,2);
    const auto localMaterialAfter=material(art,0),localSeat=material(art,1),localPocket=material(art,2);
    const auto tone=[](const juce::Image& image,int x,int y){
        const auto c=image.getPixelAt(x,y);return (int(c.getRed())+int(c.getGreen())+int(c.getBlue()))/3.;
    };
    const auto mean=[&](const juce::Image& image){
        double total=0.;int n=0;
        for(int y=16;y<240;++y)for(int x=16;x<112;++x){total+=tone(image,x,y);++n;}
        return total/n;
    };
    bool localUnchanged=true;double horizontal=0.,vertical=0.,localHorizontal=0.,localVertical=0.;int samples=0;
    for(int y=16;y<239;++y)for(int x=16;x<111;++x){
        localUnchanged=localUnchanged&&localMaterialBefore.getPixelAt(x,y)==localMaterialAfter.getPixelAt(x,y);
        const auto l=tone(bodyMetal,x,y);
        horizontal+=std::abs(l-tone(bodyMetal,x+1,y));vertical+=std::abs(l-tone(bodyMetal,x,y+1));
        const auto local=tone(localMaterialBefore,x,y);
        localHorizontal+=std::abs(local-tone(localMaterialBefore,x+1,y));localVertical+=std::abs(local-tone(localMaterialBefore,x,y+1));++samples;
    }
    require(localUnchanged&&!art.silverSkin(),"remote material leaves local graphite pixels unchanged");
    const auto bodyLevel=mean(bodyMetal),seatLevel=mean(seatMetal),pocketLevel=mean(pocketMetal);
    std::cout<<"ARSONLINK_REMOTE_MATERIAL_LEVELS "<<bodyLevel<<" "<<seatLevel<<" "<<pocketLevel
             <<" GRAIN_XY "<<horizontal/samples<<" "<<vertical/samples<<"\n";
    require(bodyLevel>130.&&bodyLevel<190.&&bodyLevel-seatLevel>15.&&seatLevel-pocketLevel>20.,
            "remote satin chrome hierarchy, recessed deck and pocket");
    require(vertical/samples>2.5&&vertical>horizontal*3.0,
            "visible anisotropic horizontal brushed metal grain");
    const auto graphiteLevel=mean(localMaterialBefore),graphiteSeat=mean(localSeat),graphitePocket=mean(localPocket);
    std::cout<<"ARMIX_LOCAL_MATERIAL_LEVELS "<<graphiteLevel<<" "<<graphiteSeat<<" "<<graphitePocket
             <<" GRAIN_XY "<<localHorizontal/samples<<" "<<localVertical/samples<<"\n";
    require(graphiteLevel>30.&&graphiteLevel<70.&&graphiteLevel-graphiteSeat>6.&&graphiteSeat-graphitePocket>8.,
            "local graphite satin hierarchy and darker milled deck/pocket");
    require(localVertical/samples>.7&&localVertical>localHorizontal*3.,
            "local fine directional brushed grain, no isotropic noise");
    // Continuous base/phase across separately painted body and rail
    // regions, proving no gradient restart or cool overlay causes patchwork.
    const auto continuous=[&](const HardwareArtwork& artwork,const juce::Image& body){
        juce::Image full(juce::Image::RGB,128,256,true),child(juce::Image::RGB,128,128,true);
        juce::Image rail(juce::Image::RGB,128,256,true),socket(juce::Image::RGB,128,256,true);
        {juce::Graphics g(full);artwork.drawChassisMaterial(g,full.getBounds());}
        {juce::Graphics g(child);artwork.drawChassisMaterial(g,child.getBounds(),{0,-128});}
        {juce::Graphics g(rail);drawSectionRailFace(g,artwork,rail.getBounds());}
        {juce::Graphics g(socket);artwork.drawSwitchSocket(g,socket.getBounds());}
        bool aligned=true;double chroma=0.;int n=0;
        for(int y=16;y<112;++y)for(int x=16;x<112;++x){
            aligned=aligned&&child.getPixelAt(x,y)==full.getPixelAt(x,y+128);
            const auto c=rail.getPixelAt(x,y);
            chroma+=std::max({int(c.getRed()),int(c.getGreen()),int(c.getBlue())})-
                    std::min({int(c.getRed()),int(c.getGreen()),int(c.getBlue())});++n;
        }
        require(aligned,"shared brushed-grain origin across child/body has no phase seam");
        require(std::abs(mean(rail)-mean(body))<2.&&chroma/n<5.,
                "section rail matches neutral chassis base, not separate tinted paint");
        require(mean(body)-mean(socket)>=0.&&mean(body)-mean(socket)<14.,
                "switch seat is a shallow neutral shadow of same body");
    };
    continuous(art,localMaterialBefore);continuous(remoteMaterial,bodyMetal);


    auto liveSnapshot=juce::JSON::parse(R"({"schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},"legacyM4":{"routingRevision":"8"},"channelAppearance":{"schema":"arsonmix.native.channel-appearance.v1","revision":"0","readOnly":false,"entries":[]},"graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["CREATE_CHANNEL","CREATE_GROUP","DELETE_CHANNEL","REMOVE_BUS","SET_INPUT_GAIN","SET_INPUT_POLARITY","SET_PROCESSING_FORMAT","SET_FADER","SET_PAN","SET_MUTE","SET_SOLO"]},"channels":[{"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","primaryOutId":"5","fxRackBypassed":false,"controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false,"inputGainDb":0,"polarityInverted":false},"inserts":[]},{"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[{"edgeId":"8","from":"1","to":"5","gainLinear":1,"primaryOutput":true,"enabled":true,"sendEnabled":true,"tap":"POST_FADER"}]}})");
    // Representative *test-only* accepted host graph. It exercises the same
    // projection as the actual remote bank, not a decorative mixer mock.
    auto graph=liveSnapshot.getProperty("graph",{});
    auto hostRows=graph.getProperty("channels",{}),hostEdges=graph.getProperty("edges",{});
    const auto addStrip=[&](int id,const char* name,const char* role,bool stereo,const char* source){
        juce::var row(new juce::DynamicObject());auto& r=*row.getDynamicObject();
        r.setProperty("id",juce::String(id));r.setProperty("name",name);r.setProperty("role",role);
        r.setProperty("processingFormat",stereo?"STEREO":"MONO");r.setProperty("primaryOutId","5");
        r.setProperty("fxRackBypassed",false);
        r.setProperty("controls",juce::JSON::parse(R"({"faderDb":-8,"pan":0,"mute":false,"solo":false,"inputGainDb":0,"polarityInverted":false})"));
        r.setProperty("inserts",juce::var(juce::Array<juce::var>{}));
        if(juce::String(role)=="INPUT"){
            juce::var s(new juce::DynamicObject());s.getDynamicObject()->setProperty("label",source);r.setProperty("source",s);
        }
        hostRows.getArray()->add(row);
        juce::var edge(new juce::DynamicObject());auto& e=*edge.getDynamicObject();
        e.setProperty("edgeId",juce::String(id+100));e.setProperty("from",juce::String(id));e.setProperty("to","5");
        e.setProperty("gainLinear",1);e.setProperty("primaryOutput",true);e.setProperty("enabled",true);e.setProperty("sendEnabled",true);e.setProperty("tap","POST_FADER");
        hostEdges.getArray()->add(edge);
    };
    addStrip(11,"Browser","INPUT",true,"Browser");addStrip(12,"Music","INPUT",true,"Music Player");
    addStrip(13,"Guest MIC","INPUT",false,"IN 2");addStrip(14,"AUX 1","GROUP",true,"");
    addStrip(15,"FX Return","FX_RETURN",true,"");addStrip(16,"Vocal Bus","GROUP",true,"");
    liveSnapshot.getDynamicObject()->setProperty("globalFxBypassed",false);
    liveSnapshot.getProperty("device",{}).getDynamicObject()->setProperty("playbackDevice","Test interface");
    auto mic=(*hostRows.getArray())[0];mic.getDynamicObject()->setProperty("source",juce::JSON::parse(R"({"label":"IN 1"})"));
    mic.getDynamicObject()->setProperty("inserts",juce::JSON::parse(R"([{"id":"fixture-eq","catalogId":"armix.fixture.eq","name":"Parametric EQ","bypassed":false},{"id":"fixture-comp","catalogId":"armix.fixture.comp","name":"Compressor","bypassed":false}])"));
    const auto localVisualSnapshot=juce::JSON::parse(juce::JSON::toString(liveSnapshot,true));
    NativeRemoteHelpCoordinator* ownerCoordinator=nullptr;
    int nativeHelperWrites=0;
    NativeRemoteHelpCoordinator coordinator(mixer,art,[&]{return liveSnapshot;},[&](const juce::var& q){
        require(q.getProperty("operation",{}).toString()=="SET_MUTE"&&
            q.getProperty("targetChannelId",{}).toString()=="1","native full helper canonical channel intent");
        auto rows=liveSnapshot.getProperty("graph",{}).getProperty("channels",{});
        auto controls=rows[0].getProperty("controls",{});
        const auto value=q.getProperty("payload",{}).getProperty("value",{});
        require(value==juce::var(true),"actual MUTE intended state");
        controls.getDynamicObject()->setProperty("mute",value);
        juce::var ack(new juce::DynamicObject());
        ack.getDynamicObject()->setProperty("requestId",q.getProperty("requestId",{}));
        ack.getDynamicObject()->setProperty("status","ACCEPTED");
        ++nativeHelperWrites;require(ownerCoordinator->ack(ack),"actual host receipt");
    },{},[]{
        // The Effects ribbon must be enabled only when the actual host
        // publishes a catalogue. Supply a synthetic host inventory here,
        // not a local manager or a blanket UI capability override.
        return juce::JSON::parse(R"({"builtIns":[{"id":"armix.fixture.eq","name":"Parametric EQ","category":"EQ","showInPicker":true},{"id":"armix.fixture.comp","name":"Compressor","category":"Dynamics","showInPicker":true}],"items":[],"scanning":false})");
    });
    ownerCoordinator=&coordinator;
    mixer.setRemoteHelpWorkspace(&coordinator.workspace(),&coordinator.toolbar());
    mixer.onRemoteWorkspaceOpen=[&]{coordinator.open();};
    mixer.onRemoteWorkspaceClose=[&]{coordinator.close();};
    coordinator.onCloseWorkspace=[&]{mixer.closeRemoteWorkspace();};
    auto find=[&](auto&& self,juce::Component& c,const juce::String& id)->juce::Component*{
        if(c.getComponentID()==id)return &c;
        for(int n=0;n<c.getNumChildComponents();++n)if(auto* found=self(self,*c.getChildComponent(n),id))return found;
        return nullptr;
    };
    auto buttonId=[&](const char* id){return dynamic_cast<juce::Button*>(find(find,mixer,id));};
    auto* remoteTab= [&]()->NativeWorkflowTab*{
        for(int i=0;i<mixer.getNumChildComponents();++i)
            if(auto* tab=dynamic_cast<NativeWorkflowTab*>(mixer.getChildComponent(i));tab&&tab->workflow()==NativeWorkflowTab::Workflow::remote)return tab;
        return nullptr;
    }();
    require(remoteTab&&remoteTab->isVisible()&&!remoteTab->getBounds().isEmpty(),"real Remote top tab");
    require(!coordinator.toolbar().isVisible()&&!coordinator.workspace().isVisible(),"no shared header injection");
    {auto reference=mixer.createComponentSnapshot(mixer.getLocalBounds().withHeight(76),true,1.f);auto outFile=out.getChildFile("arsonlink-mixer-ribbon-reference.png").createOutputStream();require(bool(outFile)&&juce::PNGImageFormat().writeImageToStream(reference,*outFile),"actual canonical mixer ribbon reference");}
    remoteTab->onClick();require(coordinator.toolbar().isVisible()&&coordinator.workspace().isVisible(),"Remote workspace mounted");
    auto checkText=[&](auto&& self,juce::Component& c)->void{
        auto valid=[](const juce::String& text){
            return !text.containsChar(0x00c2)&&!text.containsChar(0x00c3)&&!text.containsChar(0xfffd);
        };
        require(valid(c.getTitle()),"no mojibake accessibility title");
        if(auto* b=dynamic_cast<juce::Button*>(&c))require(valid(b->getButtonText()),"no mojibake button");
        if(auto* l=dynamic_cast<juce::Label*>(&c))require(valid(l->getText()),"no mojibake label");
        for(int i=0;i<c.getNumChildComponents();++i)self(self,*c.getChildComponent(i));
    };
    checkText(checkText,coordinator.workspace());checkText(checkText,coordinator.toolbar());
    require(!buttonId("arsonlink.ask"),"no extra start invitation action");
    auto* ownId=dynamic_cast<juce::TextEditor*>(find(find,mixer,"arsonlink.supportId"));
    auto* ownPassword=dynamic_cast<juce::TextEditor*>(find(find,mixer,"arsonlink.supportPassword"));
    require(ownId&&ownPassword,"actual ID and password fields");
    auto* targetId=dynamic_cast<juce::TextEditor*>(find(find,mixer,"arsonlink.targetId"));
    auto* targetPassword=dynamic_cast<juce::TextEditor*>(find(find,mixer,"arsonlink.targetPassword"));
    require(targetId&&targetPassword,"helper text fields");
    auto auditRibbon=[&]{
        for(auto id:{"arsonlink.mode.help","arsonlink.mode.phone","arsonlink.toolbar.stop"}){
            auto* b=buttonId(id);require(b&&b->isShowing(),"remote desktop ribbon command visible");
            const auto& props=b->getProperties();
            require(bool(props.getWithDefault("armixGlassPill",false))&&bool(props.getWithDefault("armixDesktopV6",false))&&
                    bool(props.getWithDefault("armixRibbonGlass",false)),"existing desktop glass pill paint contract");
            require(b->getHeight()==mixerRibbonControlHeight&&b->getY()==mixerRibbonControlY,"canonical mixer ribbon control geometry");
        }
        require(NativePanelLook::desktopKind(*buttonId("arsonlink.mode.help"))==armix::ribbon_glass::DesktopKey::command&&
                NativePanelLook::desktopKind(*buttonId("arsonlink.mode.phone"))==armix::ribbon_glass::DesktopKey::command,
                "same independent mixer command pill, both modes visible");
    };
    auto auditTextInk=[&](const juce::Image& img,juce::TextEditor& field,juce::uint32 rgb){
        require(field.getJustificationType().testFlags(juce::Justification::verticallyCentred)&&
                field.getJustificationType().testFlags(juce::Justification::left),"single-line field aligns left and vertically centred");
        const auto expected=juce::Colour(rgb);
        const auto box=mixer.getLocalArea(&field,field.getLocalBounds());
        int yMin=box.getHeight(),yMax=-1,count=0;
        for(int y=3;y<box.getHeight()-3;++y)for(int x=5;x<box.getWidth()-5;++x){
            const auto actual=img.getPixelAt(box.getX()+x,box.getY()+y);
            if(std::abs(int(actual.getRed())-int(expected.getRed()))<=14&&
               std::abs(int(actual.getGreen())-int(expected.getGreen()))<=14&&
               std::abs(int(actual.getBlue())-int(expected.getBlue()))<=14){yMin=std::min(y,yMin);yMax=std::max(y,yMax);++count;}
        }
        require(count>=8&&std::abs((yMin+yMax+1)*.5f-box.getHeight()*.5f)<=6.f,"actual field glyph ink vertically centred");
    };
    auto auditFields=[&]{
        const auto img=mixer.createComponentSnapshot(mixer.getLocalBounds(),true,1.f);
        auditTextInk(img,*ownId,0xff81edd3);auditTextInk(img,*ownPassword,0xff81edd3);
        auditTextInk(img,*targetId,0xff839ba5);auditTextInk(img,*targetPassword,0xff839ba5);
        auditRibbon();
    };
    for(int i=0;i<100&&ownPassword->getText().isEmpty();++i){
        coordinator.service(false);juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    }
    require(ownId->getText().length()==10&&ownPassword->getText().length()==8&&
        bool(armix::remote::LanInvite::parseShortSupportCredentials(ownId->getText().toStdString(),ownPassword->getText().toStdString())),"actual support credentials parse");
    require(!ownPassword->isReadOnly()&&ownId->isReadOnly(),"owner password editable, ID read-only");
    auditFields();
    require(!find(find,mixer,"arsonlink.shareLink"),"support has no legacy QR/link");
    auto* copy=buttonId("arsonlink.copyLink");require(copy&&copy->isEnabled(),"copy both actual credentials");
    // Check actual owned UI copy semantics; never log credentials or archive
    // screenshots of a live password. The sanitized sample replaces only
    // the password field in raster output, not controller/session state.
    copy->onClick();juce::String copiedId,copiedPassword;
    require(NativeRemoteHelpPanel::parseSupportClipboard(juce::SystemClipboard::getTextFromClipboard(),copiedId,copiedPassword)&&
        copiedId==ownId->getText()&&copiedPassword==ownPassword->getText(),"clipboard exact credential lines");
    juce::SystemClipboard::copyTextToClipboard({});
    checkText(checkText,coordinator.workspace());
    // Exercise actual editing semantics: accepted snapshots intentionally
    // preserve an unsaved password draft only while its editor owns focus.
    // Programmatic text changes on an unfocused field may legitimately be
    // restored to the accepted credential by a queued refresh.
    parent.toFront(true);ownPassword->grabKeyboardFocus();
    for(int i=0;i<25&&!ownPassword->hasKeyboardFocus(true);++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    require(ownPassword->hasKeyboardFocus(true),"actual owner password editor focused for user edit");
    const auto previousId=ownId->getText(),previousPassword=ownPassword->getText();
    const auto newPassword=previousPassword=="734821"?"834721":"734821";
    ownPassword->setText(newPassword,true);
    require(ownPassword->getText()==newPassword,"actual focused password draft changed");
    copy->onClick();
    require(juce::SystemClipboard::getTextFromClipboard().isEmpty(),"dirty password copy handler rejects immediately before asynchronous UI callback");
    // TextEditor sends its change notification asynchronously on the JUCE
    // message queue. Observe actual disabled state with a bounded wait,
    // rather than assuming CI dispatches inside one fixed 30 ms slice.
    for(int i=0;i<25&&copy->isEnabled();++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    require(!copy->isEnabled()&&ownPassword->getText()==newPassword,"dirty password cannot be copied");
    ownPassword->onReturnKey();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
    require(ownId->isShowing()&&ownPassword->isShowing(),"rotation retains both credential controls without remount");
    for(int i=0;i<150&&(!copy->isEnabled()||ownPassword->getText()!=newPassword);++i){
        coordinator.service(false);juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    }
    require(copy->isEnabled()&&ownPassword->getText()==newPassword&&bool(armix::remote::LanInvite::parseShortSupportCredentials(ownId->getText().toStdString(),newPassword)),"actual password rotation and receipt");
    require(ownId->getText().isNotEmpty(),"actual ID refreshed atomically");
    auto* regenerate=buttonId("arsonlink.regeneratePassword");
    require(regenerate&&regenerate->isEnabled(),"regenerate actual password action");
    regenerate->onClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
    require(ownId->isShowing()&&ownPassword->isShowing(),"regeneration retains both credential controls");
    for(int i=0;i<150&&(!copy->isEnabled()||ownPassword->getText().length()!=8);++i){
        coordinator.service(false);juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    }
    require(copy->isEnabled()&&ownPassword->getText().length()==8&&ownPassword->getText()!=newPassword,
        "regeneration displays fresh host-generated 8-digit credential");
    auto proof=[&](const juce::File& file){
        auto image=mixer.createComponentSnapshot(mixer.getLocalBounds(),true,1.f);
        juce::Graphics g(image);
        auto box=mixer.getLocalArea(ownPassword,ownPassword->getLocalBounds()).reduced(2);
        g.setColour(juce::Colour(0xff090f12));g.fillRect(box);
        g.setColour(juce::Colour(0xff81edd3));g.setFont(18.f);
        g.drawText("TEST PASSWORD - REDACTED",box.reduced(8,0),juce::Justification::centredLeft,true);
        auto out=file.createOutputStream();require(bool(out)&&juce::PNGImageFormat().writeImageToStream(image,*out),"sanitized credential raster");
    };
    proof(out.getChildFile("arsonlink-support-credentials-1078x890.png"));
    mixer.setSize(760,620);require(remoteTab->isVisible()&&remoteTab->getWidth()>0,"Remote tab remains available at narrow width");
    auditFields();
    proof(out.getChildFile("arsonlink-support-credentials-760x620.png"));
    // The visible owner consent must derive from the actual authenticated
    // transport receipt, never a fabricated verification-phrase string.
    auto ownedInvite=armix::remote::LanInvite::parseShortSupportCredentials(ownId->getText().toStdString(),ownPassword->getText().toStdString());
    require(bool(ownedInvite),"actual invitation before incoming consent");
    auto incoming=armix::remote::NativeRemoteHelper::start(*ownedInvite,"Friend test");
    require(bool(incoming),"real short-password incoming helper");
    auto* ownerApprove=buttonId("arsonlink.approve");
    require(ownerApprove,"owner consent component");
    for(int i=0;i<250&&(!ownerApprove->isShowing()||!ownerApprove->isEnabled());++i){
        coordinator.service(false);coordinator.service(true);juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    require(ownerApprove->isShowing()&&ownerApprove->isEnabled(),"authenticated PAKE helper gets real visible consent");
    const auto recordConsentVisible=[](juce::Component& c,auto&& self)->bool{
        if(auto* label=dynamic_cast<juce::Label*>(&c);label&&label->isShowing()&&
            (label->getText().containsIgnoreCase("rekam pada proyek terbuka")||label->getText().containsIgnoreCase("recording in the open project")))return true;
        for(auto* child:c.getChildren())if(self(*child,self))return true;
        return false;
    };
    require(recordConsentVisible(coordinator.workspace(),recordConsentVisible),"owner desktop consent discloses Record on already open host project");
    ownerApprove->onClick();
    for(int i=0;i<250&&incoming->phase()!=armix::remote::HelperPhase::active;++i){
        coordinator.service(false);coordinator.service(true);juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    require(incoming->phase()==armix::remote::HelperPhase::active,"actual owner Approve grants mixer role");
    for(int i=0;i<100&&!incoming->readback();++i){
        coordinator.service(false);coordinator.service(true);juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    require(bool(incoming->readback()),"approved owner supplies canonical readback");
    // Exercise the new actual native mixer surface over the already authenticated
    // helper, including independent artwork and a retained read-only disconnect.
    incoming->selectNativeSnapshot(true);
    for(int i=0;i<200&&(!incoming->nativeSnapshot()||!incoming->nativeSnapshot()->live);++i){
        coordinator.service(false);coordinator.service(true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    auto remoteView=incoming->nativeSnapshot();
    require(remoteView&&remoteView->live,"actual authenticated canonical NVIEW");
    auto remoteProjection=MixerProjection::read(remoteView->data);
    require(remoteProjection&&remoteProjection->channels.size()==8&&mixerMainOutLabel(*remoteProjection,remoteView->data)=="Test interface"&&
        !physicalPatchAdmitted(*remoteProjection,remoteView->data),"actual remote roster/output display without physical patch authority");
    NativeRemoteFullMixerWindow full(incoming,"TEST-HOST");
    full.setSize(1280,1032);full.setSessionActive(true);full.observe(remoteView);full.present();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
    require(full.nativeSurface().visibleStrips()>=5&&full.nativeSurface().artwork().silverSkin()&&!art.silverSkin(),
            "full real native bank and isolated silver artwork");
    png(full,out.getChildFile("arsonlink-native-full-1280.png"));
    full.setSize(1078,890);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
    png(full,out.getChildFile("arsonlink-native-full-1078.png"));
    const auto findWorkflowTab=[&](juce::DocumentWindow& window,const char* id){
        return dynamic_cast<NativeWorkflowTab*>(window.getContentComponent()->findChildWithID(id));
    };
    const auto assertFullTabs=[&](juce::DocumentWindow& window){
        static constexpr const char* ids[]={"arsonlink.full.tab.mixer","arsonlink.full.tab.browser","arsonlink.full.io",
            "arsonlink.full.tab.effects","arsonlink.full.tab.routing","arsonlink.full.tab.scenes","arsonlink.full.tab.player",
            "arsonlink.full.tab.record","arsonlink.full.tab.dlms","arsonlink.full.tab.remote"};
        int right=0,selected=0;
        for(auto id:ids){
            auto* tab=findWorkflowTab(window,id);require(tab&&tab->isShowing()&&tab->getWidth()>=52,
                "each real shared workflow tab remains visible at compact and normal size");
            require(tab->getX()>=right&&tab->getRight()<=window.getContentComponent()->getWidth(),
                "nonoverlapping native tab hit boxes, no clipping");
            right=tab->getRight();selected+=int(tab->getToggleState());
        }
        require(selected==1,"exactly one native remote workflow selected");
    };
    assertFullTabs(full);
    const auto findRemoteControl=[](juce::Component& root,const juce::String& id,auto&& self)->juce::Component*{
        if(root.getComponentID()==id)return &root;
        for(int i=0;i<root.getNumChildComponents();++i)if(auto* c=self(*root.getChildComponent(i),id,self))return c;
        return nullptr;
    };
    auto* browserTab=findWorkflowTab(full,"arsonlink.full.tab.browser");require(browserTab,"browser workflow");
    browserTab->onClick();
    auto* browserControl=findRemoteControl(*full.getContentComponent(),"arsonlink.full.browser.playPause",findRemoteControl);
    require(browserTab->getToggleState()&&browserControl&&browserControl->isShowing()&&!browserControl->isEnabled(),
        "missing host Browser capability is never simulated by local browser");
    png(full,out.getChildFile("arsonlink-native-browser-workflow.png"));
    auto* routingTab=findWorkflowTab(full,"arsonlink.full.tab.routing");routingTab->onClick();
    auto* matrixControl=findRemoteControl(*full.getContentComponent(),"arsonlink.full.routing",findRemoteControl);
    require(matrixControl&&matrixControl->isShowing()&&matrixControl->isEnabled()&&!browserControl->isShowing(),
        "routing ribbon exposes existing actual native matrix, hides previous tools");
    png(full,out.getChildFile("arsonlink-native-routing-workflow.png"));
    auto* fxTab=findWorkflowTab(full,"arsonlink.full.tab.effects");fxTab->onClick();
    auto* pluginControl=findRemoteControl(*full.getContentComponent(),"arsonlink.full.plugins",findRemoteControl);
    require(remoteView->data.getProperty("remoteFxCatalog",{}).getProperty("builtIns",{}).size()==2&&
        pluginControl&&pluginControl->isShowing()&&pluginControl->isEnabled()&&!matrixControl->isShowing(),
        "Effects shows real host-catalog Plugin Manager, no local plugin owner");
    png(full,out.getChildFile("arsonlink-native-effects-workflow.png"));
    auto* playerTab=findWorkflowTab(full,"arsonlink.full.tab.player");playerTab->onClick();
    auto* playerControl=findRemoteControl(*full.getContentComponent(),"arsonlink.full.player.toggle",findRemoteControl);
    require(playerControl&&playerControl->isShowing()&&!playerControl->isEnabled()&&!pluginControl->isShowing(),
        "Player opens shared transport ribbon without a local media owner");
    png(full,out.getChildFile("arsonlink-native-player-workflow.png"));
    auto* scenesTab=findWorkflowTab(full,"arsonlink.full.tab.scenes");scenesTab->onClick();
    auto* sceneControl=findRemoteControl(*full.getContentComponent(),"arsonlink.full.scene.recall",findRemoteControl);
    require(sceneControl&&sceneControl->isShowing()&&!sceneControl->isEnabled()&&!playerControl->isShowing(),
        "Scenes has a real ribbon without invented host scene authority");
    png(full,out.getChildFile("arsonlink-native-scenes-workflow.png"));
    auto* dlmsTab=findWorkflowTab(full,"arsonlink.full.tab.dlms");dlmsTab->onClick();
    auto* dlmsControl=findRemoteControl(*full.getContentComponent(),"arsonlink.full.dlms.gain",findRemoteControl);
    require(dlmsControl&&dlmsControl->isShowing()&&!dlmsControl->isEnabled()&&!sceneControl->isShowing(),
        "DLMS real fields only enabled after host design capability");
    png(full,out.getChildFile("arsonlink-native-dlms-workflow.png"));
    auto* recordWorkflowTab=findWorkflowTab(full,"arsonlink.full.tab.record");recordWorkflowTab->onClick();
    auto* recordControl=findRemoteControl(*full.getContentComponent(),"arsonlink.full.record.start",findRemoteControl);
    auto* recordStopControl=findRemoteControl(*full.getContentComponent(),"arsonlink.full.record.stop",findRemoteControl);
    require(recordControl&&recordStopControl&&recordControl->isShowing()&&recordStopControl->isShowing()&&
        !recordControl->isEnabled()&&!recordStopControl->isEnabled()&&!dlmsControl->isShowing(),
        "Record workflow never invents host recorder/project authority");
    png(full,out.getChildFile("arsonlink-native-record-workflow.png"));
    findWorkflowTab(full,"arsonlink.full.tab.mixer")->onClick();
    require(nativeHelperWrites==0,"tab navigation never mutates host");

    // Same production opposite-skin method, while the real authenticated
    // remote session remains active and the native bank stays intact.
    int skinNotifications=0;
    mixer.onMixerSkinChanged=[&]{++skinNotifications;full.useOppositeSkin(mixer.nativeSurface().artwork());};
    const auto initialStrips=full.nativeSurface().visibleStrips();
    mixer.setMixerSilverSkin(true);
    require(mixer.nativeSurface().silverSkin()&&!full.nativeSurface().silverSkin()&&skinNotifications==1&&
        full.nativeSurface().visibleStrips()==initialStrips&&incoming->phase()==armix::remote::HelperPhase::active,
        "local silver switches existing live remote to graphite without rebuilding controls or session");
    mixer.setMixerSilverSkin(true);require(skinNotifications==1,"same skin selection makes no cache invalidation");
    png(full,out.getChildFile("arsonlink-remote-graphite-1078.png"));
    full.setSize(1280,1032);juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
    png(full,out.getChildFile("arsonlink-remote-graphite-1280.png"));
    std::vector<HardwareKey*> fullMuteKeys;keys(full.nativeSurface(),fullMuteKeys);
    auto actualMute=std::find_if(fullMuteKeys.begin(),fullMuteKeys.end(),[](auto* k){
        for(auto* c=k->getParentComponent();c;c=c->getParentComponent())
            if(auto* strip=dynamic_cast<NativeMixerStrip*>(c))
                return strip->identity()==1&&k->isShowing()&&k->isEnabled()&&k->acceptedFace()==KeyFace::off;
        return false;
    });
    require(actualMute!=fullMuteKeys.end(),"real native MUTE key available");
    (*actualMute)->onClick();
    for(int i=0;i<200&&(*actualMute)->acceptedFace()!=KeyFace::on;++i){
        coordinator.service(false);coordinator.service(true);
        armix::remote::HelperAck receipt;
        while(incoming->takeAck(receipt))full.acceptScalarAck(receipt);
        full.observe(incoming->nativeSnapshot());full.service();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    require(nativeHelperWrites==1&&(*actualMute)->acceptedFace()==KeyFace::on,
        "native full mixer click reaches actual authenticated host exactly once and settles by accepted readback");

    mixer.setMixerSilverSkin(false);
    require(!mixer.nativeSurface().silverSkin()&&full.nativeSurface().silverSkin()&&skinNotifications==2&&
        (*actualMute)->acceptedFace()==KeyFace::on&&incoming->phase()==armix::remote::HelperPhase::active,
        "switch back restores opposite silver without changing accepted remote MUTE or session");
    mixer.onMixerSkinChanged={};


    // Lose the physical audio lease while the authenticated session stays.
    // A newly opened helper window must show the actual detached host graph,
    // not a second local mixer or a blank audio-setup-dependent pane.
    const auto retainedLive=liveSnapshot.clone();
    auto detached=retainedLive.clone();
    auto offlineGraph=detached.getProperty("graph",{}),offlineCaps=offlineGraph.getProperty("capabilities",{});
    offlineCaps.getDynamicObject()->setProperty("callbackOwnsChannelIds",false);
    auto offlineEdges=offlineGraph.getProperty("edges",{});
    if(offlineEdges.isArray())for(auto& edge:*offlineEdges.getArray())
        edge.getDynamicObject()->setProperty("tapStage",edge.getProperty("tap",{}));
    juce::var logical(new juce::DynamicObject());
    auto* document=logical.getDynamicObject();
    document->setProperty("schema","arsonmix.native.logical-mixer.v1");document->setProperty("authority","LOGICAL_ONLY");
    document->setProperty("physicalOutputAdmitted",false);document->setProperty("outputArmed",false);
    document->setProperty("readOnly",false);document->setProperty("workspaceToken","11111111-1111-4111-8111-111111111111");
    document->setProperty("revision",offlineGraph.getProperty("revision",{}));document->setProperty("graph",offlineGraph);
    detached.getDynamicObject()->setProperty("logicalMixer",logical);
    liveSnapshot=detached;
    for(int i=0;i<220;++i){
        coordinator.service(false);coordinator.service(true);
        const auto v=incoming->nativeSnapshot();
        if(v&&!v->live&&v->data.isObject())break;
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    const auto offlineView=incoming->nativeSnapshot();
    require(offlineView&&!offlineView->live&&offlineView->data.isObject(),"real authenticated offline logical NVIEW");
    const auto offlineProjection=MixerProjection::read(offlineView->data);
    require(offlineProjection&&offlineProjection->logicalOnly&&offlineProjection->logicalToken.isEmpty()&&
            !offlineProjection->admitted&&offlineProjection->channels.size()==8,
            "detached host graph visible with no physical or logical edit lease");
    NativeRemoteFullMixerWindow offlineFull(incoming,"TEST-HOST-OFFLINE");
    offlineFull.setBounds(80,80,760,620);offlineFull.setSessionActive(true,true,false);offlineFull.observe(offlineView);offlineFull.present();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
    require(offlineFull.nativeSurface().visibleStrips()>0&&offlineFull.nativeSurface().isEnabled(),
            "new remote window shows real offline mixer and allows presentation navigation");
    auto* header=offlineFull.getContentComponent();
    auto* audioIo=header->findChildWithID("arsonlink.full.io");
    require(audioIo&&audioIo->isShowing()&&audioIo->isEnabled(),"audio setup remains accessible offline");
    assertFullTabs(offlineFull);
    int requestedDevicePanel=0;offlineFull.onOpenDevice()=[&]{++requestedDevicePanel;};
    findWorkflowTab(offlineFull,"arsonlink.full.io")->onClick();
    require(requestedDevicePanel==1,"offline Audio I/O tab opens the actual supplied device port once");
    png(offlineFull,out.getChildFile("arsonlink-native-offline-io-workflow.png"));
    findWorkflowTab(offlineFull,"arsonlink.full.tab.mixer")->onClick();
    const auto dragHeader=[&](juce::Component& h,juce::DocumentWindow& w){
        auto source=juce::Desktop::getInstance().getMainMouseSource();
        const auto previousPointer=source.getScreenPosition();
        const auto time=juce::Time::getCurrentTime();
        const juce::Point<float> start{40,16},finish{65,36};
        const auto event=[&](auto pos,auto mods,bool dragged){
            return juce::MouseEvent(source,pos,mods,0,0,0,0,0,&h,&h,time,start,time,1,dragged);
        };
        const auto before=w.getPosition();
        const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
        // JUCE's desktop ComponentDragger reads MouseInputSource's actual
        // screen position, not the queued MouseEvent coordinate. Move the
        // X11 cursor before each synthetic caption gesture.
        source.setScreenPosition(h.localPointToGlobal(start));
        juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
        h.mouseDown(event(start,left,false));
        source.setScreenPosition(h.localPointToGlobal(finish));
        juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
        h.mouseDrag(event(finish,left,true));
        h.mouseUp(event(finish,juce::ModifierKeys{},true));
        juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
        require(w.getPosition().getDistanceFrom(before)>=10,"actual remote caption drags window");
        source.setScreenPosition(previousPointer);
    };
    dragHeader(*header,offlineFull);
    png(offlineFull,out.getChildFile("arsonlink-native-offline-full.png"));
    liveSnapshot=retainedLive;
    for(int i=0;i<220;++i){
        coordinator.service(false);coordinator.service(true);
        const auto v=incoming->nativeSnapshot();
        if(v&&v->live&&v->revision>offlineView->revision){offlineFull.observe(v);break;}
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    require(incoming->nativeSnapshot()&&incoming->nativeSnapshot()->live&&offlineFull.nativeSurface().visibleStrips()>0&&
            incoming->phase()==armix::remote::HelperPhase::active&&nativeHelperWrites==1,
            "same consent recovers real live mixer after audio returns, without extra remote mutation");
    offlineFull.closeButtonPressed();

    full.closeButtonPressed();require(incoming->phase()==armix::remote::HelperPhase::active,
        "closing helper native window never revokes authorized host");
    full.present();

    auto* ownerStop=buttonId("arsonlink.stop");require(ownerStop&&ownerStop->isShowing()&&ownerStop->isEnabled(),"active owner Stop");
    ownerStop->onClick();
    for(int i=0;i<150&&!incoming->done();++i){coordinator.service(false);coordinator.service(true);juce::MessageManager::getInstance()->runDispatchLoopUntil(20);}
    require(incoming->done(),"actual owner Stop revokes incoming helper");
    full.setSessionActive(false);require(!full.nativeSurface().isEnabled(),"disconnect disables actual native mixer control");full.closeButtonPressed();
    for(int i=0;i<30;++i){coordinator.service(false);juce::MessageManager::getInstance()->runDispatchLoopUntil(20);}
    auto* helpModeButton=buttonId("arsonlink.mode.help");require(helpModeButton,"help workspace action");helpModeButton->onClick();
    for(int i=0;i<150&&(!copy->isEnabled()||ownPassword->getText().isEmpty());++i){
        coordinator.service(false);juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    require(copy->isEnabled()&&ownPassword->getText().length()==8,"reenter help creates new real owner credentials");
    auto* join=buttonId("arsonlink.join");auto* paste=buttonId("arsonlink.pasteCredentials");require(join&&paste&&paste->isEnabled(),"helper form available during own unused invitation");
    // An accidental self-connect is invalid input, not a reason to retire
    // the owner's still-usable invitation.
    juce::SystemClipboard::copyTextToClipboard("ID: "+ownId->getText()+"\nPassword: "+ownPassword->getText());
    paste->onClick();require(join->isEnabled(),"own code pasted for input recovery check");
    join->onClick();
    coordinator.service(false);juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
    require(copy->isEnabled()&&!ownId->getText().isEmpty(),"self-connect retains own working invitation");
    auto friendHost=armix::remote::LanSession::startShortSupport("127.0.0.1");
    require(bool(friendHost),"real friend host starts");
    armix::remote::LanInvite friendInvite;
    for(int i=0;i<150&&!friendHost->invite(friendInvite);++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    require(!friendInvite.sessionId().empty(),"friend credential receipt");
    juce::SystemClipboard::copyTextToClipboard("ID: "+juce::String(friendInvite.sessionId())+"\nPassword: "+juce::String(friendInvite.password()));paste->onClick();
    require(join->isEnabled(),"real credentials accepted in helper form while own invite waits");
    juce::SystemClipboard::copyTextToClipboard({});
    join->onClick();
    for(int i=0;i<250&&friendHost->phase()!=armix::remote::LanPhase::awaitingConsent;++i){
        coordinator.service(false);juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    require(friendHost->phase()==armix::remote::LanPhase::awaitingConsent,"own unused listener retired and real outgoing PAKE reaches friend consent");
    for(int i=0;i<30;++i){coordinator.service(false);juce::MessageManager::getInstance()->runDispatchLoopUntil(20);}
    auto* stop=buttonId("arsonlink.stop");require(stop&&stop->isShowing(),"Stop present");stop->onClick();
    for(int i=0;i<100;++i){coordinator.service(false);juce::MessageManager::getInstance()->runDispatchLoopUntil(10);}
    friendHost->stop();
    require(ownId->getText().isEmpty()&&ownPassword->getText().isEmpty(),"one-use credentials removed after Stop");
    require(NativeRemoteHelpPanel::parseSupportClipboard("ID: TEST-ID\r\nPassword: TEST-PASS\r\n",copiedId,copiedPassword)&&copiedId=="TEST-ID"&&copiedPassword=="TEST-PASS","clipboard CRLF");
    require(!NativeRemoteHelpPanel::parseSupportClipboard("ID: x\nPassword: y\nextra",copiedId,copiedPassword)&&copiedId=="TEST-ID","clipboard rejects extra lines, outputs intact");
    auto* phone=buttonId("arsonlink.mode.phone");require(phone&&phone->isShowing(),"separate HP context");
    phone->onClick();require(!ownId->isShowing()&&!ownPassword->isShowing(),"HP context does not leak support credentials");
    auto* phoneStart=buttonId("arsonlink.phone.start");
    require(phoneStart&&phoneStart->isShowing(),"phone pairing action visible");
    require(phoneStart->isEnabled(),"CI private LAN endpoint supports phone pairing");
    phoneStart->onClick();
    auto panelFind=[&](auto&& self,juce::Component& c)->NativeRemoteHelpPanel*{
        if(auto* panel=dynamic_cast<NativeRemoteHelpPanel*>(&c))return panel;
        for(int n=0;n<c.getNumChildComponents();++n)if(auto* found=self(self,*c.getChildComponent(n)))return found;
        return nullptr;
    };
    auto* phonePanel=panelFind(panelFind,coordinator.workspace());require(phonePanel,"phone presentation");
    for(int i=0;i<100&&phonePanel->phoneQrBounds().isEmpty();++i){
        coordinator.service(false);juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    }
    require(!phonePanel->phoneQrBounds().isEmpty()&&!ownId->isShowing()&&!ownPassword->isShowing(),"real phone-only QR");
    // Independently decode the actual full raster privately, then discard
    // private files from CI. Public preview uses a synthetic same-schema QR.
    auto phoneProof=[&](const juce::String& size){
        png(mixer,out.getChildFile("private-phone-test-"+size+".png"));
        auto image=mixer.createComponentSnapshot(mixer.getLocalBounds(),true,1.f);
        const auto box=mixer.getLocalArea(phonePanel,phonePanel->phoneQrBounds());
        auto placeholder=makeRemoteInviteQr("arsonremote://192.168.1.8:43123/v1#"+juce::String::repeatedString("a",64)+":"+juce::String::repeatedString("b",32));
        require(placeholder.isValid(),"synthetic non-live QR for published raster");
        const int factor=std::min(box.getWidth()/placeholder.getWidth(),box.getHeight()/placeholder.getHeight());
        require(factor>0,"phone QR integer module rendering");
        juce::Graphics g(image);g.setColour(juce::Colours::white);g.fillRect(box);
        g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        g.drawImage(placeholder,box.withSizeKeepingCentre(placeholder.getWidth()*factor,placeholder.getHeight()*factor).toFloat(),juce::RectanglePlacement::stretchToFit);
        auto stream=out.getChildFile("arsonlink-phone-qr-"+size+".png").createOutputStream();
        require(bool(stream)&&juce::PNGImageFormat().writeImageToStream(image,*stream),"safe phone preview");
    };
    phoneProof("760x620");mixer.setSize(1078,890);phoneProof("1078x890");
    // Decode the actual displayed phone QR without printing its token.
    juce::ChildProcess decoder;
    require(decoder.start(juce::StringArray{"zbarimg","--quiet","--raw",out.getChildFile("private-phone-test-1078x890.png").getFullPathName()},
                          juce::ChildProcess::wantStdOut),"actual phone QR decoder starts");
    require(decoder.waitForProcessToFinish(3000)&&decoder.getExitCode()==0,"actual phone QR decodes in probe");
    const auto decoded=decoder.readAllProcessOutput().trim();
    auto mobileInvite=armix::remote::LanInvite::parsePhoneLink(decoded.toStdString());
    require(bool(mobileInvite),"decoded actual phone role invitation");
    auto mobile=armix::remote::NativeRemoteHelper::start(*mobileInvite,"Test phone");
    require(bool(mobile),"actual phone-role client starts");
    for(int i=0;i<250&&(!ownerApprove->isShowing()||!ownerApprove->isEnabled());++i){
        coordinator.service(false);coordinator.service(true);juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    require(ownerApprove->isShowing()&&ownerApprove->isEnabled(),"authenticated phone gets separate visible consent");
    ownerApprove->onClick();
    for(int i=0;i<250&&(!mobile->readback()||mobile->phase()!=armix::remote::HelperPhase::active);++i){
        coordinator.service(false);coordinator.service(true);juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    const auto phoneReadback=mobile->readback();
    require(mobile->phase()==armix::remote::HelperPhase::active&&phoneReadback&&
        !phoneReadback->rows.empty(),"actual phone-role approved readback");
    require(std::none_of(phoneReadback->rows.begin(),phoneReadback->rows.end(),[](const auto& row){return row.role=="MAIN";}),
        "phone consent excludes MAIN unlike support");
    auto* phoneStop=buttonId("arsonlink.stop");require(phoneStop&&phoneStop->isShowing(),"phone Stop visible");phoneStop->onClick();
    for(int i=0;i<150&&!mobile->done();++i){coordinator.service(false);coordinator.service(true);juce::MessageManager::getInstance()->runDispatchLoopUntil(20);}
    require(phonePanel->phoneQrBounds().isEmpty()&&mobile->done(),"phone QR removed and scoped client revoked");
    auto* help=buttonId("arsonlink.mode.help");require(help&&help->isShowing(),"separate help context");help->onClick();
    mixer.closeRemoteWorkspace();require(!coordinator.toolbar().isVisible()&&!coordinator.workspace().isVisible(),"return to mixer, context clears");
    mixer.setSize(1078,890);
    remoteTab->onClick();require(coordinator.workspace().isVisible(),"same retained Remote workspace reopens");
    mixer.closeRemoteWorkspace();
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
    NativeRemoteMixerDetail detail(art);detail.setSize(448,548);
    detail.selectChannel(1,1);
    RemoteMixerDetail d;d.session=1;d.channel=1;d.revision=1;d.live=true;d.name="MIC";d.role="INPUT";
    d.rackBypassed=false;d.canRackPower=true;d.canAddFx=true;d.canRoutePrimary=true;d.canAddSend=true;
    d.fx.push_back({0,"fx1","Parametric EQ","armix.builtin.eq.test",false,true,true,true});
    d.fx.push_back({1,"fx2","Compressor","armix.builtin.comp.test",false,true,true,true,true});
    d.edges.push_back({8,5,"MAIN","POST_FADER",0.f,true,true,false,false,false,false});
    d.edges.push_back({9,2,"AUX 1","PRE_FADER",-12.f,false,true,true,true,true,true});
    d.targets.push_back({3,"FX Return","FX_RETURN",true,true});d.catalog.push_back({"armix.builtin.reverb.test","Reverb"});
    int edits=0;RemoteMixerDetailCommand last;
    detail.onControl=[&](const RemoteMixerDetailCommand& q){last=q;return std::uint64_t(++edits);};
    detail.observe(d);require(edits==0,"detail readback no feedback");
    auto button=[&](const juce::String& name)->juce::Button*{
        for(int i=0;i<detail.getNumChildComponents();++i)
            if(auto* b=dynamic_cast<juce::Button*>(detail.getChildComponent(i));b&&b->getButtonText()==name)return b;
        return nullptr;
    };
    auto* rack=button("Power");require(rack&&rack->isEnabled(),"actual FX rack power available");
    rack->onClick();require(edits==1&&last.channel==1&&last.kind==RemoteMixerDetailCommand::rackPower&&!last.enabled,"typed FX rack power intent");
    rack->onClick();require(edits==1,"no duplicate pending rack command");
    detail.ack(1,true,2);d.revision=2;d.rackBypassed=true;detail.observe(d);
    png(detail,out.getChildFile("arsonlink-fx-detail.png"));
    auto* routing=button("Routing");require(routing&&routing->isEnabled(),"actual routing tab available");
    routing->onClick();png(detail,out.getChildFile("arsonlink-routing-detail.png"));
    NativeRemoteFxParameters params(art);params.setSize(448,548);params.select(1,1,"fx2");
    RemoteFxParameterView pv;pv.session=1;pv.revision=1;pv.channel=1;pv.instance="fx2";
    pv.catalog="armix.builtin.comp.test";pv.name="Compressor";pv.live=true;
    pv.rows.push_back({"threshold","Threshold",.5f,0,false,true});pv.rows.push_back({"mix","Mix",.8f,0,false,true});
    int paramCommands=0;
    params.onControl=[&](std::uint64_t ch,const juce::String& instance,const juce::String& catalog,const juce::String& id,float n){
        require(ch==1&&instance=="fx2"&&catalog=="armix.builtin.comp.test"&&id=="threshold"&&std::abs(n-.6f)<.01f,"typed param exact target and normalized value");
        return std::uint64_t(++paramCommands);
    };
    params.observe(pv);
    png(params,out.getChildFile("arsonlink-parameters.png"));
    auto sliderIn=[](auto&& self,juce::Component& c)->juce::Slider*{
        if(auto* slider=dynamic_cast<juce::Slider*>(&c);slider&&slider->isVisible())return slider;
        for(int n=0;n<c.getNumChildComponents();++n)if(auto* result=self(self,*c.getChildComponent(n)))return result;
        return nullptr;
    };
    if(auto* slider=sliderIn(sliderIn,params)){
        slider->setValue(.6,juce::sendNotificationSync);require(paramCommands==1,"actual parameter slider request");
        params.ack(1,true,2);pv.revision=2;pv.rows[0].normalized=.6f;params.observe(pv);
    }else require(false,"actual native parameter row available");
    pv.revision=3;pv.live=false;params.observe(pv);
    png(params,out.getChildFile("arsonlink-parameters-ended.png"));
    NativeRemoteDevicePanel device(art);device.setSize(470,356);
    RemoteDeviceView dv;dv.session=1;dv.revision=1;dv.workspace=0;dv.fence=1;dv.live=true;dv.canSelect=true;
    dv.backend="Windows Audio";dv.capture="Mic";dv.playback="Speakers";dv.status="Perangkat aktif";
    dv.backends.push_back({1,"Windows Audio",true,{{2,"Mic"}},{{3,"Speakers"},{4,"USB"}}});
    device.observe(dv);png(device,out.getChildFile("arsonlink-device.png"));
    std::vector<juce::ComboBox*> combos;juce::Button* applyDevice=nullptr;
    for(int n=0;n<device.getNumChildComponents();++n){
        if(auto* b=dynamic_cast<juce::ComboBox*>(device.getChildComponent(n));b&&b->isVisible())combos.push_back(b);
        if(auto* b=dynamic_cast<juce::Button*>(device.getChildComponent(n));b&&b->getButtonText()=="Apply")applyDevice=b;
    }
    int ioCommands=0;device.onApply=[&](auto b,auto in,auto out){require(b==1&&in==2&&out==4,"actual selected device tokens");return std::uint64_t(++ioCommands);};
    require(combos.size()==3&&applyDevice,"actual device selection UI");combos[2]->setSelectedId(2,juce::sendNotificationSync);
    require(applyDevice->isEnabled(),"admitted device Apply");applyDevice->onClick();require(ioCommands==1,"one actual device request");
    device.ack(1,true,2);dv.revision=2;dv.playback="USB";device.observe(dv);
    device.setSize(520,650);
    dv.revision=3;dv.fence=2;dv.hardwareKnown=dv.canFormat=dv.canPins=true;dv.rate=48000;dv.buffer=480;
    dv.rates={48000,96000};dv.buffers={128,480};dv.pinNames[0].add("Mic");dv.pinNames[0].add("Line");
    dv.pinNames[1].add("Left");dv.pinNames[1].add("Right");dv.masks={1,3};
    int formatCommands=0,pinCommands=0;
    device.onApplyAdvanced=[&](armix::remote::NativeRemoteDeviceGateway::Choice q){
        using K=armix::remote::NativeRemoteDeviceGateway::ChoiceKind;
        require(q.backend==1&&q.capture==2&&q.playback==4,"same exact remote endpoint");
        if(q.kind==K::format){require(q.rateToken==2&&q.bufferToken==1,"exact host format tokens");++formatCommands;return std::uint64_t(2);}
        require(q.kind==K::pins&&q.inputMask==3&&q.outputMask==3,"exact enabled hardware mask");++pinCommands;return std::uint64_t(3);
    };
    device.observe(dv);
    juce::ComboBox *rateControl=nullptr,*bufferControl=nullptr;juce::Button *formatApply=nullptr,*pinsApply=nullptr;
    juce::ToggleButton* linePin=nullptr;
    const auto findControls=[&](auto&& self,juce::Component& c)->void{
        if(auto* combo=dynamic_cast<juce::ComboBox*>(&c)){
            if(combo->getTitle()=="Sample rate")rateControl=combo;
            if(combo->getTitle()=="Buffer size")bufferControl=combo;
        }
        if(auto* button=dynamic_cast<juce::Button*>(&c)){
            if(button->getButtonText()=="Apply format")formatApply=button;
            if(button->getButtonText()=="Apply pins")pinsApply=button;
        }
        if(auto* key=dynamic_cast<juce::ToggleButton*>(&c);key&&key->getButtonText()=="2 Line")linePin=key;
        for(auto* child:c.getChildren())self(self,*child);
    };findControls(findControls,device);
    require(rateControl&&bufferControl&&formatApply&&pinsApply&&linePin&&rateControl->isEnabled(),"actual opened-device controls");
    rateControl->setSelectedId(3,juce::sendNotificationSync);bufferControl->setSelectedId(2,juce::sendNotificationSync);
    require(formatApply->isEnabled(),"format button admission");formatApply->onClick();require(formatCommands==1&&!formatApply->isEnabled(),"one typed format request");
    device.ack(2,true,4);dv.revision=4;dv.fence=3;dv.rate=96000;dv.buffer=128;device.observe(dv);
    linePin=nullptr;findControls(findControls,device);require(linePin&&linePin->isEnabled(),"fresh physical pins after format");
    linePin->setToggleState(true,juce::dontSendNotification);linePin->onClick();
    require(pinsApply->isEnabled(),"pin mask button admission");pinsApply->onClick();require(pinCommands==1&&!pinsApply->isEnabled(),"one typed mask request");
    device.ack(3,true,5);dv.revision=5;dv.fence=4;dv.masks={3,3};device.observe(dv);
    png(device,out.getChildFile("arsonlink-device-hardware.png"));

    {
        juce::DocumentWindow ioWindow("Audio I/O movement",juce::Colours::black,juce::DocumentWindow::closeButton);
        ioWindow.setUsingNativeTitleBar(false);ioWindow.setContentNonOwned(&device,false);
        ioWindow.setBounds(120,100,470,390);ioWindow.setVisible(true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
        dragHeader(device,ioWindow);
        require(ioCommands==1,"dragging Audio I/O caption does not issue another device command");
        ioWindow.clearContentComponent();ioWindow.setVisible(false);
    }

    NativeRemoteRosterPanel roster(art);roster.setSize(580,480);
    RemoteRosterView rv;rv.session=1;rv.revision=1;rv.fence=1;rv.live=true;rv.canCreate=true;rv.createRoles={"INPUT","GROUP","AUX","FX_RETURN"};
    rv.rows.push_back({1,"MIC","INPUT",false,0.f,false,true,true,true,true,true});
    rv.rows.push_back({2,"AUX","GROUP",true,0.f,false,true,true,false,false,false});
    roster.observe(rv);png(roster,out.getChildFile("arsonlink-roster.png"));
    juce::TextEditor* channelName=nullptr;juce::Button* rename=nullptr;
    for(int n=0;n<roster.getNumChildComponents();++n){
        if(auto* edit=dynamic_cast<juce::TextEditor*>(roster.getChildComponent(n)))channelName=edit;
        if(auto* button=dynamic_cast<juce::Button*>(roster.getChildComponent(n));button&&button->getButtonText()=="Rename")rename=button;
    }
    int rosterCommands=0;roster.onControl=[&](const RemoteRosterCommand& cmd){
        require(cmd.kind==RemoteRosterCommand::renameChannel&&cmd.channel==1&&cmd.name=="Vocal","typed actual rename target");return std::uint64_t(++rosterCommands);
    };
    require(channelName&&rename,"actual rename UI");channelName->setText("Vocal",false);if(channelName->onTextChange)channelName->onTextChange();require(rename->isEnabled(),"admitted rename");rename->onClick();
    require(rosterCommands==1,"one actual roster request");roster.ack(1,true,2);rv.revision=2;rv.rows[0].name="Vocal";roster.observe(rv);
    mixer.setRemoteHelpWorkspace(nullptr,nullptr);
    parent.clearContentComponent();
    // Isolated, genuine populated local mixer raster AFTER the existing
    // support/password/phone interaction tests: no focus or asynchronous
    // local assistant events can interfere with the credential test lane.
    {
        const auto prefs=out.getChildFile("private-skin-test-layout.json");prefs.deleteFile();
        NativeMixerHostSurface localVisual([](juce::var){},prefs);
        juce::DocumentWindow visualWindow("Local graphite test mixer",juce::Colours::black,0);
        visualWindow.setContentNonOwned(&localVisual,false);visualWindow.centreWithSize(1280,1032);visualWindow.setVisible(true);
        localVisual.setSize(1280,1032);
        localVisual.nativeSurface().snapshot(localVisualSnapshot);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
        require(localVisual.nativeSurface().visibleStrips()>=5&&!localVisual.nativeSurface().artwork().silverSkin(),"actual local graphite mixer strip bank");
        png(localVisual,out.getChildFile("arsonlink-local-graphite-1280.png"));
        visualWindow.setSize(1078,890);localVisual.setSize(1078,890);
        localVisual.nativeSurface().snapshot(localVisualSnapshot);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
        png(localVisual,out.getChildFile("arsonlink-local-graphite-1078.png"));
        localVisual.setMixerSilverSkin(true);
        require(localVisual.nativeSurface().silverSkin(),"actual populated local mixer switches to silver");
        png(localVisual,out.getChildFile("arsonlink-local-silver-1078.png"));
        visualWindow.setSize(1280,1032);localVisual.setSize(1280,1032);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
        png(localVisual,out.getChildFile("arsonlink-local-silver-1280.png"));
        {
            NativeMixerSurface restarted({},prefs);
            require(restarted.silverSkin(),"saved local silver restored to freshly constructed surface");
            const auto fold=restarted.routingBank().foldState();
            restarted.setSilverSkin(false);
            require(restarted.routingBank().foldState().route==fold.route&&restarted.routingBank().foldState().effects==fold.effects,
                "skin selection does not alter folds");
        }
        {
            NativeMixerSurface restarted({},prefs);
            require(!restarted.silverSkin(),"saved local graphite restored on next fresh surface");
        }
        prefs.deleteFile();
        visualWindow.clearContentComponent();visualWindow.setVisible(false);
    }

    std::cout<<"ARSONLINK_NATIVE_SKIN_SWITCH_PERSISTENCE_LIVE_OPPOSITE_PASS\n";
    std::cout<<"ARSONLINK_NATIVE_UI_RASTER_LOCAL_FADER_PASS\n";
}
