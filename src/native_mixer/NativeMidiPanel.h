// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeAuxiliaryPanels.h"
#include <algorithm>
namespace armix::native_mixer {
struct MidiWindowGeometry {
    int width,height,minWidth,minHeight,maxWidth,maxHeight;
};
// All inputs are JUCE logical pixels; the peer owns per-monitor DPI.
constexpr MidiWindowGeometry midiWindowGeometry(bool compact,int ownerWidth,int ownerHeight,
                                                int workWidth,int workHeight) noexcept {
    const auto availableWidth=std::max(1,workWidth-24);
    const auto availableHeight=std::max(1,workHeight-24);
    if(compact){
        const int w=std::min(384,availableWidth),h=std::min(202,availableHeight);
        return {w,h,w,h,w,h};
    }
    const int w=std::min(std::clamp(ownerWidth*7/10,680,1024),availableWidth);
    const int h=std::min(std::clamp(ownerHeight*7/10,455,740),availableHeight);
    return {w,h,std::min(570,w),std::min(405,h),availableWidth,availableHeight};
}
inline juce::var midiAuxRequest(const juce::var& model,const juce::String& action,const juce::String& id,const juce::var& payload={}){
    auto q=auxiliaryCommand(action);auto* p=q.getDynamicObject();p->setProperty("schemaVersion",1);p->setProperty("requestId",id);
    if(action!="list"){
        if(model.getProperty("schema",{})!=juce::var("arsonmix.midi-projection.v1"))return {};
        for(const auto& [from,to]:std::array<std::pair<const char*,const char*>,3>{{{"session","expectedSessionId"},{"context","expectedContextEpoch"},{"revision","expectedMappingRevision"}}}){
            const auto v=model.getProperty(from,{});if(!v.isString()||v.toString().isEmpty())return {};p->setProperty(to,v);
        }
        p->setProperty("payload",payload);
    }
    return q;
}
class NativeMidiPanel final:public juce::Component,private juce::TableListBoxModel,private juce::Timer {
public:
    explicit NativeMidiPanel(const HardwareArtwork& a):art(a){
        setLookAndFeel(&look);setOpaque(true);
        for(auto* c:{&device,&target,&mode,&surface,&output,&protocol,&feedbackChannel,&profile})addAndMakeVisible(*c);
        for(auto* b:{&refresh,&enable,&learn,&cancel,&replace,&relearn,&remove,&configure,&pinChannel,&bankPrev,&bankNext,&bankOff,&feedbackOn,&feedbackOff,&profileSave,&profileLoad,&browseFx,&browseShow}){panelSilicone(*b);addAndMakeVisible(*b);}
        panelPrimary(learn);panelDanger(cancel);
        for(auto* b:{&enable,&learn,&replace})panelUtilityHue(*b,UtilityHue::green);
        panelUtilityHue(cancel,UtilityHue::orange);
        for(auto* b:{&refresh,&relearn,&remove,&configure,&browseFx,&browseShow,&pinChannel,&bankPrev,&bankNext,
                     &bankOff,&feedbackOn,&feedbackOff,&profileSave,&profileLoad})panelUtilityAction(*b);
        panelUtilityHue(remove,UtilityHue::orange);
        panelUtilityHue(feedbackOn,UtilityHue::cyan);
        device.setTitle("MIDI controller input");target.setTitle("Mixer control to map");mode.setTitle("MIDI encoder mode");
        surface.setTitle("Control surface channel");output.setTitle("MIDI feedback output");
        protocol.setTitle("MIDI feedback protocol");feedbackChannel.setTitle("MIDI feedback channel");
        profile.setTitle("Saved MIDI profile");profileName.setTitle("MIDI profile name");
        profileName.setTextToShowWhenEmpty("Profile name",juce::Colour(0xff9bafb7));
        addAndMakeVisible(low);addAndMakeVisible(high);addAndMakeVisible(inverted);addAndMakeVisible(profileName);
        profileName.setInputRestrictions(64);
        profileName.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff11191d));profileName.setColour(juce::TextEditor::textColourId,juce::Colour(0xffdce7eb));
        for(auto* s:{&low,&high}){s->setSliderStyle(juce::Slider::LinearHorizontal);s->setTextBoxStyle(juce::Slider::TextBoxRight,false,45,20);s->setRange(0.,1.,.01);}
        low.setValue(0.,juce::dontSendNotification);high.setValue(1.,juce::dontSendNotification);
        for(const auto* name:{"Pickup","Relative 2's comp.","Relative binary","Relative sign","14-bit CC"})mode.addItem(name,mode.getNumItems()+1);
        mode.setSelectedId(1,juce::dontSendNotification);
        for(const auto* name:{"LEDs","CC","MCU"})protocol.addItem(name,protocol.getNumItems()+1);
        protocol.setSelectedId(1,juce::dontSendNotification);
        for(int i=0;i<16;++i)feedbackChannel.addItem("Ch "+juce::String(i+1),i+1);feedbackChannel.setSelectedId(16,juce::dontSendNotification);
        refresh.onClick=[this]{requestList();};
        enable.onClick=[this]{
            if(compact)enableThenLearn=selected(target,targets).toString();
            command("enable",object("device",selected(device,devices)));
        };
        learn.onClick=[this]{beginLearn();};
        cancel.onClick=[this]{command("cancel");};replace.onClick=[this]{command("replace");};
        relearn.onClick=[this]{auto p=object("mapping",mappingId());p.getDynamicObject()->setProperty("device",selected(device,devices));command("relearn",p);};
        remove.onClick=[this]{const auto id=mappingId(),lease=model;auto menu=makeMixerSvgMenu();menu.addItem(1,"Confirm remove mapping");menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&remove),[safe=juce::Component::SafePointer<NativeMidiPanel>(this),id,lease](int n){if(safe&&safe->isShowing()&&n==1&&safe->mappingId()==id&&safe->sameLease(lease))safe->command("remove",object("mapping",id));});};
        configure.onClick=[this]{auto p=response();p.getDynamicObject()->setProperty("mapping",mappingId());command("configure",p);};
        pinChannel.onClick=[this]{command("selectChannel",object("channel",selected(surface,surfaces)));};
        bankPrev.onClick=[this]{bank(juce::jmax(0,int(model.getProperty("bankPage",0))-1),true);};
        bankNext.onClick=[this]{bank(int(model.getProperty("bankEnabled",false))?int(model.getProperty("bankPage",0))+1:0,true);};
        bankOff.onClick=[this]{bank(0,false);};
        feedbackOff.onClick=[this]{command("feedback",object("enabled",false));};
        feedbackOn.onClick=[this]{auto p=object("enabled",true);auto* o=p.getDynamicObject();o->setProperty("device",selected(device,devices));o->setProperty("output",selected(output,outputs));o->setProperty("channel",feedbackChannel.getSelectedId()-1);o->setProperty("protocol",protocol.getSelectedId()==3?"mcu":protocol.getSelectedId()==2?"cc":"leds");command("feedback",p);};
        profileSave.onClick=[this]{profileCommand("profileSave",profileName.getText().trim());};
        profileLoad.onClick=[this]{profileCommand("profileLoad",profile.getText());};
        browseFx.onClick=[this]{command("fxBrowse",object("target",selected(target,targets)));};
        browseShow.onClick=[this]{command("showBrowse");};
        device.onChange=target.onChange=output.onChange=[this]{sync();};
        table.setModel(this);table.setRowHeight(27);table.setHeaderHeight(25);table.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff171f23));
        const char* names[]={"Target","Controller","Hardware","Mode","Status"};const int widths[]={220,150,110,80,140};
        for(int i=0;i<5;++i)table.getHeader().addColumn(names[i],i+1,widths[i],55,450);
        addAndMakeVisible(table);sync();
    }
    ~NativeMidiPanel()override{stopTimer();table.setModel(nullptr);setLookAndFeel(nullptr);}
    std::function<void(const juce::var&)> dispatch;
