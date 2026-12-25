// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerHardwareArtwork.h"
#include "NativePanelLook.h"
#include "RemoteFxParameterReadback.h"
#include <cmath>
#include <functional>
#include <set>
#include <vector>

namespace armix::native_mixer {
struct RemoteRosterRow {
    std::uint64_t channel=0;
    juce::String name,role;
    bool stereo=false;
    float inputGain=0;
    bool polarity=false;
    bool canRename=false,canDelete=false,canGain=false,canPolarity=false,canStereo=false;
};
struct RemoteRosterView {
    std::uint64_t session=0,revision=0,fence=0;
    bool live=false,canCreate=false;
    std::vector<RemoteRosterRow> rows;
    std::vector<juce::String> createRoles;
};
struct RemoteRosterCommand {
    enum Kind {createChannel,renameChannel,deleteChannel,inputGain,polarity,setStereo};
    Kind kind=createChannel;
    std::uint64_t channel=0;
    juce::String name,role;
    bool stereo=false;
    float gainDb=0;
    bool reversed=false;
};

// Stable channel identity, actual accepted roster and bounded target-local
// requests. Neither the selected item nor a local draft mutates the host.
class NativeRemoteRosterPanel final:public juce::Component,private juce::ListBoxModel {
    using Kind=RemoteRosterCommand::Kind;
public:
    explicit NativeRemoteRosterPanel(const HardwareArtwork& a):art(a),list("Channels",this){
        setOpaque(true);setLookAndFeel(&look);
        list.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff10191e));list.setRowHeight(36);addAndMakeVisible(list);
        for(auto* b:{&rename,&remove,&create,&reverse,&stereo}){panelRibbonGlass(*b);addAndMakeVisible(*b);}
        panelDanger(remove);panelPrimary(create);
        panelCenteredSearch(name);name.setTextToShowWhenEmpty("Channel name",juce::Colour(0xff80969f));name.setTitle("Channel name");
        addAndMakeVisible(name);
        rename.onClick=[this]{submitRename();};name.onReturnKey=[this]{submitRename();};
        name.onTextChange=[this]{if(!binding){nameDirty=true;updateButtons();}};
        remove.onClick=[this]{
            if(auto* row=selected()){RemoteRosterCommand c;c.kind=Kind::deleteChannel;c.channel=row->channel;send(c);}
        };
        create.onClick=[this]{openCreate();};
        reverse.onClick=[this]{
            if(auto* row=selected()){RemoteRosterCommand c;c.kind=Kind::polarity;c.channel=row->channel;c.reversed=!row->polarity;send(c);}
        };
        stereo.onClick=[this]{if(auto* row=selected()){RemoteRosterCommand c;c.kind=Kind::setStereo;c.channel=row->channel;c.stereo=!row->stereo;send(c);}};
        gain.setSliderStyle(juce::Slider::LinearHorizontal);gain.setTextBoxStyle(juce::Slider::TextBoxRight,true,68,26);
        gain.setTextValueSuffix(" dB");gain.setRange(-24.,24.,.1);gain.setScrollWheelEnabled(false);gain.setTitle("Input gain");
        gain.onDragStart=[this]{dragging=true;};
        gain.onDragEnd=[this]{if(dragging){dragging=false;submitGain();}};
        gain.onValueChange=[this]{if(!dragging&&!binding)submitGain();};
        addAndMakeVisible(gain);setSize(580,480);update(true);
    }
    ~NativeRemoteRosterPanel()override{list.setModel(nullptr);setLookAndFeel(nullptr);}
    std::function<std::uint64_t(const RemoteRosterCommand&)> onControl;
    void observe(RemoteRosterView incoming){
        if(!incoming.session||!incoming.revision||incoming.session<view.session||
           (incoming.session==view.session&&incoming.revision<=view.revision))return;
        const auto newSession=incoming.session!=view.session;
        if(newSession){gate.select(incoming.session);selectedId=0;nameDirty=false;}
        if(!gate.observe(incoming.session,incoming.revision,incoming.live))return;
        if(!incoming.live){
            view.live=false;view.session=incoming.session;view.revision=incoming.revision;
            if(newSession){view.rows.clear();list.updateContent();}
            notice="Disconnected / Terputus";reset();update(false);return;
        }
        if(!valid(incoming)){view.live=false;notice="Waiting for valid channel list";update(false);return;}
        const auto structural=changed(incoming);
        const auto oldIndex=indexFor(selectedId);
        view=std::move(incoming);
        auto current=indexFor(selectedId);
        if(current<0&&!view.rows.empty()){
            current=std::clamp(oldIndex,0,int(view.rows.size())-1);
            selectedId=view.rows[std::size_t(current)].channel;nameDirty=false;dragging=false;
        }
        if(view.rows.empty())selectedId=0;
        if(gate.count()==0)notice.clear();
        update(structural);
    }
    void ack(std::uint64_t ticket,bool accepted,std::uint64_t minRevision=0){
        if(!gate.ack(ticket,minRevision))return;
        notice=accepted?"":"Change not accepted; updating";
        update(false);
    }
    void reset(){dragging=false;if(auto* r=selected())gain.setValue(r->inputGain,juce::dontSendNotification);}
    void paint(juce::Graphics& g)override{
        art.drawConsoleChassis(g,getLocalBounds());
        auto header=getLocalBounds().removeFromTop(42);art.drawRackPlate(g,header);
        g.setColour(juce::Colour(0xffedf7fa));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(16.f,true));
        g.drawText("Channels",header.reduced(12,0),juce::Justification::centredLeft);
        auto right=getLocalBounds().withTrimmedLeft(std::min(230,getWidth()/2)).withTrimmedTop(84).reduced(14,0);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f,true));
        g.drawFittedText(selected()?selected()->role+" / "+(selected()->stereo?"Stereo":"Mono"):"Select a channel",
                         right.removeFromTop(28),juce::Justification::centredLeft,1);
        g.drawText("Name",right.removeFromTop(20),juce::Justification::centredLeft);
        right.removeFromTop(35);
        if(auto* row=selected();row&&row->canGain)g.drawText("Input gain",right.removeFromTop(20),juce::Justification::centredLeft);
        auto footer=getLocalBounds().removeFromBottom(36).reduced(12,0);
        g.setColour(juce::Colour(gate.count()?0xffefbd77:0xffb8cad3));
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));
        g.drawFittedText(notice.isNotEmpty()?notice:gate.count()?"Waiting for mixer confirmation":"Remote mixer channels only",footer,juce::Justification::centred,2);
    }
    void resized()override{
        auto r=getLocalBounds().withTrimmedTop(42).withTrimmedBottom(36).reduced(8,0);
        auto left=r.removeFromLeft(std::min(214,getWidth()/2-12));
        create.setBounds(left.removeFromTop(39).reduced(2,4));list.setBounds(left);
        r.removeFromTop(42);r=r.reduced(6,0);r.removeFromTop(48);
        auto nameRow=r.removeFromTop(35);rename.setBounds(nameRow.removeFromRight(80).reduced(2,2));name.setBounds(nameRow.reduced(2,2));
        r.removeFromTop(20);gain.setBounds(r.removeFromTop(40).reduced(2,0));
        auto controls=r.removeFromTop(38);reverse.setBounds(controls.removeFromLeft(128).reduced(2,3));stereo.setBounds(controls.removeFromLeft(128).reduced(2,3));
        remove.setBounds(r.removeFromBottom(38).removeFromRight(128).reduced(2,3));
    }
