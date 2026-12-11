// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeAuxiliaryPanels.h"
namespace armix::native_mixer {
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
        refresh.onClick=[this]{requestList();};enable.onClick=[this]{command("enable",object("device",selected(device,devices)));};
        learn.onClick=[this]{auto p=response();p.getDynamicObject()->setProperty("target",selected(target,targets));p.getDynamicObject()->setProperty("device",selected(device,devices));command("learn",p);};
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
public:
    void requestList(){if(!pending.isEmpty())return;if(dispatch)dispatch(midiAuxRequest(model,"list",newId()));}
    void focusLearnTarget(const juce::var& request){quickLearnTarget=request;}
    void cancelBeforeHide(){quickLearnTarget=juce::var{};if(dispatch)dispatch(midiAuxRequest(model,"list",newId()));}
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
        if(quickLearnTarget.isObject()&&targets.isArray()&&!targets.getArray()->isEmpty()){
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
            message=target.getSelectedId()>0?"Target selected. Enable input if needed, then press Learn.":"This control is not available for MIDI Learn in this session.";
            quickLearnTarget=juce::var{};
        }
        sync();table.repaint();repaint();
    }
    bool ack(const juce::var& v){
        if(pending.isEmpty()||v.getProperty("requestId",{})!=juce::var(pending))return false;
        pending.clear();stopTimer();message=v.getProperty("message","").toString();sync();repaint();return true;
    }
    bool busy()const{return pending.isNotEmpty();}
    void resized()override{
        auto a=getLocalBounds().reduced(10);a.removeFromTop(34);auto row=a.removeFromTop(28);refresh.setBounds(row.removeFromRight(85).reduced(2));enable.setBounds(row.removeFromRight(85).reduced(2));device.setBounds(row.reduced(2));
        row=a.removeFromTop(28);learn.setBounds(row.removeFromRight(82).reduced(2));mode.setBounds(row.removeFromRight(130).reduced(2));target.setBounds(row.reduced(2));
        row=a.removeFromTop(28);split(row,{&cancel,&replace,&relearn,&remove,&configure,&browseFx,&browseShow});
        row=a.removeFromTop(28);inverted.setBounds(row.removeFromRight(95));low.setBounds(row.removeFromLeft(row.getWidth()/2));high.setBounds(row);
        row=a.removeFromTop(28);bankOff.setBounds(row.removeFromRight(85).reduced(2));bankNext.setBounds(row.removeFromRight(70).reduced(2));bankPrev.setBounds(row.removeFromRight(70).reduced(2));pinChannel.setBounds(row.removeFromRight(95).reduced(2));surface.setBounds(row.reduced(2));
        row=a.removeFromTop(28);feedbackOff.setBounds(row.removeFromRight(76).reduced(2));feedbackOn.setBounds(row.removeFromRight(76).reduced(2));feedbackChannel.setBounds(row.removeFromRight(72).reduced(2));protocol.setBounds(row.removeFromRight(82).reduced(2));output.setBounds(row.reduced(2));
        row=a.removeFromTop(28);profileLoad.setBounds(row.removeFromRight(95).reduced(2));profile.setBounds(row.removeFromRight(row.getWidth()/2).reduced(2));profileSave.setBounds(row.removeFromRight(95).reduced(2));profileName.setBounds(row.reduced(2));
        a.removeFromTop(4);a.removeFromBottom(48);table.setBounds(a);
    }
    void paint(juce::Graphics& g)override{
        art.drawUtilityMetal(g,getLocalBounds());auto a=getLocalBounds().reduced(10);
        g.setFont(juce::FontOptions(14.f,juce::Font::bold));g.setColour(juce::Colour(0xffe2e9eb));auto top=a.removeFromTop(30);g.drawText("MIDI & CONTROL SURFACES",top.removeFromLeft(260),juce::Justification::centredLeft,true);
        g.setFont(juce::FontOptions(11.f));g.setColour(juce::Colour(0xffb7e4e8));g.drawText(model.getProperty("phase","idle").toString().toUpperCase()+" · "+model.getProperty("target","").toString(),top,juce::Justification::centredRight,true);
        auto note=getLocalBounds().reduced(10).removeFromBottom(46);g.setColour(juce::Colour(0xffb9cbd1));
        g.drawText("Bank "+juce::String(int(model.getProperty("bankPage",0))+1)+"/"+model.getProperty("bankCount",0).toString()+" · "+model.getProperty("feedback",{}).getProperty("message","").toString(),note.removeFromTop(18),juce::Justification::centredLeft,true);
        g.setColour(juce::Colour(0xffd6b77b));g.drawFittedText(message,note,juce::Justification::centredLeft,2);
    }
