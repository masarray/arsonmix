// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <charconv>
#include <cmath>
#include <functional>
#include "NativePanelLook.h"
#include "../ArSonFloatingCloseButton.h"
#include "NativeNamedPresetPanel.h"
#include "NativeAudioPinDraft.h"
#include "NativeAudioInputMatrix.h"

namespace armix::native_mixer {
inline juce::StringArray deviceNames(const juce::var& v){
    juce::StringArray names;
    if(auto* list=v.getArray())for(const auto& x:*list)
        if(x.isString()&&x.toString().isNotEmpty())names.addIfNotAlreadyThere(x.toString());
    return names;
}
// Presentation only: never a second device manager or output authority.
inline juce::var nativeDeviceRequest(const juce::var& inventory,const juce::String& backend,
        const juce::String& capture,const juce::String& playback,double rate,int buffer,
        const juce::String& requestId){
    const auto active=inventory.getProperty("active",{}),gen=active.getProperty("deviceGeneration",{});
    if(inventory.getProperty("driverReadbackStale",{})!=juce::var(false)||
       active.getProperty("driverReadbackStale",{})!=juce::var(false)||
       !(gen.isInt()||gen.isInt64()||gen.isDouble())||!std::isfinite(double(gen))||
       double(gen)<0||std::floor(double(gen))!=double(gen)||requestId.isEmpty()||requestId.length()>64)return {};
    const auto types=inventory.getProperty("types",{});juce::var type;
    if(auto* list=types.getArray())for(const auto& row:*list)
        if(row.getProperty("name",{}).toString()==backend){type=row;break;}
    const bool separate=type.getProperty("separate",{})==juce::var(true);
    if(!type.isObject()||backend.isEmpty()||playback.isEmpty()||
       !deviceNames(type.getProperty("outputs",{})).contains(playback)||
       (!(separate&&capture.isEmpty())&&!deviceNames(type.getProperty("inputs",{})).contains(capture))||
       (!separate&&capture!=playback))return {};
    const bool same=active.getProperty("open",{})==juce::var(true)&&
        active.getProperty("backend",{}).toString()==backend&&
        active.getProperty("captureDevice",{}).toString()==capture&&active.getProperty("playbackDevice",{}).toString()==playback;
    const auto inputs=same?active.getProperty("enabledInputs",{}):juce::var(juce::Array<juce::var>{});
    const auto outputs=same?active.getProperty("enabledOutputs",{}):juce::var(juce::Array<juce::var>{});
    if(!inputs.isArray()||!outputs.isArray()||(same&&outputs.getArray()->size()<2))return {};
    auto config=std::make_unique<juce::DynamicObject>();
    config->setProperty("backend",backend);config->setProperty("captureDevice",capture);config->setProperty("playbackDevice",playback);
    config->setProperty("sampleRate",same?rate:0.);config->setProperty("bufferSize",same?buffer:0);
    config->setProperty("enabledInputs",inputs);config->setProperty("enabledOutputs",outputs);
    auto request=std::make_unique<juce::DynamicObject>();
    request->setProperty("action","audioDeviceApply");request->setProperty("requestId",requestId);
    request->setProperty("expectedDeviceGeneration",gen);request->setProperty("config",juce::var(config.release()));
    return juce::var(request.release());
}
// Device inventory can become stale independently of the accepted route.
// Beta.2 desktop geometry from Figma 271:8958 / 271:9279.
// This view never creates a device or admits PCM.
class NativeAudioIoPanel final:public juce::Component{
public:
    NativeAudioIoPanel():body(*this){
        setOpaque(true);setLookAndFeel(&look);
        addChildComponent(named);
        addAndMakeVisible(controls);
        controls.setViewedComponent(&body,false);
        controls.setScrollBarsShown(true,false);
        controls.setScrollBarThickness(9);
        for(auto* tab:{&deviceTab,&pinsTab,&inputsTab,&performanceTab,&presetTab}){
            tab->setWantsKeyboardFocus(true);addAndMakeVisible(*tab);
        }
        deviceTab.onClick=[this]{setPage(Page::device);};
        pinsTab.onClick=[this]{setPage(Page::pins);};
        inputsTab.onClick=[this]{if(inputsMatrix)setPage(Page::inputs);};
        inputsTab.setVisible(false);
        performanceTab.onClick=[this]{setPage(Page::performance);};
        presetTab.onClick=[this]{if(!busy())setPage(Page::presets);};
        named.dispatch=[this](juce::var q){if(onApply)onApply(std::move(q));};
        named.onBusyChanged=[this]{sync();};
        for(auto* c:{&backend,&capture,&playback,&rate,&buffer}){
            body.addAndMakeVisible(*c);
            c->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff09202c));
            c->setColour(juce::ComboBox::textColourId,juce::Colour(0xffedf9ff));
            c->setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff476778));
        }
        for(auto* b:{&report,&openPerformance}){panelRibbonGlass(*b);body.addAndMakeVisible(*b);}
        for(auto* b:{&refresh,&apply}){panelRibbonGlass(*b);addAndMakeVisible(*b);}
        for(size_t side=0;side<2;++side){
            panelRibbonGlass(selectAll[side]);body.addChildComponent(selectAll[side]);
            selectAll[side].onClick=[this,side]{
                if(!pinDraft||!inventory.isObject()||busy())return;
                for(int i=0;i<pinDraft->names[side].size();++i)pinDraft->staged[side].set(static_cast<size_t>(i));
                syncPinControls();
            };
        }
        deviceTab.selected=true;openPerformance.setVisible(false);panelPrimary(apply);
        addAndMakeVisible(close);
        report.onClick=[this]{if(onReport)onReport();};
        openPerformance.onClick=[this]{if(onPerformance)onPerformance();};
        close.setComponentID("audio.io.close");
        apply.setComponentID("audio.io.apply");
        openPerformance.setComponentID("audio.io.performance.open");
        backend.onChange=[this]{endpoints(false);};
        capture.onChange=[this]{if(!separate)select(playback,capture.getText());formats();};
        playback.onChange=[this]{if(!separate)select(capture,playback.getText());formats();};
        refresh.onClick=[this]{if(!busy()&&onInventory)onInventory();};
        close.onClick=[this]{setVisible(false);};
        apply.onClick=[this]{
            if(busy()||!onApply)return;
            const auto id="native-io-"+juce::Uuid().toDashedString();
            const bool applyingPins=page==Page::pins;
            const auto request=applyingPins?(pinDraft&&inventory.isObject()?pinDraft->request(id):juce::var{}):
                nativeDeviceRequest(inventory,backend.getText(),captureName(),playback.getText(),
                                    rate.getText().getDoubleValue(),buffer.getText().getIntValue(),id);
            if(applyingPins&&request.isObject()){
                requestedPins=pinDraft;pinAckGeneration.reset();
                const auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
                juce::Timer::callAfterDelay(15000,[safe,id]{
                    if(safe&&safe->pending==id&&safe->requestedPins)
                        safe->finishPins(false,"Pin verification timed out. Refresh Audio I/O; no change is confirmed.");
                });
            }
            if(!request.isObject()){message="Refresh inventory and review the current device settings.";body.repaint();return;}
            pending=id;message=applyingPins?"Applying selected hardware pins...":"Applying device configuration. You can keep using the mixer.";sync();body.repaint();repaint();onApply(request);
        };
    }
    ~NativeAudioIoPanel()override{setLookAndFeel(nullptr);}
    void setArtwork(const HardwareArtwork* a){artwork=a;named.setArtwork(a);repaint();}
    void bindInputs(NativeMixerBank& bank){
        if(inputsMatrix)return;
        inputsMatrix=std::make_unique<NativeAudioInputMatrix>(bank);
        addChildComponent(*inputsMatrix);inputsTab.setVisible(true);resized();
    }
    std::function<void()> onInventory,onReport,onPerformance;
    std::function<void(juce::var)> onApply;
    bool busy()const{return pending.isNotEmpty()||named.busy();}
    bool namedReceipt(const char* event,const juce::var& v){return named.receive(event,v);}
    void open(){setVisible(true);toFront(false);if(page==Page::inputs&&inputsMatrix)inputsMatrix->refresh();if(!busy()){if(page==Page::presets)named.read();else if((page==Page::device||page==Page::pins)&&onInventory)onInventory();}}
    void rejectInventory(const juce::String& reason){if(!busy()){inventory=juce::var{};pinDraft.reset();rebuildPins();named.acceptInventory(inventory);message=reason;sync();body.repaint();repaint();}}
    void acceptInventory(const juce::var& value){
        if(busy())return;
        named.acceptInventory(value);inventory=value;rejected=false;
        pinDraft=AudioPinDraft::read(value);rebuildPins();const auto active=value.getProperty("active",{}),types=value.getProperty("types",{});
        if(value.getProperty("driverReadbackStale",{})==juce::var(false))updateAcceptedDevice(active);
        juce::StringArray names;
        if(auto* rows=types.getArray())for(const auto& row:*rows)names.addIfNotAlreadyThere(row.getProperty("name",{}).toString());
        fill(backend,names,active.getProperty("backend",{}).toString());endpoints(true);
        message=value.getProperty("driverReadbackStale",true)==juce::var(true)?
            "Driver readback unavailable. Apply disabled.":"Select a device, then Apply. Existing verified pins are preserved.";
        sync();body.repaint();repaint();
    }
    bool acceptAck(const juce::var& ack){
        if(pending.isEmpty()||ack.getProperty("requestId",{}).toString()!=pending)return false;
        if(requestedPins){
            if(pinAckGeneration)return false; // first ACK wins
            const auto a=ack.getProperty("active",{}),state=ack.getProperty("state",{});
            const auto generation=AudioPinDraft::integer(a.getProperty("deviceGeneration",{}));
            const auto original=AudioPinDraft::integer(requestedPins->opened.getProperty("deviceGeneration",{}));
            if(ack.getProperty("ok",{})!=juce::var(true)||
               (state!=juce::var("ACCEPTED_LIVE")&&state!=juce::var("ACCEPTED_MUTED"))||
               a.getProperty("driverReadbackStale",{})!=juce::var(false)||
               a.getProperty("open",{})!=juce::var(true)||a.getProperty("authorized",{})!=juce::var(true)||
               !generation||!original||*generation<*original||!requestedPins->matches(a,false)){
                const auto error=ack.getProperty("error",{}).toString();
                finishPins(false,error.isNotEmpty()?error:"Installed pins not confirmed. Refresh Audio I/O and verify routes.");
                return true;
            }
            pinAckGeneration=generation;
            message="Verifying installed pins...";body.repaint();return true;
        }
        pending.clear();
        const auto active=ack.getProperty("active",{});const auto error=ack.getProperty("error",{}).toString();
        message=ack.getProperty("state",{}).toString()+(error.isNotEmpty()?" - "+error:juce::String{});
        updateAcceptedDevice(active);
        rejected=ack.getProperty("ok",{})!=juce::var(true);
        inventory=juce::var{};pinDraft.reset();rebuildPins();sync();body.repaint();repaint();return true;
    }
    void observeDeviceSnapshot(const juce::var& state){
        if(inputsMatrix&&page==Page::inputs&&isVisible()){inputsMatrix->setSuspended(busy());inputsMatrix->refresh();}
        const auto device=state.getProperty("device",{});
        const auto epoch=device.getProperty("epoch",{}).toString();
        if(state.getProperty("schemaVersion",{})!=juce::var(6)||
           state.getProperty("driverReadbackStale",false)!=juce::var(false)||
           epoch.isEmpty()||epoch.length()>19||!epoch.containsOnly("0123456789"))return;
        if(!requestedPins||!pinAckGeneration||!device.getProperty("epoch",{}).isString())return;
        const auto text=epoch.toStdString();juce::int64 number{};
        const auto parsed=std::from_chars(text.data(),text.data()+text.size(),number);
        if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+text.size()||
           number<*pinAckGeneration||!requestedPins->matches(device,true))return;
        finishPins(true,"Hardware pins verified. Mixer routing and output state remain explicit.");
    }
    void resized()override{
        const int w=getWidth(),h=getHeight();
        close.setBounds(w-43,14,24,24);
        deviceTab.setBounds(15,52,110,35);
        pinsTab.setBounds(127,52,117,35);
        inputsTab.setBounds(246,52,66,35);
        const int px=w>=632?393:inputsMatrix?314:246;
        performanceTab.setBounds(px,52,std::max(0,std::min(109,w-131-px)),35);
        presetTab.setBounds(w-129,52,114,35);
        const int footer=hasApplyFooter()?56:0;
        auto inner=juce::Rectangle<int>(1,88,std::max(0,w-2),std::max(0,h-89-footer));
        controls.setBounds(inner);
        named.setBounds(inner.reduced(12,6));
        if(inputsMatrix)inputsMatrix->setBounds(inner.reduced(20,12));
        const int contentHeight=page==Page::device?470:page==Page::pins?pinBodyHeight():94;
        const int gutter=controls.getScrollBarThickness();
        body.setSize(std::max(0,inner.getWidth()-gutter),contentHeight);
        layoutBody(body.getWidth()); // same-size inventory can replace every pin child
        apply.setBounds(w-133,h-43,112,30);
        refresh.setBounds(21,h-43,96,30);
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff303336));
        if(artwork)artwork->drawUtilityMetal(g,getLocalBounds());
        const int w=getWidth(),h=getHeight();
        g.setColour(juce::Colour(0x35202427));g.fillRect(1,1,w-2,86);
        g.setColour(juce::Colour(0xff45494c));
        g.drawHorizontalLine(51,1.f,float(w-1));g.drawHorizontalLine(87,1.f,float(w-1));
        if(hasApplyFooter()){
            g.setColour(juce::Colour(0x35202427));g.fillRect(1,h-56,w-2,55);
            g.setColour(juce::Colour(0xff45494c));g.drawHorizontalLine(h-56,1.f,float(w-1));
        }
        g.setColour(juce::Colour(0xffe3eff4));g.setFont(juce::FontOptions(14.f));
        g.drawText("Audio I/O Setup",19,12,w-86,28,juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff50575c));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f),8.f,1.f);
    }
    const juce::String& verifiedDeviceLabel()const noexcept{return acceptedDevice;}
    bool keyPressed(const juce::KeyPress& key)override{
        if(key==juce::KeyPress::escapeKey){setVisible(false);return true;}
        return juce::Component::keyPressed(key);
    }
