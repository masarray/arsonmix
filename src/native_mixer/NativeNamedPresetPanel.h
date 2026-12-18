// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePanelLook.h"
#include "MixerHardwareArtwork.h"
#include <vector>
namespace armix::native_mixer {
// Presentation-only adapter to NamedPatchStore. Presets describe desired
// pins, never authorize audio, alter the graph or automatically remap.
inline juce::var namedPresetRequest(const juce::var& active,const juce::var& store,
    bool output,const juce::String& action,const juce::String& operation,const juce::String& id,bool makeId=true){
    const auto gen=active.getProperty("deviceGeneration",{}),rev=store.getProperty("revision",{});
    if(active.getProperty("driverReadbackStale",{})!=juce::var(false)||
       active.getProperty("open",{})!=juce::var(true)||active.getProperty("authorized",{})!=juce::var(true)||
       !(gen.isInt()||gen.isInt64())||!rev.isInt()||int(rev)<0||
       store.getProperty("readOnly",{})!=juce::var(false))return {};
    auto p=std::make_unique<juce::DynamicObject>();
    for(const auto* key:{"backend","captureDevice","playbackDevice"}){
        const auto v=active.getProperty(key,{});if(!v.isString())return {};p->setProperty(key,v);
    }
    if(active.getProperty("backend",{}).toString().isEmpty()||active.getProperty("playbackDevice",{}).toString().isEmpty())return {};
    if(output&&active.getProperty("backend",{})!=juce::var("ASIO"))return {};
    p->setProperty("action",action);p->setProperty("operation",operation);
    p->setProperty("id",id);p->setProperty("revision",rev);p->setProperty("deviceGeneration",gen);
    p->setProperty("side",output?"output":"input");
    if(makeId)p->setProperty("requestId",(action=="audioNamedProfileFile"?"io-file-":"io-preset-")+juce::Uuid().toDashedString());
    return juce::var(p.release());
}
class NativeNamedPresetPanel final:public juce::Component{
public:
    NativeNamedPresetPanel(){
        for(auto* b:{&input,&output,&save,&remove,&openFile,&exportFile,&importFile,&refresh}){
            panelUtilityAction(*b);addAndMakeVisible(*b);b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff303c41));
        }
        for(auto* c:{&presets,&format,&left,&right}){
            addAndMakeVisible(*c);c->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff11191d));
            c->setColour(juce::ComboBox::textColourId,juce::Colour(0xffdce7eb));c->setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff52636a));
        }
        addAndMakeVisible(name);name.setInputRestrictions(48);
        name.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff11191d));name.setColour(juce::TextEditor::textColourId,juce::Colour(0xffdce7eb));
        input.onClick=[this]{side(false);};output.onClick=[this]{side(true);};
        presets.onChange=[this]{loadSelected();sync();};format.onChange=[this]{sync();};
        left.onChange=right.onChange=[this]{sync();};name.onTextChange=[this]{sync();};
        save.onClick=[this]{auto q=editRequest("SAVE");if(q.isObject())send(q);};
        remove.onClick=[this]{
            auto q=editRequest("REMOVE");if(!q.isObject())return;
            auto menu=makeMixerSvgMenu();menu.addItem(1,"Confirm remove "+name.getText().trim());
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&remove),
                [safe=juce::Component::SafePointer<NativeNamedPresetPanel>(this),q](int n){
                    if(safe&&n==1&&safe->isShowing()&&!safe->busy()&&safe->sameLease(q))safe->send(q);
                });
        };
        openFile.onClick=[this]{file("OPEN");};exportFile.onClick=[this]{file("EXPORT");};
        importFile.onClick=[this]{
            if(!preview.isObject()||!sameLease(previewLease))return;
            auto q=lease("audioNamedPatchEdit","IMPORT",{});
            if(q.isObject()){q.getDynamicObject()->setProperty("profile",preview);preview=juce::var{};previewLease=juce::var{};send(q);}
        };
        refresh.onClick=[this]{read();};
        panelTab(input,true);panelPrimary(save);panelPrimary(importFile);sync();
    }
    void setArtwork(const HardwareArtwork* a){artwork=a;repaint();}
    std::function<void(juce::var)> dispatch;
    std::function<void()> onBusyChanged;
    bool busy()const{return pending.isNotEmpty();}
    void read(){
        if(busy()||!dispatch)return;
        auto q=juce::var(new juce::DynamicObject());
        q.getDynamicObject()->setProperty("action","audioNamedPatchRead");
        q.getDynamicObject()->setProperty("requestId","io-preset-"+juce::Uuid().toDashedString());
        send(q);
    }
    void acceptInventory(const juce::var& v){
        if(busy())return;
        const auto nextActive=v.getProperty("active",{}),nextStore=v.getProperty("namedPatches",{});
        if(juce::JSON::toString(nextActive,true)==juce::JSON::toString(active,true)&&
           juce::JSON::toString(nextStore,true)==juce::JSON::toString(store,true))return;
        active=nextActive;store=nextStore;
        preview=juce::var{};previewLease=juce::var{};rebuild();
    }
    bool receive(const char* event,const juce::var& v){
        if(!busy()||v.getProperty("requestId",{}).toString()!=pending)return false;
        const auto previous=request;pending.clear();request=juce::var{};
        const juce::String kind(event);
        if(kind=="arMixNamedPatchReadback"){
            active=v.getProperty("active",{});store=v.getProperty("namedPatches",{});
            preview=juce::var{};previewLease=juce::var{};rebuild();
            if(store.getProperty("readOnly",{})==juce::var(true))message=store.getProperty("error","Preset library is read-only").toString();
            else if(!lease("audioNamedPatchEdit","SAVE",{}).isObject())message="No authorized device for this side · refresh after device setup";
            else if(message.isEmpty())message="Accepted preset library";
        }else if(kind=="arMixNamedPatchAck"){
            message=v.getProperty("ok",{})==juce::var(true)?"Saved metadata · reading accepted library":v.getProperty("error",{}).toString();
            preview=juce::var{};previewLease=juce::var{};
            // Separate canonical read after ACK, never fabricate accepted state.
            read();return true;
        }else if(kind=="arMixNamedProfileFileResult"){
            const bool ok=v.getProperty("ok",{})==juce::var(true);
            message=!ok?v.getProperty("error",{}).toString():v.getProperty("cancelled",{})==juce::var(true)?"File cancelled":"Profile exported";
            if(ok&&v.getProperty("profile",{}).isObject()&&sameLease(previous)){
                preview=v.getProperty("profile",{});previewLease=previous;
                message="Profile preview: "+juce::String(preview.getProperty("entries",{}).size())+" presets · confirm import";
            }
        }
        sync();return true;
    }
    void resized()override{
        auto a=getLocalBounds().reduced(14,0);
        auto t=a.removeFromTop(32);input.setBounds(t.removeFromLeft(90).reduced(2,0));output.setBounds(t.removeFromLeft(90).reduced(2,0));refresh.setBounds(t.removeFromRight(90).reduced(2,0));
        a.removeFromTop(22);t=a.removeFromTop(UtilityMetrics::field);presets.setBounds(t.removeFromLeft(t.getWidth()/2).reduced(2,0));name.setBounds(t.reduced(2,0));
        a.removeFromTop(23);t=a.removeFromTop(UtilityMetrics::field);format.setBounds(t.removeFromLeft(96).reduced(2,0));left.setBounds(t.removeFromLeft(t.getWidth()/2).reduced(2,0));right.setBounds(t.reduced(2,0));
        a.removeFromTop(6);t=a.removeFromTop(UtilityMetrics::action);save.setBounds(t.removeFromLeft(t.getWidth()/2).reduced(2,0));remove.setBounds(t.reduced(2,0));
        a.removeFromTop(24);t=a.removeFromTop(UtilityMetrics::field);openFile.setBounds(t.removeFromLeft(t.getWidth()/3).reduced(2,0));exportFile.setBounds(t.removeFromLeft(t.getWidth()/2).reduced(2,0));importFile.setBounds(t.reduced(2,0));
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff303539));if(artwork)artwork->drawUtilityMetal(g,getLocalBounds(),true);g.setFont(juce::FontOptions(11.f));g.setColour(juce::Colour(0xffa8bbc3));
        g.drawText("PRESET / NAME",16,32,getWidth()-32,22,juce::Justification::centredLeft,true);
        g.drawText("FORMAT / VERIFIED LEFT / RIGHT",16,88,getWidth()-32,23,juce::Justification::centredLeft,true);
        g.drawText("PROFILE FILE (.ario) · metadata only",16,185,getWidth()-32,24,juce::Justification::centredLeft,true);
        g.setColour(juce::Colour(0xffd6b77b));g.drawFittedText(message,16,245,getWidth()-32,39,juce::Justification::centredLeft,3);
        g.setColour(juce::Colour(0xffadc2c8));g.drawFittedText("No routing or output arming is performed by preset management.",16,282,getWidth()-32,34,juce::Justification::centredLeft,2);
    }