private:
    static bool valid(const RemoteRosterView& v){
        if(v.rows.size()>1024||v.createRoles.size()>16)return false;
        std::set<std::uint64_t> ids;
        for(const auto& row:v.rows)if(!row.channel||!ids.insert(row.channel).second||!std::isfinite(row.inputGain))return false;
        return true;
    }
    static juce::String kindName(Kind kind){
        switch(kind){
            case Kind::createChannel:return "create";
            case Kind::renameChannel:return "rename";
            case Kind::deleteChannel:return "delete";
            case Kind::inputGain:return "gain";
            case Kind::polarity:return "polarity";case Kind::setStereo:return "stereo";
        }return {};
    }
    remote_parameter::Target key(std::uint64_t channel,Kind kind)const{
        // Local-only sentinel for globally scoped channel creation. Never
        // sent as a ChannelId to the host.
        return {channel?channel:1,channel?"roster":"create",kindName(kind).toStdString()};
    }
    bool usable(std::uint64_t ch,Kind k)const{return view.live&&view.fence&&gate.canWrite(key(ch,k));}
    bool changed(const RemoteRosterView& s)const{
        if(s.rows.size()!=view.rows.size())return true;
        for(std::size_t i=0;i<s.rows.size();++i)if(s.rows[i].channel!=view.rows[i].channel)return true;
        return false;
    }
    int indexFor(std::uint64_t id)const{
        auto i=std::find_if(view.rows.begin(),view.rows.end(),[&](auto& r){return r.channel==id;});
        return i==view.rows.end()?-1:int(i-view.rows.begin());
    }
    const RemoteRosterRow* selected()const{
        const int i=indexFor(selectedId);return i<0?nullptr:&view.rows[std::size_t(i)];
    }
    bool send(const RemoteRosterCommand& command){
        if(!usable(command.channel,command.kind)||!onControl)return false;
        if(command.kind==Kind::createChannel){
            if(!view.canCreate||std::find(view.createRoles.begin(),view.createRoles.end(),command.role)==view.createRoles.end())return false;
        }else{
            const auto i=indexFor(command.channel);if(i<0)return false;
            const auto& r=view.rows[std::size_t(i)];
            switch(command.kind){
                case Kind::renameChannel:if(!r.canRename||command.name.trim().isEmpty()||command.name==r.name)return false;break;
                case Kind::deleteChannel:if(!r.canDelete)return false;break;
                case Kind::inputGain:if(!r.canGain||!std::isfinite(command.gainDb)||std::abs(command.gainDb-r.inputGain)<.01f)return false;break;
                case Kind::polarity:if(!r.canPolarity||command.reversed==r.polarity)return false;break;
                case Kind::setStereo:if(!r.canStereo||command.stereo==r.stereo)return false;break;
                default:return false;
            }
        }
        const auto ticket=onControl(command);
        if(!gate.begin(key(command.channel,command.kind),ticket))return false;
        notice.clear();update(false);return true;
    }
    void submitRename(){
        if(auto* row=selected()){
            RemoteRosterCommand c;c.kind=Kind::renameChannel;c.channel=row->channel;c.name=name.getText().trim().substring(0,64);
            if(send(c))nameDirty=false;
        }
    }
    void submitGain(){
        if(auto* row=selected()){
            RemoteRosterCommand c;c.kind=Kind::inputGain;c.channel=row->channel;c.gainDb=float(gain.getValue());
            if(!send(c))gain.setValue(row->inputGain,juce::dontSendNotification);
        }
    }
    void openCreate(){
        if(!view.canCreate||!usable(0,Kind::createChannel))return;
        juce::PopupMenu menu;std::vector<RemoteRosterCommand> choices;
        for(const auto& role:view.createRoles){
            RemoteRosterCommand c;c.kind=Kind::createChannel;c.role=role;choices.push_back(c);menu.addItem(int(choices.size()),role);

        }
        const auto session=view.session;
        juce::Component::SafePointer<NativeRemoteRosterPanel> safe(this);
        static NativePanelLook popupLook;menu.setLookAndFeel(&popupLook);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&create),
            [safe,session,choices=std::move(choices)](int result){
                if(safe&&safe->view.session==session&&result>0&&std::size_t(result)<=choices.size())
                    safe->send(choices[std::size_t(result-1)]);
            });
    }
    void update(bool structure){
        binding=true;
        if(structure)list.updateContent();
        const int i=indexFor(selectedId);
        list.selectRow(i,true,true);
        if(auto* row=selected()){
            if(!nameDirty&&!gate.pending(key(row->channel,Kind::renameChannel)))name.setText(row->name,false);
            if(!dragging&&!gate.pending(key(row->channel,Kind::inputGain)))gain.setValue(row->inputGain,juce::dontSendNotification);
            reverse.setButtonText(row->polarity?"Polarity: inverted":"Polarity: normal");panelTab(reverse,row->polarity);
            stereo.setButtonText(row->stereo?"Stereo":"Mono");stereo.setVisible(row->canStereo);
            gain.setVisible(row->canGain);reverse.setVisible(row->canPolarity);
        }else{name.setText(juce::String(),false);gain.setVisible(false);reverse.setVisible(false);stereo.setVisible(false);}
        binding=false;updateButtons();list.repaint();repaint();
    }
    void updateButtons(){
        auto* row=selected();
        rename.setEnabled(row&&row->canRename&&usable(row->channel,Kind::renameChannel)&&name.getText().trim()!=row->name);
        name.setEnabled(row&&row->canRename&&usable(row->channel,Kind::renameChannel));
        remove.setEnabled(row&&row->canDelete&&usable(row->channel,Kind::deleteChannel));
        gain.setEnabled(row&&row->canGain&&usable(row->channel,Kind::inputGain));
        reverse.setEnabled(row&&row->canPolarity&&usable(row->channel,Kind::polarity));
        stereo.setEnabled(row&&row->canStereo&&usable(row->channel,Kind::setStereo));
        create.setEnabled(view.canCreate&&!view.createRoles.empty()&&usable(0,Kind::createChannel));
    }
    int getNumRows()override{return int(view.rows.size());}
    void paintListBoxItem(int n,juce::Graphics& g,int w,int h,bool sel)override{
        if(n<0||n>=getNumRows())return;
        const auto& row=view.rows[std::size_t(n)];
        auto face=channelIdentityFace(row.name,"",row.role,"",unsigned(n+1));
        auto r=juce::Rectangle<int>(0,0,w,h).reduced(2,1);
        paintChannelIdentityFooter(g,r,face,true,sel);
    }
    void selectedRowsChanged(int i)override{
        if(binding||i<0||i>=getNumRows())return;
        cancelDraft();selectedId=view.rows[std::size_t(i)].channel;update(false);
    }
    void cancelDraft(){nameDirty=false;dragging=false;}
    const HardwareArtwork& art;
    NativePanelLook look;
    RemoteRosterView view;
    remote_parameter::Readback gate;
    juce::ListBox list;
    juce::TextEditor name;
    juce::TextButton rename{"Rename"},remove{"Delete channel"},create{"+ Channel"},reverse{"Polarity"},stereo{"Mono"};
    juce::Slider gain;
    std::uint64_t selectedId=0;
    juce::String notice;
    bool binding=false,nameDirty=false,dragging=false;
};
} // namespace armix::native_mixer