private:
    juce::var quickLearnTarget;
    bool compact=false;
    juce::String enableThenLearn;
public:
    void requestList(){if(!pending.isEmpty())return;if(dispatch)dispatch(midiAuxRequest(model,"list",newId()));}
    void setQuickLearnTarget(const juce::var& request){
        ++viewGeneration;enableThenLearn.clear();quickLearnTarget=request;
        compact=request.getProperty("operation",{}).isString();
        if(compact)target.setSelectedId(0,juce::dontSendNotification);
        for(auto* b:{&refresh,&enable,&learn,&replace,&cancel})panelUtilityAction(*b,compact);
        refresh.setButtonText(compact?"Refresh":"REFRESH");cancel.setButtonText(compact?"Cancel":"CANCEL");
        for(juce::Component* c:std::array<juce::Component*,28>{{
            &target,&mode,&surface,&output,&protocol,&feedbackChannel,&profile,&table,
            &low,&high,&inverted,&profileName,&relearn,&remove,&configure,&pinChannel,
            &bankPrev,&bankNext,&bankOff,&feedbackOn,&feedbackOff,&profileSave,&profileLoad,
            &browseFx,&browseShow,&refresh,&learn,&replace}})
            c->setVisible(!compact);
        learn.setVisible(true);replace.setVisible(true);refresh.setVisible(true);
        resized();sync();repaint();
    }
    void cancelBeforeHide(){++viewGeneration;enableThenLearn.clear();quickLearnTarget=juce::var{};if(dispatch)dispatch(midiAuxRequest(model,"list",newId()));}
    bool keyPressed(const juce::KeyPress& key)override{
        if(compact&&key.getKeyCode()==juce::KeyPress::escapeKey){
            if(auto* window=findParentComponentOfClass<juce::DocumentWindow>())window->closeButtonPressed();
            return true;
        }
        return false;
    }
    void reset(){stopTimer();model=devices=targets=surfaces=outputs=mappings=juce::var{};pending.clear();message.clear();for(auto* c:{&device,&target,&surface,&output,&profile})c->clear(juce::dontSendNotification);table.updateContent();sync();repaint();}
    void receive(const juce::var& v){
        if(v.getProperty("schema",{})!=juce::var("arsonmix.midi-projection.v1"))return;
        const auto oldMapping=mappingId();
        const auto oldDevice=selected(device,devices),oldTarget=selected(target,targets),oldSurface=selected(surface,surfaces),oldOutput=selected(output,outputs);
        const auto previousProfiles=model.getProperty("profileNames",{});model=v;
        auto update=[&](juce::ComboBox& c,juce::var& dst,const juce::var& next,const juce::var& old){
            if(juce::JSON::toString(dst,true)==juce::JSON::toString(next,true))return;
            dst=next;rebuild(c,dst,old);
        };
        update(device,devices,v.getProperty("devices",{}),oldDevice);
        update(target,targets,v.getProperty("targets",{}),oldTarget);
        update(surface,surfaces,v.getProperty("surfaceChannels",{}),oldSurface);
        update(output,outputs,v.getProperty("feedback",{}).getProperty("outputs",{}),oldOutput);
        auto profiles=v.getProperty("profileNames",{});
        if(juce::JSON::toString(previousProfiles,true)!=juce::JSON::toString(profiles,true)){
            const auto oldProfile=profile.getText();profile.clear(juce::dontSendNotification);if(auto* list=profiles.getArray())for(const auto& item:*list)profile.addItem(item.toString(),profile.getNumItems()+1);profile.setText(oldProfile,juce::dontSendNotification);
        }
        const auto nextMappings=v.getProperty("mappings",{});
        if(juce::JSON::toString(mappings,true)!=juce::JSON::toString(nextMappings,true)){
            mappings=nextMappings;table.updateContent();int found=-1;
            if(oldMapping.isString())for(int i=0;i<getNumRows();++i)if(mapping(i).getProperty("id",{})==oldMapping){found=i;break;}
            if(found>=0)table.selectRow(found,false,true);else table.deselectAllRows();
        }
        message=v.getProperty("message","").toString();
        if(quickLearnTarget.isObject()&&targets.isArray()){
            target.setSelectedId(0,juce::dontSendNotification);
            const auto id=quickLearnTarget.getProperty("channelId",{});
            const auto op=quickLearnTarget.getProperty("operation",{});
            const auto insert=quickLearnTarget.getProperty("insertId",{}).toString();
            for(int i=0;i<targets.getArray()->size();++i){
                const auto& row=targets.getArray()->getReference(i);
                if(row.getProperty("channelId",{})==id&&row.getProperty("operation",{})==op&&
                   row.getProperty("insertId",{}).toString()==insert&&row.getProperty("admitted",{})==juce::var(true)){
                    target.setSelectedId(i+1,juce::dontSendNotification);break;
                }
            }
            if(compact){
                // Retain the exact chosen scope on every projection; never fall
                // back to the first target after a device or graph change.
                if(auto* rows=devices.getArray();rows&&oldDevice.isVoid()){
                    int first=0;
                    for(int i=0;i<rows->size();++i){
                        const auto& d=(*rows)[i];if(!bool(d.getProperty("connected",false)))continue;
                        if(!first)first=i+1;
                        if(bool(d.getProperty("enabled",false))){first=i+1;break;}
                    }
                    device.setSelectedId(first,juce::dontSendNotification);
                }
            }else quickLearnTarget=juce::var{};
        }
        sync();table.repaint();repaint();
    }
    bool ack(const juce::var& v){
        if(pending.isEmpty()||v.getProperty("requestId",{})!=juce::var(pending))return false;
        pending.clear();stopTimer();message=v.getProperty("message","").toString();
        const auto desired=std::exchange(enableThenLearn,juce::String{});
        if(compact&&desired.isNotEmpty()&&bool(v.getProperty("ok",false))){
            const auto generation=viewGeneration;
            const auto lease=model;
            juce::MessageManager::callAsync([safe=juce::Component::SafePointer<NativeMidiPanel>(this),generation,lease,desired]{
                if(safe&&safe->isShowing()&&safe->compact&&safe->viewGeneration==generation&&
                   safe->sameLease(lease)&&selected(safe->target,safe->targets)==juce::var(desired))
                    safe->beginLearn();
            });
        }
        sync();repaint();return true;
    }
    bool busy()const{return pending.isNotEmpty();}
    void resized()override{
        if(compact){
            auto a=getLocalBounds().reduced(14,10);
            auto footer=a.removeFromBottom(UtilityMetrics::action);
            cancel.setBounds(footer.removeFromRight(82));footer.removeFromRight(8);
            replace.setBounds(footer);enable.setBounds(footer);learn.setBounds(footer);
            a.removeFromBottom(8);
            auto row=a.removeFromBottom(UtilityMetrics::field);
            refresh.setBounds(row.removeFromRight(82).withSizeKeepingCentre(82,UtilityMetrics::action));
            row.removeFromRight(8);device.setBounds(row);return;
        }
        auto a=getLocalBounds().reduced(12,6);a.removeFromTop(26);
        learnBand=a.removeFromTop(19);
        auto row=a.removeFromTop(28);refresh.setBounds(row.removeFromRight(85).reduced(2));enable.setBounds(row.removeFromRight(85).reduced(2));device.setBounds(row.reduced(2));
        row=a.removeFromTop(28);learn.setBounds(row.removeFromRight(82).reduced(2));mode.setBounds(row.removeFromRight(130).reduced(2));target.setBounds(row.reduced(2));
        row=a.removeFromTop(28);split(row,{&cancel,&replace,&relearn,&remove,&configure,&browseFx,&browseShow});
        row=a.removeFromTop(28);inverted.setBounds(row.removeFromRight(95));low.setBounds(row.removeFromLeft(row.getWidth()/2));high.setBounds(row);
        surfaceBand=a.removeFromTop(19);
        row=a.removeFromTop(28);bankOff.setBounds(row.removeFromRight(85).reduced(2));bankNext.setBounds(row.removeFromRight(70).reduced(2));bankPrev.setBounds(row.removeFromRight(70).reduced(2));pinChannel.setBounds(row.removeFromRight(95).reduced(2));surface.setBounds(row.reduced(2));
        row=a.removeFromTop(28);feedbackOff.setBounds(row.removeFromRight(76).reduced(2));feedbackOn.setBounds(row.removeFromRight(76).reduced(2));feedbackChannel.setBounds(row.removeFromRight(72).reduced(2));protocol.setBounds(row.removeFromRight(82).reduced(2));output.setBounds(row.reduced(2));
        row=a.removeFromTop(28);profileLoad.setBounds(row.removeFromRight(95).reduced(2));profile.setBounds(row.removeFromRight(row.getWidth()/2).reduced(2));profileSave.setBounds(row.removeFromRight(95).reduced(2));profileName.setBounds(row.reduced(2));
        a.removeFromTop(3);mappingBand=a.removeFromTop(19);a.removeFromBottom(42);table.setBounds(a);
        const int w=std::max(0,a.getWidth()-18);
        const std::array<int,5> weights{30,21,15,15,19};
        auto& head=table.getHeader();int used=0;
        for(std::size_t i=0;i<weights.size();++i){
            const int bw=i+1==weights.size()?w-used:w*weights[i]/100;
            head.setColumnWidth(int(i)+1,bw);used+=bw;
        }
    }
    void paint(juce::Graphics& g)override{
        art.drawUtilityMetal(g,getLocalBounds());
        if(compact){
            auto a=getLocalBounds().reduced(14,10);
            g.setColour(juce::Colour(0xff80bcb7));
            g.fillRoundedRectangle(10.f,14.f,2.f,16.f,1.f);
            a.removeFromLeft(4);
            const auto phase=model.getProperty("phase","idle").toString();
            const auto t=selectedRow(target,targets);
            const auto d=selectedRow(device,devices);
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(15.f,true));
            g.setColour(juce::Colour(0xffe6f3f6));
            g.drawFittedText(t.getProperty("label",quickLearnTarget.getProperty("channelLabel","MIDI control")).toString(),a.removeFromTop(25),juce::Justification::centredLeft,1,.92f);
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f));
            g.setColour(juce::Colour(0xffbce3ec));
            auto hint=busy()?juce::String("Waiting for MIDI..."):
                phase=="armed"?juce::String("Move a fader or knob, or press a button."):
                phase=="candidate"?juce::String("Already assigned. Replace this mapping?"):
                phase=="pending"?juce::String("Saving MIDI mapping..."):
                !t.isObject()?(bool(quickLearnTarget.getProperty("offlineWorkspace",false))?
                    juce::String("Start audio to learn this control."):juce::String("This mixer control is not available for Learn.")):
                !bool(d.getProperty("connected",false))?juce::String("Connect a MIDI controller, then Refresh."):
                !bool(d.getProperty("enabled",false))?juce::String("Enable your controller to start learning."):
                message.isNotEmpty()?message:juce::String("Press Learn, then move your controller.");
            g.drawFittedText(hint,a.removeFromTop(32),juce::Justification::centredLeft,2,.92f);return;
        }
        auto a=getLocalBounds().reduced(12,6);
        auto top=a.removeFromTop(26);
        auto caption=top.removeFromLeft(std::min(224,top.getWidth()/2));
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(15.f,true));g.setColour(juce::Colour(0xffe2eef3));
        g.drawFittedText("MIDI mapping desk",caption,juce::Justification::centredLeft,1,.86f);
        const auto section=[&g](juce::Rectangle<int> bounds,const juce::String& title){
            g.setColour(juce::Colour(0xff202a2e));g.fillRoundedRectangle(bounds.toFloat().reduced(1.f,1.f),3.f);
            g.setColour(juce::Colour(0xff93bcc8));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true));
            g.drawFittedText(title,bounds.reduced(8,0),juce::Justification::centredLeft,1,.88f);
        };
        section(learnBand,"CONTROLLER INPUT / LEARN");
        section(surfaceBand,"CONTROL SURFACE / FEEDBACK / PROFILES");
        section(mappingBand,"ASSIGNED MAPPINGS");
        g.setFont(juce::FontOptions(11.f));g.setColour(juce::Colour(0xffb7e4e8));g.drawText(model.getProperty("phase","idle").toString().toUpperCase()+juce::String::fromUTF8(" \xc2\xb7 ")+model.getProperty("target","").toString(),top,juce::Justification::centredRight,true);
        auto note=getLocalBounds().reduced(12,6).removeFromBottom(41);g.setColour(juce::Colour(0xffb9cbd1));
        g.drawText("Bank "+juce::String(int(model.getProperty("bankPage",0))+1)+"/"+model.getProperty("bankCount",0).toString()+juce::String::fromUTF8(" \xc2\xb7 ")+model.getProperty("feedback",{}).getProperty("message","").toString(),note.removeFromTop(18),juce::Justification::centredLeft,true);
        g.setColour(juce::Colour(0xffd6b77b));g.drawFittedText(message,note,juce::Justification::centredLeft,2);
    }