private:
    const HardwareArtwork* artwork=nullptr;
    juce::TextButton input{"INPUTS"},output{"OUTPUTS"},save{"SAVE"},remove{"REMOVE"},openFile{"OPEN .ario"},exportFile{"EXPORT .ario"},importFile{"CONFIRM IMPORT"},refresh{"REFRESH"};
    juce::ComboBox presets,format,left,right;juce::TextEditor name;
    juce::var active,store,preview,previewLease,request;
    juce::String pending,message;bool out=false;
    std::vector<juce::var> rows;std::vector<int> pins;juce::StringArray labels;
    juce::var lease(const juce::String& action,const juce::String& op,const juce::String& id)const{return namedPresetRequest(active,store,out,action,op,id,false);}
    bool sameLease(const juce::var& q)const{
        auto current=lease("audioNamedPatchEdit","SAVE",{});if(!current.isObject())return false;
        for(const auto* k:{"backend","captureDevice","playbackDevice","side","deviceGeneration","revision"})if(q.getProperty(k,{})!=current.getProperty(k,{}))return false;
        return true;
    }
    void send(const juce::var& q){
        if(busy()||!dispatch||!q.isObject())return;
        auto actual=q.clone();auto* data=actual.getDynamicObject();
        if(!data)return;
        if(actual.getProperty("requestId",{}).toString().isEmpty())
            data->setProperty("requestId",(actual.getProperty("action",{})==juce::var("audioNamedProfileFile")?"io-file-":"io-preset-")+juce::Uuid().toDashedString());
        pending=actual.getProperty("requestId",{}).toString();request=actual;sync();auto cb=dispatch;cb(actual);
    }
    void file(const char* op){preview=juce::var{};previewLease=juce::var{};auto q=lease("audioNamedProfileFile",op,{});if(q.isObject())send(q);}
    void side(bool value){if(busy()||out==value)return;out=value;preview=juce::var{};previewLease=juce::var{};message.clear();panelTab(input,!out);panelTab(output,out);rebuild();}
    juce::var selected()const{const int i=presets.getSelectedId()-2;return i>=0&&std::size_t(i)<rows.size()?rows[std::size_t(i)]:juce::var{};}
    int pin(const juce::ComboBox& c)const{const int i=c.getSelectedId()-2;return i>=0&&std::size_t(i)<pins.size()?pins[std::size_t(i)]:-1;}
    juce::String pinName(const juce::ComboBox& c)const{const int i=c.getSelectedId()-2;return i>=0&&i<labels.size()?labels[i]:juce::String{};}
    juce::var editRequest(const char* op)const{
        auto row=selected();auto q=lease("audioNamedPatchEdit",op,row.getProperty("id","").toString());
        if(!q.isObject())return {};
        if(juce::String(op)=="REMOVE")return row.isObject()?q:juce::var{};
        const bool stereo=format.getSelectedId()==2;
        const auto l=pin(left),rr=stereo?pin(right):-1;
        const auto nm=name.getText().trim();
        if(nm.isEmpty()||l<0||(stereo&&(rr<0||l==rr))||(out&&(!stereo||l%2!=0||rr!=l+1)))return {};
        if(out){
            const auto main=active.getProperty("mainOutputs",{}),monitor=active.getProperty("monitorOutputs",{});
            if(!main.isArray()||main.size()!=2||!monitor.isArray()||main.getArray()->contains(juce::var(l))||
               main.getArray()->contains(juce::var(rr))||monitor.getArray()->contains(juce::var(l))||monitor.getArray()->contains(juce::var(rr)))return {};
        }
        auto* p=q.getDynamicObject();p->setProperty("name",nm);p->setProperty("mode",stereo?"STEREO":"MONO");p->setProperty("left",l);p->setProperty("right",rr);
        p->setProperty("leftName",pinName(left));p->setProperty("rightName",stereo?pinName(right):juce::String{});return q;
    }
    void rebuild(){
        rows.clear();pins.clear();labels.clear();
        for(auto* c:{&presets,&format,&left,&right})c->clear(juce::dontSendNotification);
        presets.addItem("New preset",1);presets.setSelectedId(1,juce::dontSendNotification);
        const auto entries=store.getProperty("entries",{});
        if(auto* list=entries.getArray())for(const auto& e:*list)if(e.getProperty("side",{})==juce::var(out?"output":"input")){
            rows.push_back(e);presets.addItem(e.getProperty("name",{}).toString()+(e.getProperty("available",{})==juce::var(true)?"":" · UNAVAILABLE"),int(rows.size())+1);
        }
        if(!out)format.addItem("Mono",1);format.addItem("Stereo",2);
        left.addItem("Unselected",1);right.addItem("Unselected",1);
        const auto names=active.getProperty(out?"outputNames":"inputNames",{}),enabled=active.getProperty(out?"enabledOutputs":"enabledInputs",{});
        if(names.isArray()&&enabled.isArray())for(int i=0;i<juce::jmin(64,names.size());++i)
            if(names[i].isString()&&names[i].toString().isNotEmpty()&&enabled.getArray()->contains(juce::var(i))){
                pins.push_back(i);labels.add(names[i].toString());const auto title=juce::String(i+1)+" · "+names[i].toString();
                left.addItem(title,int(pins.size())+1);right.addItem(title,int(pins.size())+1);
            }
        loadSelected();sync();
    }
    void loadSelected(){
        const auto e=selected();name.setText(e.getProperty("name",{}).toString(),false);
        format.setSelectedId(out||e.getProperty("mode",{})==juce::var("STEREO")?2:1,juce::dontSendNotification);
        left.setSelectedId(1,juce::dontSendNotification);right.setSelectedId(1,juce::dontSendNotification);
        for(std::size_t i=0;i<pins.size();++i){
            if(e.getProperty("left",{})==juce::var(pins[i])&&e.getProperty("leftName",{})==labels[int(i)])left.setSelectedId(int(i)+2,juce::dontSendNotification);
            if(e.getProperty("right",{})==juce::var(pins[i])&&e.getProperty("rightName",{})==labels[int(i)])right.setSelectedId(int(i)+2,juce::dontSendNotification);
        }
    }
    void sync(){
        const bool ready=!busy()&&lease("audioNamedPatchEdit","SAVE",{}).isObject();
        for(auto* c:{&presets,&left})c->setEnabled(ready);
        name.setEnabled(ready);format.setEnabled(ready&&!out);right.setEnabled(ready&&format.getSelectedId()==2);
        input.setEnabled(!busy());output.setEnabled(!busy());refresh.setEnabled(!busy());
        save.setEnabled(ready&&editRequest("SAVE").isObject());remove.setEnabled(ready&&selected().isObject());
        openFile.setEnabled(ready);exportFile.setEnabled(ready&&!rows.empty());importFile.setEnabled(ready&&preview.isObject()&&sameLease(previewLease));
        repaint();if(onBusyChanged)onBusyChanged();
    }
};
}
