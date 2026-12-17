// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePanelLook.h"
#include "NativeSvgMenu.h"
#include <functional>
#include <utility>

namespace armix::native_mixer {
// One presentation of the existing WASAPI secondary owner. Endpoint choice
// is an edit, never an audio operation; the accepted snapshot owns status.
class NativeSecondaryOutputPanel final:public juce::Component{
public:
    std::function<void(juce::var)> dispatch;
    NativeSecondaryOutputPanel(){
        addAndMakeVisible(endpoints);
        endpoints.setTextWhenNothingSelected("Select Windows playback device...");
        endpoints.setComponentID("audio.io.secondary.endpoint");
        for(auto* b:{&enable,&disconnect,&refresh}){panelUtilityAction(*b);addAndMakeVisible(*b);}
        endpoints.onChange=[this]{sync();};
        enable.setComponentID("audio.io.secondary.enable");
        enable.onClick=[this]{if(canEnable())send(ready?"secondaryOutputArm":"secondaryOutputEnable",ready?accepted:endpointNames[endpoints.getSelectedItemIndex()]);};
        disconnect.onClick=[this]{if(canDisconnect())send("secondaryOutputStop",{});};
        refresh.onClick=[this]{read(true);};
        sync();
    }
    void observe(const juce::var& s){
        auto newScope=s.getProperty("device",{}).getProperty("epoch",{}).toString()+"/"+s.getProperty("workspaceGeneration",{}).toString();
        const bool changed=scope!=newScope;
        if(changed){
            scope=std::move(newScope);token.clear();readId.clear();pending={};endpoints.clear(juce::dontSendNotification);
            message.clear();quickAnchor=nullptr;endpointNames.clear();sharedExt.clear();sharedDlms.clear();
        }
        accepted=s.getProperty("secondaryOutputName",{}).toString();
        standby=s.getProperty("standbyOutputName",{}).toString();
        standbySupported=s.getProperty("standbyOutputSupported",{})==juce::var(true);
        ready=s.getProperty("secondaryMainReady",{})==juce::var(true);
        armed=s.getProperty("physicalBusSecondaryArmed",{})==juce::var(true);
        recovering=s.getProperty("secondaryOutputRecovering",{})==juce::var(true);
        recoveryName=s.getProperty("secondaryOutputRecoveryName",{}).toString();
        fault=s.getProperty("secondaryOutputFault",{})==juce::var(true);
        offered=s.getProperty("nativeSecondaryAvailable",{})==juce::var(true);
        settle();
        const auto label=recovering?juce::String("Reconnecting"):fault?juce::String("Needs attention"):
            ready?(armed?juce::String("Enabled"):juce::String("Muted")):juce::String("Disconnected");
        const auto backupStatus=s.getProperty("standbyOutputStatus",{}).toString();
        const auto text=backupStatus.isNotEmpty()?"MAIN BACKUP  |  "+backupStatus+"  |  "+standby:
            "STREAM / MAIN MON  |  "+label+(accepted.isNotEmpty()?"  |  "+accepted:juce::String{});
        if(text!=status){status=text;repaint();}
        sync();
        if(changed&&isShowing())read();
    }
    void pickFromStrip(juce::Component& anchor,juce::Rectangle<int> bounds){
        if(!dispatch)return;
        quickAnchor=&anchor;quickBounds=bounds;
        if(readId.isNotEmpty()||suspended||pending.id.isNotEmpty()){showQuickMenu();return;}
        read();
    }
    void read(bool force=false){
        if(!dispatch||readId.isNotEmpty()||pending.id.isNotEmpty())return;
        const auto id="svg-mon-i-"+juce::Uuid().toDashedString();readId=id;token.clear();message.clear();sync();repaint();
        auto q=std::make_unique<juce::DynamicObject>();
        q->setProperty("action","secondaryOutputInventory");q->setProperty("requestId",id);q->setProperty("force",force);
        auto safe=juce::Component::SafePointer<NativeSecondaryOutputPanel>(this);
        juce::Timer::callAfterDelay(8000,[safe,id]{if(safe&&safe->readId==id){
            safe->readId.clear();safe->message="Playback devices unavailable. Try again.";safe->sync();safe->repaint();safe->showQuickMenu();
        }});
        dispatch(juce::var(q.release()));
    }
    void inventory(const juce::var& value){
        if(readId.isEmpty()||value.getProperty("requestId",{})!=juce::var(readId))return;
        const auto id=std::exchange(readId,juce::String{});
        const auto selected=endpointNames[endpoints.getSelectedItemIndex()];
        message=value.getProperty("error",{}).toString();
        saved=value.getProperty("hasSavedOutput",{})==juce::var(true);
        if(message.isEmpty()){
            const auto outputs=value.getProperty("outputs",{});
            if(const auto* list=outputs.getArray()){
                // Erase prior names only after a valid inventory response.
                endpointNames.clear();sharedExt.clear();sharedDlms.clear();
                endpoints.clear(juce::dontSendNotification);
                const auto sum=value.getProperty("sharedExtOutputs",{});
                if(const auto* options=sum.getArray())for(const auto& item:*options)
                    if(item.isString())sharedExt.addIfNotAlreadyThere(item.toString());
                const auto protectedOutputs=value.getProperty("sharedDlmsOutputs",{});
                if(const auto* options=protectedOutputs.getArray())for(const auto& item:*options)
                    if(item.isString())sharedDlms.addIfNotAlreadyThere(item.toString());
                for(const auto& item:*list)
                    if(item.isString()&&item.toString().isNotEmpty()&&item.toString().length()<=240)
                        endpointNames.addIfNotAlreadyThere(item.toString());
                for(int i=0;i<endpointNames.size();++i)
                    endpoints.addItem(displayName(endpointNames[i]),i+1);
                if(endpointNames.contains(selected))endpoints.setSelectedId(endpointNames.indexOf(selected)+1,juce::dontSendNotification);
                token=id;
            }
        }
        sync();repaint();showQuickMenu();
    }
    void ack(const juce::var& value){
        if(pending.id.isEmpty()||value.getProperty("requestId",{})!=juce::var(pending.id)||
           value.getProperty("action",{})!=juce::var(pending.action))return;
        if(value.getProperty("ok",{})!=juce::var(true)){
            message=value.getProperty("error",{}).toString();pending={};
        }else {
            pending.acked=true;
            if(value.getProperty("preferenceSaved",{})==juce::var(false))message="Output changed, but the startup preference was not saved.";
            settle();
        }
        sync();repaint();
    }
    void setSuspended(bool b){if(b!=suspended){suspended=b;sync();}}
    void resized()override{
        auto a=getLocalBounds();a.removeFromTop(24);
        endpoints.setBounds(a.removeFromTop(UtilityMetrics::field));a.removeFromTop(5);
        auto row=a.removeFromTop(UtilityMetrics::action);
        enable.setBounds(row.removeFromLeft(106));row.removeFromLeft(6);
        disconnect.setBounds(row.removeFromLeft(86));row.removeFromLeft(6);
        refresh.setBounds(row.removeFromLeft(67));
    }
    void paint(juce::Graphics& g)override{
        g.setColour(juce::Colour(0xffa4c4d0));g.setFont(juce::FontOptions(12.f));
        g.drawText(status,0,0,getWidth(),23,juce::Justification::centredLeft,true);
        auto text=message;
        if(text.isEmpty())text=pending.id.isNotEmpty()?"Waiting for engine readback.":
            readId.isNotEmpty()?"Reading Windows playback devices...":"Engine status only. Listening in the receiving app is not verified.";
        g.drawText(text,0,96,getWidth(),19,juce::Justification::centredLeft,true);
    }
private:
    juce::ComboBox endpoints;
    juce::StringArray endpointNames,sharedExt,sharedDlms;
    juce::String displayName(const juce::String& name)const{
        if(sharedDlms.contains(name))return name+"  |  VIA DLMS";
        return sharedExt.contains(name)?name+"  |  SUM EXT":name;
    }
    juce::TextButton enable{"Enable output"},disconnect{"Disconnect"},refresh{"Refresh"};
    juce::String scope,readId,token,status{"STREAM / MAIN MON"},accepted,standby,message,recoveryName;
    bool ready=false,armed=false,recovering=false,fault=false,offered=false,saved=false,suspended=false,standbySupported=false;
    juce::Component::SafePointer<juce::Component> quickAnchor;
    juce::Rectangle<int> quickBounds;
    void showQuickMenu(){
        const auto anchor=std::exchange(quickAnchor,juce::Component::SafePointer<juce::Component>{});
        if(!anchor||!anchor->isShowing())return;
        auto menu=makeStripRouteSvgMenu();
        juce::StringArray names;
        const bool canChoose=offered&&!suspended&&pending.id.isEmpty()&&readId.isEmpty()&&token.isNotEmpty();
        menu.addItem(1,"None",offered&&canDisconnect(),!ready&&!saved);
        if(!canChoose&&!endpointNames.isEmpty())menu.addSectionHeader("Last known devices · waiting for audio I/O");
        const auto selected=accepted.isNotEmpty()?accepted:recoveryName;
        const auto statusSuffix=[&]{
            return ready?(armed?" (in use)":" (muted)"):recovering?" (reconnecting)":" (not connected)";
        };
        if(selected.isNotEmpty()&&!endpointNames.contains(selected)){
            menu.addSectionHeader("Current MON device");
            menu.addItem(9999,displayName(selected)+statusSuffix(),false,ready);
        }
        for(int i=0;i<endpointNames.size();++i){
            const auto name=endpointNames[i];
            names.add(name);
            const bool current=name==selected;
            menu.addItem(i+2,displayName(name)+(current?statusSuffix():""),canChoose&&!(current&&ready&&armed),current&&ready);
        }
        if(names.isEmpty()&&selected.isEmpty())menu.addItem(2,message.isNotEmpty()?message:
            canChoose?"No separate playback device available":"Waiting for playback devices",false);
        constexpr int backupNone=10000,backupBase=10001;
        juce::PopupMenu backup;
        backup.addItem(backupNone,"No backup output",standby.isNotEmpty(),standby.isEmpty());
        juce::StringArray backups;
        if(canChoose)for(const auto& name:names){
            if(sharedExt.contains(name)||sharedDlms.contains(name))continue;
            backups.add(name);
            backup.addItem(backupBase+backups.size()-1,name,true,standby==name);
        }
        if(standbySupported)menu.addSubMenu(standby.isEmpty()?"MAIN backup on device loss":
            "MAIN backup: "+standby,backup,standby.isNotEmpty()||!backups.isEmpty());
        auto safe=juce::Component::SafePointer<NativeSecondaryOutputPanel>(this);
        const auto expectedScope=scope,expectedToken=token;
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(anchor.getComponent())
            .withTargetScreenArea(quickBounds).withMinimumWidth(quickBounds.getWidth()),
            [safe,anchor,names,backups,expectedScope,expectedToken,canChoose](int n){
                if(!safe||!anchor||!anchor->isShowing()||safe->scope!=expectedScope||safe->suspended||
                   safe->pending.id.isNotEmpty())return;
                if(n==backupNone&&safe->standbySupported){safe->send("standbyOutputSelect",{});return;}
                if(safe->standbySupported&&n>=backupBase&&n<backupBase+backups.size()&&safe->token==expectedToken&&canChoose){
                    safe->send("standbyOutputSelect",backups[n-backupBase]);return;
                }
                if(!safe->offered)return;
                if(n==1&&safe->canDisconnect())safe->send("secondaryOutputStop",{});
                if(canChoose&&n>=2&&n<=names.size()+1&&safe->token==expectedToken)
                    safe->send("secondaryOutputEnable",names[n-2]);
            });
    }
    struct Pending{juce::String id,action,name;bool acked=false;};
    Pending pending;
    bool canEnable()const{return offered&&!suspended&&!armed&&!recovering&&!fault&&pending.id.isEmpty()&&
        (ready?accepted.isNotEmpty():token.isNotEmpty()&&endpoints.getSelectedId()>0);}
    bool canDisconnect()const{return !suspended&&pending.id.isEmpty()&&(ready||recovering||fault||accepted.isNotEmpty()||saved);}
    void sync(){
        endpoints.setEnabled(!suspended&&!ready&&!recovering&&pending.id.isEmpty()&&token.isNotEmpty()&&endpoints.getNumItems()>0);
        enable.setEnabled(canEnable());disconnect.setEnabled(canDisconnect());refresh.setEnabled(readId.isEmpty()&&pending.id.isEmpty());
    }
    void settle(){
        if(!pending.acked)return;
        if(pending.action=="standbyOutputSelect"){
            if(standby!=pending.name)return;
        }else if(pending.action=="secondaryOutputEnable"||pending.action=="secondaryOutputArm"){
            if(!fault&&(!ready||!armed||accepted!=pending.name))return;
            if(fault)message="Playback output needs attention. Disconnect before retrying.";
            else saved=true;
        }else{
            if(ready||armed||recovering||fault||accepted.isNotEmpty())return;
            saved=false;endpoints.setSelectedId(0,juce::dontSendNotification);
        }
        pending={};repaint();
    }
    void send(const char* action,const juce::String& name){
        if(!dispatch)return;
        const auto id="svg-mon-o-"+juce::Uuid().toDashedString();
        pending={id,action,name,false};message.clear();sync();repaint();
        auto q=std::make_unique<juce::DynamicObject>();q->setProperty("action",action);q->setProperty("requestId",id);
        if(pending.action=="standbyOutputSelect"){
            q->setProperty("value",name);
            q->setProperty("disable",name.isEmpty());
            q->setProperty("inventoryId",token);
            q->setProperty("expectedScope",scope);
        }else if(pending.action=="secondaryOutputArm"){
            q->setProperty("value",true);q->setProperty("expectedEndpoint",name);q->setProperty("expectedScope",scope);
        }else if(name.isNotEmpty()){
            q->setProperty("value",name);q->setProperty("inventoryId",token);q->setProperty("expectedScope",scope);
            if(sharedExt.contains(name)||sharedDlms.contains(name))q->setProperty("allowExtSum",true);
        }
        auto safe=juce::Component::SafePointer<NativeSecondaryOutputPanel>(this);
        juce::Timer::callAfterDelay(10000,[safe,id]{if(safe&&safe->pending.id==id){
            safe->pending={};safe->token.clear();safe->message="Output confirmation timed out. Refresh before another change.";safe->sync();safe->repaint();
        }});
        dispatch(juce::var(q.release()));
    }
};
}