private:
    const HardwareArtwork& art;NativePanelLook look;juce::TableListBox table;
    juce::ComboBox device,target,mode,surface,output,protocol,feedbackChannel,profile;
    juce::TextButton refresh{"REFRESH"},enable{"ENABLE"},learn{"LEARN"},cancel{"CANCEL"},replace{"REPLACE"},relearn{"RELEARN"},remove{"REMOVE"},configure{"APPLY"},pinChannel{"PIN CHANNEL"},bankPrev{"BANK −"},bankNext{"BANK +"},bankOff{"FIXED"},feedbackOn{"FB ON"},feedbackOff{"FB OFF"},profileSave{"SAVE PROFILE"},profileLoad{"LOAD PROFILE"},browseFx{"FX PARAM"},browseShow{"SHOWS"};
    juce::Slider low,high;juce::ToggleButton inverted{"Invert"};juce::TextEditor profileName;
    juce::var model,devices,targets,surfaces,outputs,mappings;juce::String pending,message;std::uint64_t serial=1000000000000000ULL;
    juce::String newId(){return juce::String(std::to_string(++serial));}
    static juce::var object(const char* k,const juce::var& v){auto p=juce::var(new juce::DynamicObject());p.getDynamicObject()->setProperty(k,v);return p;}
    static void split(juce::Rectangle<int> a,std::initializer_list<juce::Component*> controls){int n=int(controls.size());for(auto* c:controls)c->setBounds(a.removeFromLeft(a.getWidth()/n--).reduced(2));}
    static juce::var selectedRow(const juce::ComboBox& c,const juce::var& a){const auto i=c.getSelectedId()-1;return a.isArray()&&i>=0&&i<a.size()?a[i]:juce::var{};}
    static juce::var selected(const juce::ComboBox& c,const juce::var& a){return selectedRow(c,a).getProperty("id",{});}
    static void rebuild(juce::ComboBox& c,const juce::var& a,const juce::var& old){c.clear(juce::dontSendNotification);if(auto* list=a.getArray())for(int i=0;i<list->size();++i){const auto& r=(*list)[i];auto label=r.getProperty("label","Unavailable").toString();if(r.getProperty("connected",{})==juce::var(false)||r.getProperty("admitted",{})==juce::var(false))label+=" · unavailable";c.addItem(label,i+1);if(r.getProperty("id",{})==old)c.setSelectedId(i+1,juce::dontSendNotification);}if(c.getSelectedId()==0&&c.getNumItems()>0)c.setSelectedId(1,juce::dontSendNotification);}
    juce::var mapping(int i)const{return mappings.isArray()&&i>=0&&i<mappings.size()?mappings[i]:juce::var{};}
    juce::var mappingId()const{return mapping(table.getSelectedRow()).getProperty("id",{});}
    bool sameLease(const juce::var& a)const{for(const auto* k:{"session","context","revision"})if(a.getProperty(k,{})!=model.getProperty(k,{}))return false;return model.isObject();}
    juce::var response()const{auto p=object("mode",mode.getSelectedId()-1);auto* o=p.getDynamicObject();o->setProperty("low",low.getValue());o->setProperty("high",high.getValue());o->setProperty("inverted",inverted.getToggleState());return p;}
    void command(const char* action,const juce::var& payload={}){
        if(busy()||!dispatch)return;auto q=midiAuxRequest(model,action,newId(),payload);if(!q.isObject())return;
        pending=q.getProperty("requestId",{}).toString();startTimer(7000);sync();dispatch(q);
    }
    void timerCallback()override{stopTimer();pending.clear();message="MIDI receipt timeout · refresh accepted state";sync();repaint();requestList();}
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
    }
    int getNumRows()override{return mappings.isArray()?mappings.size():0;}
    void paintRowBackground(juce::Graphics& g,int row,int,int,bool selected)override{g.fillAll(juce::Colour(selected?0xff254750:row%2?0xff222b30:0xff293237));}
    void paintCell(juce::Graphics& g,int row,int column,int w,int h,bool)override{const char* keys[]={"label","deviceLabel","hardware","mode","status"};g.setFont(juce::FontOptions(11.f));g.setColour(juce::Colour(0xffdce7eb));g.drawText(mapping(row).getProperty(keys[column-1],"").toString(),4,0,juce::jmax(0,w-8),h,juce::Justification::centredLeft,true);}
    void selectedRowsChanged(int i)override{const auto r=mapping(i);if(r.isObject()){mode.setSelectedId(int(r.getProperty("encoderMode",0))+1,juce::dontSendNotification);low.setValue(double(r.getProperty("low",0.)),juce::dontSendNotification);high.setValue(double(r.getProperty("high",1.)),juce::dontSendNotification);inverted.setToggleState(bool(r.getProperty("inverted",false)),juce::dontSendNotification);}sync();}
};
}
