// SPDX-License-Identifier: AGPL-3.0-only
// Real JUCE peer, production presentation and control callbacks. Fake accepted
// control endpoint ONLY: not a physical mixer, DSP, audio or WebView benchmark.
#include "../src/SonKuNativeFaceplate.h"
#include <iostream>
#include <stdexcept>
#include <vector>
#include <cmath>
#include <chrono>
#include <fstream>
#include <Windows.h>
#include <psapi.h>

using namespace armix::ui;
static void require(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
static void pump(int ms=300){juce::MessageManager::getInstance()->runDispatchLoopUntil(ms);}
template<class Predicate> static void awaitState(Predicate predicate,const char* failure,int timeoutMs=1000){
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeoutMs);
    while(!predicate()&&std::chrono::steady_clock::now()<deadline)pump(15);
    require(predicate(),failure);
}
template<class T> static T* find(juce::Component& root,const juce::String& name={}){
    if(auto* c=dynamic_cast<T*>(&root);c&&(name.isEmpty()||root.getName()==name))return c;
    for(int i=0;i<root.getNumChildComponents();++i)if(auto* c=find<T>(*root.getChildComponent(i),name))return c;
    return nullptr;
}
static juce::TextButton& button(juce::Component& root,const juce::String& text){
    for(int i=0;i<root.getNumChildComponents();++i)
        if(auto* b=dynamic_cast<juce::TextButton*>(root.getChildComponent(i));b&&b->getButtonText()==text)return *b;
    throw std::runtime_error("Missing button "+text.toStdString());
}
static void click(juce::TextButton& b){require(b.isEnabled(),"disabled click");require(bool(b.onClick),"missing click callback");b.onClick();}
static juce::var settings(){
    auto s=std::make_unique<juce::DynamicObject>();
    s->setProperty("moving",false);s->setProperty("clockwise",true);s->setProperty("startAzimuthDegrees",0.);
    s->setProperty("revolutionSeconds",12.);s->setProperty("stereoSpreadDegrees",127.);s->setProperty("headYawDegrees",0.);
    s->setProperty("outputTrim",1.8);s->setProperty("sourceDistanceMeters",2.7);s->setProperty("spacePreset",3);
    s->setProperty("directElevationDegrees",0.);s->setProperty("hrtfElevationTrimDegrees",0.);
    s->setProperty("roomAmount",1.);s->setProperty("ambience",.77);s->setProperty("renderMode",9);
    s->setProperty("sceneVoicing",1);s->setProperty("spatialMix",1.);s->setProperty("musicCompatibleLowFrequency",false);
    return juce::var(s.release());
}
struct Endpoint {
    SonKuNativeViewState state;
    juce::var proposed;
    int submits=0,reads=0,powerRequests=0;
    bool requestedBypass=false;
    void requestPower(bool bypass){++powerRequests;requestedBypass=bypass;}
    void acceptPower(){state.bypassed=requestedBypass;state.powered=!state.rackOff&&!state.bypassed;}
    Endpoint(){state.settings=settings();state.valid=true;state.powered=true;state.busy=false;state.channel="CH 01";}
    bool submit(const juce::String& id,const juce::var& next,const juce::var& before,bool){
        require(!state.busy,"overlapping request");require(sonkuSettingsEqual(before,state.settings),"stale baseline");
        ++submits;proposed=next;state.inFlight=id;state.busy=true;return true;
    }
    void finish(bool accepted){
        require(state.busy&&state.inFlight.isNotEmpty(),"no outstanding request");
        if(accepted){state.settings=proposed;state.applied=state.inFlight;}
        state.busy=false;state.inFlight.clear();pump();
    }
};
struct ProcessSample {double cpuMs=0;std::uint64_t privateBytes=0,workingSetBytes=0;DWORD handles=0,gdi=0,user=0;};
static ProcessSample processSample(){
    auto h=GetCurrentProcess();FILETIME creation{},exit{},kernel{},user{};
    require(GetProcessTimes(h,&creation,&exit,&kernel,&user)!=0,"GetProcessTimes");
    const auto ticks=[](FILETIME t){return (std::uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
    PROCESS_MEMORY_COUNTERS_EX mem{};mem.cb=sizeof(mem);
    require(K32GetProcessMemoryInfo(h,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),sizeof(mem))!=0,"process memory sample");
    DWORD handles=0;require(GetProcessHandleCount(h,&handles)!=0,"handle count");
    return {double(ticks(kernel)+ticks(user))/10000.,mem.PrivateUsage,mem.WorkingSetSize,handles,GetGuiResources(h,0),GetGuiResources(h,1)};
}
static void measureCadence(std::ofstream& out,Endpoint& ep,const char* name,int ms,int maxReads){
    const auto before=processSample();const auto start=std::chrono::steady_clock::now();const int reads=ep.reads;
    pump(ms);const auto after=processSample();
    const auto wall=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    const int delta=ep.reads-reads;
    out<<name<<","<<wall<<","<<(after.cpuMs-before.cpuMs)*100./wall<<","<<delta<<","<<after.privateBytes<<","<<after.workingSetBytes<<","<<after.handles<<","<<after.gdi<<","<<after.user<<"\n";out.flush();
    std::cout<<"cadence "<<name<<" reads="<<delta<<" cpu% one core="<<(after.cpuMs-before.cpuMs)*100./wall<<"\n";
    require(delta<=maxReads,"readback cadence exceeded");
}
static void snapshot(juce::Component& c,const juce::File& dir,const juce::String& name,float scale=1.f){
    auto img=c.createComponentSnapshot(c.getLocalBounds(),true,scale);
    require(img.isValid(),"snapshot invalid");
    require(std::abs(img.getWidth()-c.getWidth()*scale)<=1&&std::abs(img.getHeight()-c.getHeight()*scale)<=1,"snapshot dimensions");
    const auto path=dir.getChildFile(name+".png");
    path.deleteFile();juce::FileOutputStream out(path);
    require(out.openedOk(),"snapshot output");juce::PNGImageFormat fmt;
    require(fmt.writeImageToStream(img,out),"snapshot write");out.flush();
}
int main(int argc,char** argv){
    try{
        require(argc==3,"usage: executable evidence-dir V12|V2");
        juce::ScopedJuceInitialiser_GUI init;
        const bool v2=juce::String(argv[2])=="V2";
        require(v2==sonkuFlagshipV2Enabled(),"skin selection mismatch");
        auto dir=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(argv[1]));
        require(dir.createDirectory().wasOk(),"evidence dir");
        juce::DocumentWindow owner("SonKu fixture owner",juce::Colours::black,0);
        owner.centreWithSize(760,480);owner.setVisible(true);
        Endpoint ep;
        SonKuNativeWindow window(owner,[&]{++ep.reads;return ep.state;},
            [&](const juce::String& id,const juce::var& next,const juce::var& before,bool hold){return ep.submit(id,next,before,hold);},
            [&](bool bypass){ep.requestPower(bypass);});
        require(window.ready(),"runtime asset decode");require(window.present(),"actual owned window presentation");pump();
        require(verifyOwnedFloatingPresentation(window,owner),"owned native peer");
        auto* face=find<SonKuNativeFaceplate>(window);require(face!=nullptr,"production faceplate");
        require(face->getWidth()==(v2?900:898)&&face->getHeight()==(v2?537:535),"logical geometry");
        require(ep.submits==0,"open mutated DSP settings");
        auto& motion=button(*face,"STATIC");
        auto& direction=button(*face,"CLOCKWISE");
        auto* stage=find<SonKuNativeStage>(*face);require(stage!=nullptr,"stage");
        auto* preset=find<juce::ComboBox>(*face);require(preset!=nullptr,"preset");
        const auto verifyTitleDragZones=[&]{
            // Check the actual production-layout hit predicate through the
            // scaled component coordinates, not a separately copied x map.
            const auto hit=[&](juce::Point<float> local){
                const auto toWindow=window.getLocalPoint(face,local);
                return face->isWindowDragPoint(face->getLocalPoint(&window,toWindow));
            };
            for(const float x:{12.f,510.f,650.f,float(face->getWidth()-4)})
                require(hit({x,20.f}),"free title strip must drag across the faceplate");
            require(hit({800.f,2.f}),"free right title chrome above size keys");
            for(juce::Component* control:{static_cast<juce::Component*>(preset),
                    static_cast<juce::Component*>(&button(*face,"SMALL")),
                    static_cast<juce::Component*>(&button(*face,"LARGE")),
                    static_cast<juce::Component*>(&button(*face,"ON")),
                    static_cast<juce::Component*>(&button(*face,"Close"))})
                require(!hit(control->getBounds().getCentre().toFloat()),"interactive title control must not drag");
            require(!hit({510.f,46.f}),"editor body must not drag");
            require(!hit({-1.f,20.f})&&!hit({float(face->getWidth()+1),20.f}),"outside title must not drag");
        };
        verifyTitleDragZones();
        click(button(*face,"SMALL"));verifyTitleDragZones();
        click(button(*face,"LARGE"));verifyTitleDragZones();
        if(v2){
            int lcdCount=0;
            for(int i=0;i<face->getNumChildComponents();++i){
                const auto* child=face->getChildComponent(i);
                if(child->getComponentID()=="sonku.lcd")++lcdCount;
                if(const auto* slider=dynamic_cast<const juce::Slider*>(child);slider&&slider->getSliderStyle()==juce::Slider::LinearHorizontal){
                    using G=SonKuFlagshipV2Geometry;
                    require(slider->getWidth()==292&&slider->getHeight()==40,"PAN thumb containment");
                    require(slider->getX()==584,"PAN component aligned to Figma");
                    auto& interactive=*const_cast<juce::Slider*>(slider);
                    const float minX=interactive.getPositionOfValue(interactive.getMinimum());
                    const float maxX=interactive.getPositionOfValue(interactive.getMaximum());
                    std::cout<<slider->getName()<<" travel "<<minX<<".."<<maxX<<" width "<<slider->getWidth()<<"\n";
                    require(std::abs(minX-9.f)<.01f&&std::abs(maxX-283.f)<.01f,"PAN exact 274px travel");
                    require(std::abs(slider->getX()+minX-593.f)<.01f&&std::abs(slider->getX()+maxX-867.f)<.01f,"PAN absolute endpoint registration");
                    require(minX-G::thumbRadius>=0&&maxX+G::thumbRadius<=slider->getWidth(),"PAN full thumb at both endpoints");
                    const auto mid=(interactive.getMinimum()+interactive.getMaximum())*.5;
                    require(std::abs(interactive.getPositionOfValue(mid)-146.f)<.02f,"PAN midpoint registration");
                }
            }
            require(lcdCount==10,"V2 native LCD routing");
            // Check actual typeface selection, not just resource presence.
            int interLabels=0;
            for(int i=0;i<face->getNumChildComponents();++i){
                if(const auto* label=dynamic_cast<const juce::Label*>(face->getChildComponent(i))){
                    const auto typeface=label->getFont().getTypefacePtr();
                    require(typeface&&typeface->getName().startsWithIgnoreCase("Inter"),"V2 non-Inter label");
                    ++interLabels;
                }
            }
            require(interLabels>=24,"V2 Inter label coverage");
            std::cout<<"V2 Inter runtime labels "<<interLabels<<"\n";
            int transportCount=0,roomCount=0;
            for(int i=0;i<face->getNumChildComponents();++i){
                const auto* child=face->getChildComponent(i);
                const auto id=child->getComponentID();
                if(id=="sonku.motion"||id=="sonku.direction"){
                    ++transportCount;
                    require(child->getHeight()==48&&child->getY()==74&&child->getBottom()<=123,"transport face + shadow containment");
                }else if(id=="sonku.room"){
                    ++roomCount;
                    require(child->getHeight()==42&&child->getY()==159&&child->getBottom()<212,"room face + shadow containment");
                }
            }
            require(transportCount==2&&roomCount==4,"all six photographic keys sized");
            require(SonKuFlagshipV2Skin::headerFont(11.f).getTypefaceName().startsWithIgnoreCase("Inter"),"embedded Inter header font");
            require(button(*face,"SMALL").getHeight()==30&&button(*face,"LARGE").getHeight()==30,"header face geometry");
            auto& powerKey=button(*face,"ON");
            auto& closeKey=button(*face,"Close");
            require(powerKey.getWidth()==26&&powerKey.getHeight()==26&&closeKey.getWidth()==26&&closeKey.getHeight()==26,"equal vector icon button bounds");
            require(powerKey.getY()==closeKey.getY()&&powerKey.getX()==823&&closeKey.getX()==856,"vector icon header alignment");
            using Skin=SonKuFlagshipV2Skin;using PS=Skin::PowerVisualState;
            require(static_cast<int>(powerKey.getProperties()["sonkuPowerVisualState"])==static_cast<int>(PS::on),"power ON accepted palette");
            const auto sample=[&](juce::Button& key,bool hover,bool down){
                // Force a synchronous software target for pixel readback.
                // Native/Direct2D images may defer commands until Graphics dies.
                juce::Image img(juce::Image::ARGB,26,26,true,juce::SoftwareImageType{});
                {juce::Graphics g(img);Skin::drawHeaderButton(g,key,hover,down);}
                return img;
            };
            for(auto* key:{&powerKey,&closeKey}){
                const auto idle=sample(*key,false,false),hover=sample(*key,true,false),down=sample(*key,true,true);
                const auto difference=[](const juce::Image& a,const juce::Image& b){
                    int n=0;for(int y=2;y<24;++y)for(int x=2;x<24;++x)
                        if(a.getPixelAt(x,y)!=b.getPixelAt(x,y))++n;
                    return n;
                };
                const auto ih=difference(idle,hover),hd=difference(hover,down),id=difference(idle,down);
                std::cout<<key->getComponentID()<<" changed pixels idle/hover/press "<<ih<<"/"<<hd<<"/"<<id<<"\n";
                require(ih>100&&hd>100&&id>100,"distinct rendered idle hover and pressed colors");
            }
            require(Skin::iconPalette(PS::rackOff,false,true,true).ink==juce::Colour(builtInFxBypassAmber),"rack bypass shares the global amber");
            require(Skin::iconPalette(PS::unknown,false,true,true).ink==sonkuColour(0x7d8b90),"unavailable grey");
        }
        snapshot(*face,dir,"large");
        std::ofstream metrics(dir.getChildFile("focused-process.csv").getFullPathName().toStdString());
        require(bool(metrics),"focused process metrics");
        metrics<<"state,wallMs,cpuPctOneCore,readCount,privateBytes,workingSetBytes,handles,gdi,user\n";
        measureCadence(metrics,ep,"static",1200,6);
        window.closeButtonPressed();
        measureCadence(metrics,ep,"closed",750,0);
        require(window.present(),"reopen after cadence test");pump();
        // All nine real JUCE controls use accepted readback and their actual callback.
        const char* names[]={"REVOLUTION","SPEAKER ANGLE","HEAD YAW","OUTPUT GAIN","DISTANCE","ELEVATION","EAR ALIGN","REFLECTIONS","REVERB"};
        const char* keys[]={"revolutionSeconds","stereoSpreadDegrees","headYawDegrees","outputTrim","sourceDistanceMeters","directElevationDegrees","hrtfElevationTrimDegrees","roomAmount","ambience"};
        const double values[]={9.,95.,15.,0.,3.,5.,2.,60.,35.};
        for(int i=0;i<9;++i){
            auto* s=find<juce::Slider>(*face,names[i]);require(s&&s->isEnabled(),"missing enabled slider");
            const auto count=ep.submits;s->setValue(values[i],juce::sendNotificationSync);
            require(ep.submits==count+1,"slider did not submit");
            ep.finish(true);
            const auto expected=i==3?1.:i>=7?values[i]/100.:values[i];
            require(std::abs(sonkuNumber(ep.state.settings,keys[i])-expected)<.011,"slider mapping");
        }
        click(motion);require(!motion.getToggleState(),"optimistic motion toggle");
        ep.finish(true);require(motion.getToggleState(),"accepted motion toggle");
        click(direction);ep.finish(false);require(direction.getToggleState(),"rejected direction rollback");
        auto* speed=find<juce::Slider>(*face,"REVOLUTION");auto* spread=find<juce::Slider>(*face,"SPEAKER ANGLE");
        speed->setValue(8.,juce::sendNotificationSync);spread->setValue(100.,juce::sendNotificationSync);
        spread->setValue(105.,juce::sendNotificationSync);
        ep.finish(true);require(ep.state.busy,"queued different control lost");ep.finish(true);
        require(sonkuNumber(ep.state.settings,"stereoSpreadDegrees")==105.,"latest queued intent lost");
        require(stage->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)),"stage keyboard gesture");
        ep.finish(true);require(!bool(ep.state.settings.getProperty("moving",true)),"stage did not stop orbit");
        // Six presets exercise real ComboBox callbacks; each is one request.
        for(int id=2;id<=7;++id){
            preset->setSelectedId(id,juce::sendNotificationSync);require(ep.state.busy,"preset missing transaction");
            ep.finish(true);require(preset->getSelectedId()==id,"accepted preset mismatch");
        }
        click(button(*face,"SQUARE"));ep.finish(true);require(sonkuNumber(ep.state.settings,"spacePreset")==1.,"room selection");
        require(sonkuNumber(ep.state.settings,"sourceDistanceMeters")<=3.1,"room constraint");
        click(button(*face,"OFF"));ep.finish(true);require(!find<juce::Slider>(*face,"DISTANCE")->isEnabled(),"direct-only distance");
        auto& power=button(*face,"ON");
        require(ep.state.powered&&!ep.state.bypassed&&power.getToggleState(),"power initial accepted ON");
        require(face->bypassVisual()==BuiltInFxBypass::none,"active SonKu must have no bypass overlay");
        click(power);
        require(ep.powerRequests==1&&ep.requestedBypass,"power OFF dispatch must request bypass=true");
        pump(100);
        require(ep.state.powered&&power.getToggleState(),"power changed before engine acceptance");
        require(face->bypassVisual()==BuiltInFxBypass::none,"pending power request must not dim SonKu");
        ep.acceptPower();
        awaitState([&]{return !power.getToggleState();},"power OFF accepted readback");
        require(!ep.state.powered&&ep.state.bypassed,"power OFF endpoint state");
        require(face->bypassVisual()==BuiltInFxBypass::insert&&power.isEnabled(),"accepted bypass shows overlay and power remains reachable");
        snapshot(*face,dir,"bypassed");
        if(v2)require(static_cast<int>(power.getProperties()["sonkuPowerVisualState"])==static_cast<int>(SonKuFlagshipV2Skin::PowerVisualState::off),"power OFF accepted palette");
        click(power);
        require(ep.powerRequests==2&&!ep.requestedBypass,"power ON dispatch must request bypass=false");
        pump(100);
        require(!power.getToggleState(),"optimistic power ON");
        ep.acceptPower();
        awaitState([&]{return power.getToggleState();},"power ON accepted readback");
        require(ep.state.powered&&!ep.state.bypassed,"power restore endpoint state");
        require(face->bypassVisual()==BuiltInFxBypass::none,"accepted enable clears overlay");
        if(v2)require(static_cast<int>(power.getProperties()["sonkuPowerVisualState"])==static_cast<int>(SonKuFlagshipV2Skin::PowerVisualState::on),"power ON restored palette");
        // No engine acceptance: the bounded readback boost must expire without
        // changing the accepted visual state or disabling the next click.
        click(power);require(ep.powerRequests==3&&ep.requestedBypass,"power rejection request");
        pump(900);
        require(power.getToggleState()&&ep.state.powered&&power.isEnabled(),"rejected power must remain accepted ON");
        measureCadence(metrics,ep,"power-rejected-static",1200,6);
        click(power);require(ep.powerRequests==4&&ep.requestedBypass,"power retry after rejection");
        ep.acceptPower();awaitState([&]{return !power.getToggleState();},"power retry accepted");
        click(power);require(ep.powerRequests==5&&!ep.requestedBypass,"power restore after retry");
        ep.acceptPower();awaitState([&]{return power.getToggleState();},"power final restore accepted");
        ep.state.rackOff=true;ep.state.powered=false;
        awaitState([&]{return face->bypassVisual()!=BuiltInFxBypass::none&&!power.isEnabled();},"accepted rack or global bypass dims SonKu without pretending the insert is off");
        require(!ep.state.bypassed&&ep.powerRequests==5,"shared bypass overlay sends no audio command");
        ep.state.rackOff=false;ep.state.powered=true;
        awaitState([&]{return face->bypassVisual()==BuiltInFxBypass::none&&power.isEnabled();},"rack restore clears overlay without reopening");
        click(button(*face,"SMALL"));pump(50);snapshot(*window.getContentComponent(),dir,"compact");
        require(window.getContentComponent()->getWidth()<=int(face->getWidth()*.8f),"compact bounds");
        click(button(*face,"LARGE"));pump(50);
        // Raster samples at different logical scales; not physical monitor DPI evidence.
        snapshot(*face,dir,"raster-150",1.5f);snapshot(*face,dir,"raster-200",2.f);
        auto* obj=ep.state.settings.getDynamicObject();obj->setProperty("renderMode",0);
        obj->removeProperty("directElevationDegrees");obj->removeProperty("hrtfElevationTrimDegrees");
        // Reopen forces a fresh projection without relying on aliased external var.
        window.closeButtonPressed();const auto before=ep.submits;require(window.present(),"legacy reopen");pump();
        require(ep.submits==before&&sonkuNumber(ep.state.settings,"renderMode")==0,"implicit legacy upgrade");
        require(!find<juce::Slider>(*face,"HEAD YAW")->isEnabled(),"legacy capability");
        if(v2)require(!find<juce::Slider>(*face,"ELEVATION")->isVisible()&&!find<juce::Slider>(*face,"EAR ALIGN")->isVisible(),"legacy reflow");
        snapshot(*face,dir,"legacy");
        preset->setSelectedId(8,juce::sendNotificationSync);ep.finish(true);
        require(sonkuNumber(ep.state.settings,"renderMode")==9,"explicit upgrade");
        ep.state.valid=false;pump();require(!motion.isEnabled()&&!power.isEnabled(),"stale identity not disabled");
        ep.state.valid=true;pump();
        // Isolate retained-window lifecycle from the earlier control edits, DPI
        // raster captures and font/cache warm-up. Keep endpoint state fixed.
        require(ep.state.valid&&!ep.state.busy,"lifecycle endpoint not settled");
        const auto cyclesBefore=ep.submits;
        const auto powersBefore=ep.powerRequests;
        const auto peerHandle=[&]()->void*{
            if(const auto* peer=window.getPeer())return peer->getNativeHandle();
            return nullptr;
        };
        auto* previousPeer=peerHandle();require(previousPeer!=nullptr,"initial lifecycle peer");
        int peerChanges=0;
        auto reopen=[&]{
            window.closeButtonPressed();require(!window.isVisible(),"close failed");
            pump(20);
            require(window.present(),"reopen failed");
            require(verifyOwnedFloatingPresentation(window,owner),"reopen owner");
            auto* nextPeer=peerHandle();require(nextPeer!=nullptr,"reopen peer");
            if(nextPeer!=previousPeer)++peerChanges;
            previousPeer=nextPeer;
            pump(20);
        };
        for(int i=0;i<20;++i)reopen();
        window.closeButtonPressed();pump(1000);
        std::ofstream lifecycle(dir.getChildFile("lifecycle-isolated.csv").getFullPathName().toStdString());
        require(bool(lifecycle),"isolated lifecycle metrics");
        lifecycle<<"cycles,phase,privateBytes,workingSetBytes,handles,gdi,user,peerChanges,closedReads\n";
        auto sampleClosed=[&](int cycles,const char* phase,int settleMs){
            const int reads=ep.reads;pump(settleMs);
            const auto s=processSample();
            const int closedReads=ep.reads-reads;
            lifecycle<<cycles<<","<<phase<<","<<s.privateBytes<<","<<s.workingSetBytes<<","<<s.handles<<","<<s.gdi<<","<<s.user<<","<<peerChanges<<","<<closedReads<<"\n";lifecycle.flush();
            std::cout<<"lifecycle "<<cycles<<" "<<phase<<" private="<<s.privateBytes<<" handles="<<s.handles<<" GDI="<<s.gdi<<" USER="<<s.user<<" peerChanges="<<peerChanges<<" closedReads="<<closedReads<<"\n";
            require(closedReads==0,"isolated closed timer active");
            return s;
        };
        const auto baseline=sampleClosed(0,"settled",1000);
        auto last=baseline;int handleGrowthBatches=0,privateGrowthBatches=0;
        peerChanges=0;
        for(int batch=1;batch<=4;++batch){
            require(window.present(),"batch reopen");pump(20);
            for(int i=0;i<25;++i)reopen();
            window.closeButtonPressed();
            sampleClosed(batch*25,"early",50);
            const auto settled=sampleClosed(batch*25,"settled",1000);
            if(settled.handles>last.handles)++handleGrowthBatches;
            if(settled.privateBytes>last.privateBytes)++privateGrowthBatches;
            last=settled;
        }
        const auto final=sampleClosed(100,"final-settled",2000);
        const auto delta=[](auto a,auto b){return static_cast<long long>(a)-static_cast<long long>(b);};
        // Diagnostic, not an arbitrary memory threshold masquerading as leak proof.
        std::cout<<"LIFECYCLE_RESOURCE_TREND privateDelta="<<delta(final.privateBytes,baseline.privateBytes)
                 <<" handleDelta="<<delta(final.handles,baseline.handles)
                 <<" gdiDelta="<<delta(final.gdi,baseline.gdi)<<" userDelta="<<delta(final.user,baseline.user)
                 <<" handleGrowthBatches="<<handleGrowthBatches<<" privateGrowthBatches="<<privateGrowthBatches
                 <<" peerChanges="<<peerChanges<<"\n";
        require(ep.submits==cyclesBefore&&ep.powerRequests==powersBefore,"lifecycle mutated settings");
        require(window.present(),"final evidence reopen");pump(50);
        snapshot(*face,dir,"after-100-reopens");window.closeButtonPressed();
        measureCadence(metrics,ep,"closed-after-100-reopens",750,0);
        std::cout<<"PASS: actual JUCE peer and raster, nine slider callbacks, six presets, room, ACK/reject/coalescing, keyboard stage, power, sizes, legacy, stale target, 100 reopens; synthetic endpoint, no PCM or desktop DPI claim\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}
}
