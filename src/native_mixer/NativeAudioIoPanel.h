// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <functional>
#include "NativePanelLook.h"
#include "../ArSonFloatingCloseButton.h"
#include "NativeNamedPresetPanel.h"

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
// Figma 72:4739 keeps the last verified device, pending request and
// transaction outcome visually separate. No state here admits PCM.
class NativeAudioIoPanel final:public juce::Component{
public:
    NativeAudioIoPanel(){
        setOpaque(true);setLookAndFeel(&look);
        addChildComponent(named);panelSilicone(presetTab);addAndMakeVisible(presetTab);presetTab.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff334249));presetTab.onClick=[this]{if(!busy())setPresetMode(!presetMode);};
        named.dispatch=[this](juce::var q){if(onApply)onApply(std::move(q));};
        named.onBusyChanged=[this]{presetTab.setEnabled(!busy());};
        for(auto* c:{&backend,&capture,&playback,&rate,&buffer}){
            addAndMakeVisible(*c);
            c->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff182329));
            c->setColour(juce::ComboBox::textColourId,juce::Colour(0xffe0e9ed));
            c->setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff52636a));
        }
        for(auto* b:{&refresh,&apply}){
            panelSilicone(*b);addAndMakeVisible(*b);b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff334249));
        }
        addAndMakeVisible(close);
        panelPrimary(apply);
        backend.onChange=[this]{endpoints(false);};
        capture.onChange=[this]{if(!separate)select(playback,capture.getText());formats();};
        playback.onChange=[this]{if(!separate)select(capture,playback.getText());formats();};
        refresh.onClick=[this]{if(!busy()&&onInventory)onInventory();};
        close.onClick=[this]{setVisible(false);};
        apply.onClick=[this]{
            if(busy()||!onApply)return;
            const auto id="native-io-"+juce::Uuid().toDashedString();
            const auto request=nativeDeviceRequest(inventory,backend.getText(),captureName(),playback.getText(),
                rate.getText().getDoubleValue(),buffer.getText().getIntValue(),id);
            if(!request.isObject()){message="Refresh inventory and select an available endpoint.";repaint();return;}
            pending=id;message="Applying device configuration. You can keep using the mixer.";sync();repaint();onApply(request);
        };
    }
    ~NativeAudioIoPanel()override{setLookAndFeel(nullptr);}
    void setArtwork(const HardwareArtwork* a){artwork=a;named.setArtwork(a);repaint();}
    std::function<void()> onInventory;
    std::function<void(juce::var)> onApply;
    bool busy()const{return pending.isNotEmpty()||named.busy();}
    bool namedReceipt(const char* event,const juce::var& v){return named.receive(event,v);}
    void open(){setVisible(true);toFront(false);if(!busy()){if(presetMode)named.read();else if(onInventory)onInventory();}}
    void rejectInventory(const juce::String& reason){if(!busy()){inventory=juce::var{};named.acceptInventory(inventory);message=reason;sync();repaint();}}
    void acceptInventory(const juce::var& value){
        if(busy())return;
        named.acceptInventory(value);inventory=value;const auto active=value.getProperty("active",{}),types=value.getProperty("types",{});
        if(value.getProperty("driverReadbackStale",{})==juce::var(false))updateAcceptedDevice(active);
        juce::StringArray names;
        if(auto* rows=types.getArray())for(const auto& row:*rows)names.addIfNotAlreadyThere(row.getProperty("name",{}).toString());
        fill(backend,names,active.getProperty("backend",{}).toString());endpoints(true);
        message=value.getProperty("driverReadbackStale",true)==juce::var(true)?
            "Driver readback unavailable. Apply disabled.":"Select a device, then Apply. Existing verified pins are preserved.";
        sync();repaint();
    }
    bool acceptAck(const juce::var& ack){
        if(pending.isEmpty()||ack.getProperty("requestId",{}).toString()!=pending)return false;
        pending.clear();
        const auto active=ack.getProperty("active",{});const auto error=ack.getProperty("error",{}).toString();
        message=ack.getProperty("state",{}).toString()+(error.isNotEmpty()?" - "+error:juce::String{});
        updateAcceptedDevice(active);
        rejected=ack.getProperty("ok",{})!=juce::var(true);
        completed=true;
        inventory=juce::var{};sync();repaint();return true;
    }
    void resized()override{
        auto a=getLocalBounds().reduced(14);auto header=a.removeFromTop(35);
        close.setBounds(header.removeFromRight(24).withSizeKeepingCentre(24,24));header.removeFromRight(8);presetTab.setBounds(header.removeFromRight(150).reduced(2,3));
        if(presetMode){a.removeFromBottom(34);named.setBounds(a);return;}
        auto b=a.removeFromBottom(34);
        apply.setBounds(b.removeFromRight(108).reduced(2));
        refresh.setBounds(b.removeFromRight(100).reduced(2));
        a.removeFromTop(28);
        const auto rowHeight=juce::jlimit(22,34,(a.getHeight()-42)/5);
        for(auto* c:{&backend,&capture,&playback,&rate,&buffer}){
            auto row=a.removeFromTop(rowHeight);row.removeFromLeft(110);c->setBounds(row.reduced(0,3));
        }
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff303539));
        if(artwork){artwork->drawUtilityMetal(g,getLocalBounds());artwork->drawUtilityMetal(g,getLocalBounds().reduced(8,0).withTrimmedTop(44).withTrimmedBottom(48),true);}
        auto a=getLocalBounds().reduced(14);
        g.setColour(juce::Colour(0xffe2e9eb));g.setFont(juce::FontOptions(15.f,juce::Font::bold));
        g.drawText(presetMode?"AUDIO I/O / NAMED PRESETS":"AUDIO I/O / DEVICE SETUP",a.removeFromTop(35).withTrimmedRight(182),juce::Justification::centredLeft,true);
        if(presetMode)return;
        a.removeFromBottom(34);
        auto status=a.removeFromTop(28);
        const auto applyStatus=pending.isNotEmpty()?juce::String("Applying device..."):
            completed?(rejected?juce::String("Not applied"):juce::String("Apply accepted")):juce::String("No change requested");
        drawStatus(g,status.removeFromLeft(status.getWidth()*3/5),acceptedDevice,0xffafcfd0);
        drawStatus(g,status,applyStatus,pending.isNotEmpty()||rejected?0xffe0bc84:0xffc9d8d9);
        g.setFont(juce::FontOptions(12.f));g.setColour(juce::Colour(0xffb5c2c9));
        const auto rowHeight=juce::jlimit(22,34,(a.getHeight()-42)/5);
        for(const auto* label:{"Backend","Capture","Playback","Sample rate","Buffer"})
            g.drawText(label,a.removeFromTop(rowHeight).removeFromLeft(106),juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xffd7c39c));g.drawFittedText(message,a.reduced(0,4),juce::Justification::centredLeft,3);
    }
    const juce::String& verifiedDeviceLabel()const noexcept{return acceptedDevice;}
