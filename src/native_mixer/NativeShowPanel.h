// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerHardwareArtwork.h"
#include "NativePanelLook.h"
#include "../ArSonFloatingCloseButton.h"
#include <algorithm>
#include <optional>

namespace armix::native_mixer {
enum class ShowAction { browse, save, version, recall, recover };
inline const char* showCommand(ShowAction action) noexcept {
    switch(action){
        case ShowAction::browse:return "routingDryShowList";
        case ShowAction::recall:return "routingDryShowRecall";
        case ShowAction::recover:return "routingDryShowRecover";
        default:return "routingDryShowSave";
    }
}
inline const char* showReceipt(ShowAction action) noexcept {
    switch(action){
        case ShowAction::browse:return "arMixNativeShowListAck";
        case ShowAction::recall:return "arMixNativeShowRecallAck";
        case ShowAction::recover:return "arMixNativeShowRecoverAck";
        default:return "arMixNativeShowSaveAck";
    }
}

class NativeShowPanel final : public juce::Component,private juce::Timer {
    struct Entry { juce::String id,name;bool recovery=false,previous=false; };
    struct Request { ShowAction action;juce::String id; };
public:
    explicit NativeShowPanel(const HardwareArtwork& art):artwork(art){
        setOpaque(true);setLookAndFeel(&look);
        for(auto* b:actions()){panelUtilityAction(*b);addAndMakeVisible(*b);}
        browse.setComponentID("show.browse");save.setComponentID("show.save");
        version.setComponentID("show.version");recall.setComponentID("show.recall");recover.setComponentID("show.recover");
        choices.setComponentID("show.choices");choices.setTitle("Saved Show");
        choices.setTextWhenNothingSelected("Choose a verified Show");
        addAndMakeVisible(choices);addAndMakeVisible(close);
        choices.onChange=[this]{updateButtons();};
        close.setComponentID("show.close");
        close.onClick=[this]{hide();};
        browse.onClick=[this]{begin(ShowAction::browse);};
        save.onClick=[this]{begin(ShowAction::save);};
        version.onClick=[this]{begin(ShowAction::version);};
        recall.onClick=[this]{begin(ShowAction::recall);};
        recover.onClick=[this]{begin(ShowAction::recover);};
        updateButtons();
    }
    ~NativeShowPanel()override{stopTimer();setLookAndFeel(nullptr);}
    std::function<void(juce::var)> dispatch;
    void observe(const juce::var& snapshot){
        const bool known=snapshot.getProperty("nativeShowBusy",{}).isBool()&&
            snapshot.getProperty("nativeShowOutputsDisarmed",{}).isBool();
        const bool busy=known&&snapshot.getProperty("nativeShowBusy",{})==juce::var(true);
        const bool muted=known&&snapshot.getProperty("nativeShowOutputsDisarmed",{})==juce::var(true);
        const bool wasFresh=lastSnapshot&&now()-*lastSnapshot<=2500;
        if(known)lastSnapshot=now();else lastSnapshot.reset();
        if(workerBusy!=busy||outputsDisarmed!=muted||wasKnown!=known||(known&&!wasFresh)){
            workerBusy=busy;outputsDisarmed=muted;wasKnown=known;updateButtons();repaint();
        }
    }
    void open(){
        setVisible(true);toFront(false);updateButtons();
        if(!listed)begin(ShowAction::browse);
    }
    void setRibbonSaveFace(juce::Button& face){ribbonSave=&face;updateButtons();}
    void saveFromRibbon(){
        if(!can(ShowAction::save)){updateButtons();return;}
        // Show feedback without starting a separate browse or a second writer.
        setVisible(true);toFront(false);begin(ShowAction::save);
    }
    void hide(){setVisible(false);} // Does not cancel or replay a worker task.
    bool receive(const juce::String& event,const juce::var& ack){
        if(!pending||event!=showReceipt(pending->action)||
           ack.getProperty("requestId",{})!=juce::var(pending->id)||
           !ack.getProperty("ok",{}).isBool())return false;
        const auto completed=pending->action;pending.reset();stopTimer();
        if(ack.getProperty("ok",{})==juce::var(false)){
            status=ack.getProperty("error","Show operation was rejected").toString();
            if(completed==ShowAction::browse)verifiedList=false;
        }else if(completed==ShowAction::browse){
            auto rows=ack.getProperty("items",{});
            if(!rows.isArray()){status="Invalid Show inventory. Refresh to verify.";verifiedList=false;}
            else{
                fillRows(*rows.getArray());listed=verifiedList=true;
                status=juce::String(entries.size())+" saved Shows";
            }
        }else if(completed==ShowAction::recall){
            status="Show restored. Verify routing before enabling output.";
        }else{
            // Re-read disk before making further row-based changes. An ACK
            // for recovery is not permission to recall or enable output.
            status=completed==ShowAction::recover?
                "Previous version restored on disk. Refresh, then recall explicitly.":
                "Show saved. Refresh the library to verify its latest version.";
            verifiedList=false;
        }
        updateButtons();repaint();return true;
    }
    bool keyPressed(const juce::KeyPress& key)override{
        if(key.getKeyCode()==juce::KeyPress::escapeKey){hide();return true;}
        return false;
    }
    void resized()override{
        auto r=getLocalBounds().reduced(14);
        close.setBounds(r.removeFromTop(32).removeFromRight(24).withSizeKeepingCentre(24,24));
        r.removeFromTop(8);auto row=r.removeFromTop(UtilityMetrics::field);
        browse.setBounds(row.removeFromRight(90));row.removeFromRight(8);choices.setBounds(row);
        r.removeFromTop(8);r.removeFromTop(44);auto buttons=r.removeFromTop(UtilityMetrics::action);
        const std::array<juce::TextButton*,4> commands{&save,&version,&recall,&recover};
        const int cell=buttons.getWidth()/4;
        for(auto* b:commands)b->setBounds(buttons.removeFromLeft(cell).reduced(3,0));
    }
    void paint(juce::Graphics& g)override{
        artwork.drawUtilityMetal(g,getLocalBounds());
        auto r=getLocalBounds().reduced(14);
        g.setColour(juce::Colour(0xffe2e9eb));g.setFont(juce::FontOptions(15.f,juce::Font::bold));
        g.drawText("STUDIO / VERIFIED SHOWS",r.removeFromTop(32).withTrimmedRight(24),juce::Justification::centredLeft,true);
        r.removeFromTop(8+UtilityMetrics::field+8+44+UtilityMetrics::action+8);
        artwork.drawUtilityMetal(g,r,true);
        g.setFont(juce::FontOptions(12.f));g.setColour(juce::Colour(0xffd3e1e4));
        g.drawFittedText(status,r.reduced(8,3),juce::Justification::centredLeft,2);
        auto hint=getLocalBounds().reduced(14).withTrimmedTop(82).withHeight(38);
        g.setColour(juce::Colour(0xffafc5cb));
        g.drawFittedText(outputsDisarmed?"Output disarmed. Show actions never enable it.":
            "Browse freely. Disarm physical outputs before saving or recalling a Show.",hint,juce::Justification::centredLeft,2);
    }
private:
    const HardwareArtwork& artwork;
    NativePanelLook look;
    juce::ComboBox choices;
    armix::ui::FloatingCloseButton close{"Close Show Library"};
    juce::TextButton browse{"Refresh"},save{"Save Show"},version{"New Version"},recall{"Recall"},recover{"Recover"};
    std::vector<Entry> entries;
    std::optional<Request> pending;
    std::optional<double> lastSnapshot;
    juce::Component::SafePointer<juce::Button> ribbonSave;
    bool workerBusy=false,outputsDisarmed=false,wasKnown=false,listed=false,verifiedList=false;
    juce::String status{"Browse saved Shows"};
    std::array<juce::TextButton*,5> actions(){return {&browse,&save,&version,&recall,&recover};}
    static double now(){return juce::Time::getMillisecondCounterHiRes();}
    const Entry* selected()const{
        const auto index=choices.getSelectedId()-1;
        return index>=0&&std::size_t(index)<entries.size()?&entries[std::size_t(index)]:nullptr;
    }
    bool can(ShowAction action)const{
        if(!dispatch||pending||workerBusy)return false;
        if(action==ShowAction::browse)return true;
        if(!lastSnapshot||now()-*lastSnapshot>2500||!outputsDisarmed)return false;
        if(action==ShowAction::save)return true; // New Show has no existing row to verify.
        if(!verifiedList)return false;
        const auto* row=selected();
        return row&&(action==ShowAction::recover?row->previous:!row->recovery);
    }
    void updateButtons(){
        const bool canSave=can(ShowAction::save);
        browse.setEnabled(can(ShowAction::browse));save.setEnabled(canSave);
        if(ribbonSave)ribbonSave->setEnabled(canSave);
        version.setEnabled(can(ShowAction::version));recall.setEnabled(can(ShowAction::recall));
        recover.setEnabled(can(ShowAction::recover));choices.setEnabled(!pending);
    }
    void begin(ShowAction action){
        if(!can(action)){updateButtons();return;}
        const auto id="svg-show-"+juce::Uuid().toString();
        auto q=std::make_unique<juce::DynamicObject>();
        q->setProperty("action",showCommand(action));q->setProperty("requestId",id);
        if(action!=ShowAction::browse&&action!=ShowAction::save)q->setProperty("value",selected()->id);
        pending=Request{action,id};
        status=action==ShowAction::browse?"Reading saved Shows...":"Show operation in progress...";
        updateButtons();repaint();startTimer(action==ShowAction::browse?15000:30000);
        dispatch(juce::var(q.release()));
    }
    void timerCallback()override{
        stopTimer();if(!pending)return;
        pending.reset();verifiedList=false;
        status="Confirmation not received. Refresh to verify before trying again.";
        updateButtons();repaint(); // Never replay a mutation on timeout.
    }
    void fillRows(const juce::Array<juce::var>& rows){
        const auto id=selected()?selected()->id:juce::String{};
        entries.clear();choices.clear(juce::dontSendNotification);int keep=0;
        for(int i=0;i<juce::jmin(64,rows.size());++i){
            const auto& r=rows.getReference(i);const auto key=r.getProperty("id",{}).toString();
            if(key.length()!=36||juce::Uuid(key).toDashedString().toLowerCase()!=key||
               std::any_of(entries.begin(),entries.end(),[&](const auto& e){return e.id==key;}))continue;
            entries.push_back({key,r.getProperty("name","Saved Show").toString().substring(0,120),
                r.getProperty("needsRecovery",{})==juce::var(true),r.getProperty("hasPrevious",{})==juce::var(true)});
            const auto& e=entries.back();const int index=int(entries.size());
            choices.addItem(e.name+(e.recovery?" · Recovery available":""),index);
            if(id==key)keep=index;
        }
        choices.setSelectedId(keep,juce::dontSendNotification);
    }
};
}