private:
    const HardwareArtwork& art;NativePanelLook look;juce::TableListBox table;
    juce::Rectangle<int> learnBand,surfaceBand,mappingBand;
    juce::ComboBox device,target,mode,surface,output,protocol,feedbackChannel,profile;
    juce::TextButton refresh{"REFRESH"},enable{"ENABLE"},learn{"LEARN"},cancel{"CANCEL"},replace{"REPLACE"},relearn{"RELEARN"},remove{"REMOVE"},configure{"APPLY"},pinChannel{"PIN CHANNEL"},bankPrev{juce::String::fromUTF8("BANK \xe2\x88\x92")},bankNext{"BANK +"},bankOff{"FIXED"},feedbackOn{"FB ON"},feedbackOff{"FB OFF"},profileSave{"SAVE PROFILE"},profileLoad{"LOAD PROFILE"},browseFx{"FX PARAM"},browseShow{"SHOWS"};
    juce::Slider low,high;juce::ToggleButton inverted{"Invert"};juce::TextEditor profileName;
    juce::var model,devices,targets,surfaces,outputs,mappings;juce::String pending,message;std::uint64_t serial=1000000000000000ULL;
    juce::String newId(){return juce::String(std::to_string(++serial));}
    static juce::var object(const char* k,const juce::var& v){auto p=juce::var(new juce::DynamicObject());p.getDynamicObject()->setProperty(k,v);return p;}
    static void split(juce::Rectangle<int> a,std::initializer_list<juce::Component*> controls){int n=int(controls.size());for(auto* c:controls)c->setBounds(a.removeFromLeft(a.getWidth()/n--).reduced(2));}
    static juce::var selectedRow(const juce::ComboBox& c,const juce::var& a){const auto i=c.getSelectedId()-1;return a.isArray()&&i>=0&&i<a.size()?a[i]:juce::var{};}
    static juce::var selected(const juce::ComboBox& c,const juce::var& a){return selectedRow(c,a).getProperty("id",{});}
    static void rebuild(juce::ComboBox& c,const juce::var& a,const juce::var& old){c.clear(juce::dontSendNotification);if(auto* list=a.getArray())for(int i=0;i<list->size();++i){const auto& r=(*list)[i];auto label=r.getProperty("label","Unavailable").toString();if(r.getProperty("connected",{})==juce::var(false)||r.getProperty("admitted",{})==juce::var(false))label+=juce::String::fromUTF8(" \xc2\xb7 unavailable");c.addItem(label,i+1);if(r.getProperty("id",{})==old)c.setSelectedId(i+1,juce::dontSendNotification);}if(c.getSelectedId()==0&&c.getNumItems()>0)c.setSelectedId(1,juce::dontSendNotification);}
    juce::var mapping(int i)const{return mappings.isArray()&&i>=0&&i<mappings.size()?mappings[i]:juce::var{};}
    juce::var mappingId()const{return mapping(table.getSelectedRow()).getProperty("id",{});}
    std::uint64_t viewGeneration=0;
    void beginLearn(){
        const auto d=selectedRow(device,devices),t=selectedRow(target,targets);
        if(!bool(d.getProperty("connected",false))||!bool(d.getProperty("enabled",false))||
           !bool(t.getProperty("admitted",false))||model.getProperty("phase","idle")!=juce::var("idle"))return;
        auto payload=compact?object("target",t.getProperty("id",{})):response();
        auto* o=payload.getDynamicObject();
        o->setProperty("target",t.getProperty("id",{}));o->setProperty("device",d.getProperty("id",{}));
        if(compact)if(auto* rows=mappings.getArray())for(const auto& map:*rows)
            if(map.getProperty("target",{})==t.getProperty("id",{})){
                o->setProperty("mapping",map.getProperty("id",{}));command("relearn",payload);return;
            }
        command("learn",payload);
    }
    bool sameLease(const juce::var& a)const{for(const auto* k:{"session","context","revision"})if(a.getProperty(k,{})!=model.getProperty(k,{}))return false;return model.isObject();}
    juce::var response()const{auto p=object("mode",mode.getSelectedId()-1);auto* o=p.getDynamicObject();o->setProperty("low",low.getValue());o->setProperty("high",high.getValue());o->setProperty("inverted",inverted.getToggleState());return p;}
    void command(const char* action,const juce::var& payload={}){
        if(busy()||!dispatch)return;auto q=midiAuxRequest(model,action,newId(),payload);if(!q.isObject())return;
        pending=q.getProperty("requestId",{}).toString();startTimer(7000);sync();dispatch(q);
    }
    void timerCallback()override{stopTimer();pending.clear();enableThenLearn.clear();message=juce::String::fromUTF8("MIDI receipt timeout \xc2\xb7 refresh accepted state");sync();repaint();requestList();}
    void bank(int page,bool enabled){auto p=object("page",page);p.getDynamicObject()->setProperty("enabled",enabled);command("bank",p);}
    void profileCommand(const char* action,const juce::String& name){if(name.isEmpty())return;auto p=object("name",name);p.getDynamicObject()->setProperty("device",selected(device,devices));command(action,p);}
    void sync(){const bool ready=model.isObject()&&!busy(),idle=model.getProperty("phase","idle")==juce::var("idle"),editing=ready&&idle;
        const auto d=selectedRow(device,devices),t=selectedRow(target,targets),map=mappingId();const bool enabled=d.getProperty("enabled",{})==juce::var(true);
        refresh.setEnabled(!busy());enable.setEnabled(editing&&d.getProperty("connected",{})==juce::var(true)&&!enabled);learn.setEnabled(editing&&enabled&&t.getProperty("admitted",{})==juce::var(true));
        cancel.setEnabled(ready&&!idle&&model.getProperty("phase",{})!=juce::var("pending"));replace.setEnabled(ready&&model.getProperty("phase",{})==juce::var("candidate"));
        relearn.setEnabled(editing&&enabled&&map.isString());remove.setEnabled(editing&&map.isString());configure.setEnabled(editing&&map.isString());
        pinChannel.setEnabled(editing&&selected(surface,surfaces).isString());bankPrev.setEnabled(editing&&int(model.getProperty("bankPage",0))>0);bankNext.setEnabled(editing&&(!bool(model.getProperty("bankEnabled",false))||int(model.getProperty("bankPage",0))+1<int(model.getProperty("bankCount",0))));bankOff.setEnabled(editing);
        feedbackOn.setEnabled(editing&&enabled&&selected(output,outputs).isString());feedbackOff.setEnabled(editing);profileSave.setEnabled(editing&&enabled);profileLoad.setEnabled(editing&&enabled);
        browseFx.setEnabled(editing&&t.getProperty("operation",{}).toString().containsIgnoreCase("FX"));browseShow.setEnabled(editing);
        enable.setButtonText(compact?"Enable & Learn":"ENABLE");
        if(compact){
            enable.setVisible(idle&&!enabled);enable.setEnabled(enable.isEnabled()&&t.getProperty("admitted",{})==juce::var(true));
            learn.setVisible(idle&&enabled);replace.setVisible(model.getProperty("phase",{})==juce::var("candidate"));
        }else{enable.setVisible(true);learn.setVisible(true);replace.setVisible(true);}
    }
    int getNumRows()override{return mappings.isArray()?mappings.size():0;}
    void paintRowBackground(juce::Graphics& g,int row,int,int,bool selected)override{g.fillAll(juce::Colour(selected?0xff254750:row%2?0xff222b30:0xff293237));}
    void paintCell(juce::Graphics& g,int row,int column,int w,int h,bool)override{const char* keys[]={"label","deviceLabel","hardware","mode","status"};g.setFont(juce::FontOptions(11.f));g.setColour(juce::Colour(0xffdce7eb));g.drawText(mapping(row).getProperty(keys[column-1],"").toString(),4,0,juce::jmax(0,w-8),h,juce::Justification::centredLeft,true);}
    void selectedRowsChanged(int i)override{const auto r=mapping(i);if(r.isObject()){mode.setSelectedId(int(r.getProperty("encoderMode",0))+1,juce::dontSendNotification);low.setValue(double(r.getProperty("low",0.)),juce::dontSendNotification);high.setValue(double(r.getProperty("high",1.)),juce::dontSendNotification);inverted.setToggleState(bool(r.getProperty("inverted",false)),juce::dontSendNotification);}sync();}
};
}