private:
    enum class Page{device,pins,inputs,performance,presets};
    class Tab final:public juce::Button{
    public:
        explicit Tab(const juce::String& name):juce::Button(name){setTitle(name);}
        bool selected=false;
        void paintButton(juce::Graphics& g,bool hovered,bool pressed)override{
            const auto ink=selected?0xfff2fcff:0xffa6c1cc;
            if(selected||hovered||pressed){
                g.setColour(juce::Colour(selected?0xff335b73:0xff303a41));g.fillAll();
            }
            if(selected){g.setColour(juce::Colour(0xff79c3e6));g.fillRect(0,getHeight()-2,getWidth(),2);}
            if(hasKeyboardFocus(false)){g.setColour(juce::Colour(0xff9de4fa));g.drawRect(getLocalBounds().reduced(2),1);}
            g.setColour(juce::Colour(ink));g.setFont(juce::FontOptions(12.f));
            g.drawText(getButtonText(),getLocalBounds(),juce::Justification::centred);
        }
    };
    class Body final:public juce::Component{
    public:
        explicit Body(NativeAudioIoPanel& panel):owner(panel){}
        void resized()override{owner.layoutBody(getWidth());}
        void paint(juce::Graphics& g)override{owner.paintBody(g,getWidth());}
    private:NativeAudioIoPanel& owner;
    };
    class AudioIoLook final:public NativePanelLook{
    public:
        void drawComboBox(juce::Graphics& g,int w,int h,bool,int,int,int,int,juce::ComboBox& b)override{
            const auto a=juce::Rectangle<float>(0.f,0.f,float(w),float(h)).reduced(.5f);
            g.setColour(juce::Colour(b.isEnabled()?0xff09202c:0xff1a282e));g.fillRoundedRectangle(a,4.f);
            g.setColour(juce::Colour(b.hasKeyboardFocus(true)?0xff9de4fa:0xff476778));g.drawRoundedRectangle(a,4.f,1.f);
            chevron(g,{float(w)-9,float(h)/2.f},juce::Colour(b.isEnabled()?0xffedf9ff:0xff78919a));
        }
        juce::Font getComboBoxFont(juce::ComboBox&)override{return juce::Font(juce::FontOptions(12.f));}
        void positionComboBoxText(juce::ComboBox& b,juce::Label& l)override{
            l.setBounds(11,1,std::max(0,b.getWidth()-31),std::max(0,b.getHeight()-2));
            l.setFont(getComboBoxFont(b));l.setJustificationType(juce::Justification::centredLeft);
        }
    };
    AudioIoLook look;
    const HardwareArtwork* artwork=nullptr;
    NativeNamedPresetPanel named;
    Tab deviceTab{"Audio Device"},pinsTab{"Hardware Pins"},inputsTab{"Inputs"},performanceTab{"Performance"},presetTab{"Named Presets"};
    Page page=Page::device;
    std::unique_ptr<NativeAudioInputMatrix> inputsMatrix;
    Body body;
    juce::Viewport controls;
    std::optional<AudioPinDraft> pinDraft,requestedPins;
    std::optional<juce::int64> pinAckGeneration;
    std::array<std::vector<std::unique_ptr<juce::ToggleButton>>,2> pinControls;
    std::array<juce::TextButton,2> selectAll;
    bool hasApplyFooter()const{return page==Page::device||page==Page::pins;}
    int pinBodyHeight()const{
        return 132+24*static_cast<int>(std::max(pinControls[0].size(),pinControls[1].size()));
    }
    void rebuildPins(){
        for(auto& side:pinControls)side.clear();
        if(pinDraft)for(size_t side=0;side<2;++side)
            for(int i=0;i<pinDraft->names[side].size();++i){
                auto label=juce::String(side?"OUT ":"IN ")+juce::String(i+1);
                const auto& name=pinDraft->names[side][i];
                if(name.isNotEmpty())label+=" / "+name;
                auto pin=std::make_unique<juce::ToggleButton>(label);
                pin->setComponentID(juce::String(side?"audio.pin.out.":"audio.pin.in.")+juce::String(i));
                auto* raw=pin.get();
                pin->onClick=[this,side,i,raw]{
                    if(!pinDraft||!inventory.isObject()||busy())return;
                    pinDraft->staged[side].set(static_cast<size_t>(i),raw->getToggleState());
                    syncPinControls();
                };
                body.addChildComponent(*pin);pinControls[side].push_back(std::move(pin));
            }
        syncPinControls();
        if(page==Page::pins)resized();
    }
    void syncPinControls(){
        for(size_t side=0;side<2;++side){
            selectAll[side].setVisible(page==Page::pins&&pinDraft.has_value()&&!pinControls[side].empty());
            const auto count=static_cast<int>(pinControls[side].size());
            selectAll[side].setButtonText("Select all "+juce::String(count));
            selectAll[side].setEnabled(pinDraft&&inventory.isObject()&&!busy()&&pinDraft->staged[side].count()!=static_cast<size_t>(count));
            for(size_t i=0;i<pinControls[side].size();++i){
                auto& pin=*pinControls[side][i];
                pin.setVisible(page==Page::pins);
                pin.setEnabled(pinDraft.has_value()&&inventory.isObject()&&!busy());
                if(pinDraft)pin.setToggleState(pinDraft->staged[side].test(i),juce::dontSendNotification);
                pin.setColour(juce::ToggleButton::textColourId,juce::Colour(0xffa4c4d0));
            }
        }
        if(page==Page::pins)apply.setEnabled(pinDraft&&inventory.isObject()&&pinDraft->canApply()&&!busy());
        body.repaint();
    }
    void finishPins(bool verified,const juce::String& text){
        pending.clear();pinAckGeneration.reset();
        // Require fresh inventory before allowing another Apply. An ACK
        // or a graph snapshot does not replace the driver capability list.
        if(verified&&requestedPins){pinDraft=requestedPins;pinDraft->installed=pinDraft->staged;}
        else if(pinDraft)pinDraft->staged=pinDraft->installed;
        requestedPins.reset();inventory=juce::var{};syncPinControls();
        message=text;rejected=!verified;sync();body.repaint();repaint();
    }
    static constexpr int rows[]={18,61,104,323,366};
    void setPage(Page next){
        if(page==next)return;
        page=next;
        deviceTab.selected=page==Page::device;pinsTab.selected=page==Page::pins;inputsTab.selected=page==Page::inputs;performanceTab.selected=page==Page::performance;presetTab.selected=page==Page::presets;
        named.setVisible(page==Page::presets);controls.setVisible(page!=Page::presets&&page!=Page::inputs);
        if(inputsMatrix){inputsMatrix->setVisible(page==Page::inputs);if(page==Page::inputs){inputsMatrix->setSuspended(busy());inputsMatrix->refresh();}}
        for(auto* c:{&backend,&capture,&playback,&rate,&buffer})c->setVisible(page==Page::device);
        apply.setVisible(hasApplyFooter());refresh.setVisible(hasApplyFooter());report.setVisible(page==Page::device);
        apply.setButtonText(page==Page::pins?"Apply pins":"Apply device");sync();
        openPerformance.setVisible(page==Page::performance);controls.setViewPosition(0,0);
        resized();body.repaint();deviceTab.repaint();pinsTab.repaint();inputsTab.repaint();performanceTab.repaint();presetTab.repaint();repaint();
        if(page==Page::presets)named.read();
        else if((page==Page::device||page==Page::pins)&&!busy()&&onInventory)onInventory();
    }
    void layoutBody(int w){
        const int x=w<485?140:187;int i=0;
        for(auto* c:{&backend,&capture,&playback,&rate,&buffer})
            c->setBounds(x,rows[i++],std::max(0,w-x-20),33);
        report.setBounds(w-178,226,138,30);
        openPerformance.setBounds(w-216,42,176,30);
        const int half=w/2;
        for(size_t side=0;side<2;++side){
            const int x=20+static_cast<int>(side)*(half-12);
            selectAll[side].setBounds(x+83,57,90,30);
            for(size_t j=0;j<pinControls[side].size();++j)
                pinControls[side][j]->setBounds(x,88+24*static_cast<int>(j),std::max(0,half-32),21);
        }
    }
    void paintBody(juce::Graphics& g,int w){
        g.setFont(juce::FontOptions(12.f));
        g.setColour(juce::Colour(0xffa4c4d0));
        if(page==Page::performance){
            g.drawFittedText("Open the independent monitor to inspect live FX and callback performance.",20,8,w-40,25,juce::Justification::centredLeft,2);
            return;
        }
        if(page==Page::pins){
            g.drawText("DRIVER CHANNELS / available and enabled",20,10,w-40,22,juce::Justification::centredLeft);
            if(pinDraft){
                const auto& d=*pinDraft;
                const auto c=juce::String("IN ")+juce::String(int(d.installed[0].count()))+"/"+juce::String(d.names[0].size())+
                    " enabled / OUT "+juce::String(int(d.installed[1].count()))+"/"+juce::String(d.names[1].size())+" enabled";
                g.drawText(c,20,33,w-40,20,juce::Justification::centredLeft);
                g.drawText("Capture pins",20,57,80,30,juce::Justification::centredLeft);
                g.drawText("Playback pins",w/2+8,57,80,30,juce::Justification::centredLeft);
            }
            const auto note=pending.isNotEmpty()||rejected||!inventory.isObject()||!pinDraft?message:
                juce::String("Select pins, then Apply. Additional pins are not automatically patched to mixer channels or outputs.");
            g.drawFittedText(note,20,pinDraft?pinBodyHeight()-36:37,w-40,34,juce::Justification::centredLeft,2);
            return;
        }
        if(page!=Page::device)return;
        g.setColour(juce::Colour(0xffd0e0e6));
        int i=0;
        for(const auto* label:{"Audio driver","Recording / input","Playback / monitor","Sample rate","Buffer size"})
            g.drawText(label,20,rows[i++],120,33,juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xffa4c4d0));
        g.drawFittedText(acceptedDevice,20,147,w-40,23,juce::Justification::centredLeft,1);
        g.drawFittedText("Device readback only; actual audio is not certified.",20,180,w-40,23,juce::Justification::centredLeft,1);
        g.setColour(juce::Colour(0xff344a52));g.drawHorizontalLine(278,20.f,float(w-20));
        g.setColour(juce::Colour(0xffa4c4d0));
        g.drawText(juce::String::fromUTF8("MAIN round-trip (estimated) — · Device — · FX/PDC —"),20,279,w-40,34,juce::Justification::centredLeft);
        g.setColour(juce::Colour(pending.isNotEmpty()||rejected?0xffe0bc84:0xffa4c4d0));
        g.drawFittedText(message,20,427,w-40,38,juce::Justification::centredLeft,2);
    }
    juce::ComboBox backend,capture,playback,rate,buffer;
    juce::TextButton refresh{"Refresh"},apply{"Apply device"},report{"Copy Audio Report"},openPerformance{"Open Performance Monitor"};
    armix::ui::FloatingCloseButton close{"Close Audio I/O"};
    juce::var inventory;
    juce::String pending,message,acceptedDevice{"Device not yet verified"};
    bool separate=false,rejected=false;
    void updateAcceptedDevice(const juce::var& active){
        if(!active.isObject()||active.getProperty("driverReadbackStale",{})!=juce::var(false))return;
        const auto open=active.getProperty("open",{});
        if(!open.isBool())return;
        if(open==juce::var(false)){acceptedDevice="No open device (verified)";return;}
        const auto backendName=active.getProperty("backend",{}).toString();
        const auto playbackName=active.getProperty("playbackDevice",{}).toString();
        if(backendName.isNotEmpty()&&playbackName.isNotEmpty())
            acceptedDevice="Last verified: "+backendName+" / "+playbackName;
    }
    static void select(juce::ComboBox& box,const juce::String& name){
        for(int i=0;i<box.getNumItems();++i)if(box.getItemText(i)==name){box.setSelectedItemIndex(i,juce::dontSendNotification);return;}
        box.setSelectedItemIndex(box.getNumItems()?0:-1,juce::dontSendNotification);
    }
    static void fill(juce::ComboBox& box,const juce::StringArray& names,const juce::String& chosen){
        box.clear(juce::dontSendNotification);int id=1;
        for(const auto& name:names)box.addItem(name,id++);
        select(box,chosen);
    }
    juce::String captureName()const{return separate&&capture.getSelectedId()==1?juce::String{}:capture.getText();}
    void endpoints(bool useInstalled){
        const auto active=inventory.getProperty("active",{}),types=inventory.getProperty("types",{});
        juce::var type;
        if(auto* rows=types.getArray())for(const auto& row:*rows)
            if(row.getProperty("name",{}).toString()==backend.getText()){type=row;break;}
        separate=type.getProperty("separate",{})==juce::var(true);
        auto ins=deviceNames(type.getProperty("inputs",{})),outs=deviceNames(type.getProperty("outputs",{}));
        if(!separate){for(int i=ins.size();--i>=0;)if(!outs.contains(ins[i]))ins.remove(i);outs=ins;}
        if(separate)ins.insert(0,"None (output only)");
        const auto previous=active.getProperty("captureDevice",{}).toString();
        fill(capture,ins,useInstalled?(separate&&previous.isEmpty()?"None (output only)":previous):juce::String{});
        fill(playback,outs,useInstalled?active.getProperty("playbackDevice",{}).toString():juce::String{});
        if(!separate)select(capture,playback.getText());formats();
    }
    void formats(){
        const auto active=inventory.getProperty("active",{});
        const bool same=active.getProperty("open",{})==juce::var(true)&&
            active.getProperty("backend",{}).toString()==backend.getText()&&
            active.getProperty("captureDevice",{}).toString()==captureName()&&active.getProperty("playbackDevice",{}).toString()==playback.getText();
        juce::StringArray rs{"Auto"},bs{"Auto"};
        if(same){
            const auto rates=active.getProperty("rates",{}),buffers=active.getProperty("buffers",{});
            if(auto* v=rates.getArray())for(const auto& x:*v)rs.addIfNotAlreadyThere(x.toString());
            if(auto* v=buffers.getArray())for(const auto& x:*v)bs.addIfNotAlreadyThere(x.toString());
            rs.addIfNotAlreadyThere(active.getProperty("rate",{}).toString());
            bs.addIfNotAlreadyThere(active.getProperty("buffer",{}).toString());
        }
        fill(rate,rs,same?active.getProperty("rate",{}).toString():"Auto");
        fill(buffer,bs,same?active.getProperty("buffer",{}).toString():"Auto");
        sync();
    }
    void sync(){
        const bool ready=!busy()&&inventory.isObject()&&inventory.getProperty("driverReadbackStale",true)==juce::var(false);
        for(auto* c:{&backend,&capture,&playback,&rate,&buffer})c->setEnabled(ready);
        apply.setEnabled(ready&&page==Page::device&&playback.getText().isNotEmpty());refresh.setEnabled(!busy());presetTab.setEnabled(!busy());syncPinControls();
    }
};
}