private:
    NativePanelLook look;
    const HardwareArtwork* artwork=nullptr;
    NativeNamedPresetPanel named;juce::TextButton presetTab{"NAMED PRESETS"};bool presetMode=false;
    void setPresetMode(bool next){
        presetMode=next;presetTab.setButtonText(next?"DEVICE SETUP":"NAMED PRESETS");named.setVisible(next);
        for(auto* c:{&backend,&capture,&playback,&rate,&buffer})c->setVisible(!next);
        refresh.setVisible(!next);apply.setVisible(!next);resized();repaint();
        if(next)named.read();else if(onInventory)onInventory();
    }
    juce::ComboBox backend,capture,playback,rate,buffer;
    juce::TextButton refresh{"Refresh"},apply{"Apply"};
    armix::ui::FloatingCloseButton close{"Close Audio I/O"};
    juce::var inventory;
    juce::String pending,message,acceptedDevice{"Device not yet verified"};
    bool separate=false,completed=false,rejected=false;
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
    static void drawStatus(juce::Graphics& g,juce::Rectangle<int> bounds,const juce::String& label,juce::uint32 ink){
        const auto slab=bounds.reduced(2,3);
        NativePanelLook::lcd(g,slab.toFloat(),juce::Colour(0xff222d33),juce::Colour(0xff192127),juce::Colour(0xff495962));
        g.setColour(juce::Colour(ink));g.setFont(juce::FontOptions(11.f));
        g.drawFittedText(label,slab.reduced(8,0),juce::Justification::centredLeft,1,.80f);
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
        apply.setEnabled(ready&&playback.getText().isNotEmpty());refresh.setEnabled(!busy());presetTab.setEnabled(!busy());
    }
};
}
