// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerHardwareArtwork.h"
#include "NativePanelLook.h"
#include "NativeRemoteHeaderDrag.h"
#include <algorithm>
#include <cstdint>
#include <functional>
#include <set>
#include <vector>

namespace armix::native_mixer {
struct DeviceEndpoint {std::uint64_t token=0;juce::String name;};
struct DeviceBackend {
    std::uint64_t token=0;
    juce::String name;
    bool separate=false;
    std::vector<DeviceEndpoint> inputs,outputs;
};
struct RemoteDeviceView {
    std::uint64_t session=0,revision=0,workspace=0,fence=0;
    bool live=false,busy=false,canSelect=false;
    juce::String backend,playback,capture,status;
    std::vector<DeviceBackend> backends;
};

// One atomic canonical device request. Draft choices never replace the
// accepted active device label until a fresh host receipt says so.
class NativeRemoteDevicePanel final:public juce::Component {
public:
    explicit NativeRemoteDevicePanel(const HardwareArtwork& a):art(a){
        setOpaque(true);setLookAndFeel(&look);
        for(auto* c:{&driver,&input,&output}){
            addAndMakeVisible(*c);c->setTextWhenNothingSelected("Choose");c->setTextWhenNoChoicesAvailable("Unavailable");
        }
        driver.setTitle("Audio driver");input.setTitle("Input device");output.setTitle("Output device");
        driver.onChange=[this]{
            if(binding)return;
            const auto* b=selectedBackend();
            chooseEndpoints(b,0,0,false);draftDirty=true;sync();
        };
        input.onChange=[this]{if(!binding){draftDirty=true;sync();}};
        output.onChange=[this]{
            if(binding)return;
            draftDirty=true;syncCombined();sync();
        };
        panelRibbonGlass(apply);panelPrimary(apply);addAndMakeVisible(apply);
        apply.onClick=[this]{
            const auto* b=selectedBackend();
            if(!b||!ready()||!onApply)return;
            const auto in=selectedToken(input,inputTokens),out=selectedToken(output,outputTokens);
            if(!out||(!b->separate&&!in))return;
            const auto ticket=onApply(b->token,in,out);
            if(!ticket||ticket<=lastTicket)return;
            pending=ticket;lastTicket=ticket;minimum=0;message.clear();sync();
        };
        setSize(470,356);sync();
    }
    ~NativeRemoteDevicePanel()override{setLookAndFeel(nullptr);}
    std::function<std::uint64_t(std::uint64_t,std::uint64_t,std::uint64_t)> onApply;
    void observe(RemoteDeviceView incoming){
        if(!incoming.session||!incoming.revision||incoming.session<view.session||
           (incoming.session==view.session&&incoming.revision<=view.revision))return;
        const bool sessionChanged=incoming.session!=view.session;
        const bool workspaceChanged=incoming.workspace!=view.workspace;
        const auto oldBackend=selectedToken(driver,backendTokens);
        const auto oldInput=selectedToken(input,inputTokens),oldOutput=selectedToken(output,outputTokens);
        if(sessionChanged){pending=minimum=lastTicket=0;draftDirty=false;view={};}
        if(!incoming.live){
            view.live=false;view.session=incoming.session;view.revision=incoming.revision;
            pending=minimum=0;message="Disconnected / Terputus";sync();return;
        }
        if(!valid(incoming)){view.live=false;message="Waiting for valid device inventory";sync();return;}
        const bool inventoryChanged=sessionChanged||workspaceChanged||incoming.fence!=view.fence||
            incoming.backends.size()!=view.backends.size();
        const bool settled=pending&&minimum&&incoming.revision>=minimum;
        view=std::move(incoming);
        if(settled){pending=minimum=0;draftDirty=false;message.clear();}
        if(inventoryChanged||settled||!draftDirty){
            binding=true;driver.clear(juce::dontSendNotification);backendTokens.clear();
            std::uint64_t chosen=draftDirty&&!workspaceChanged?oldBackend:0;
            if(!chosen)chosen=uniqueBackend(view.backend);
            for(auto& b:view.backends){if(!b.token)continue;backendTokens.push_back(b.token);driver.addItem(b.name,int(backendTokens.size()));}
            selectToken(driver,backendTokens,chosen);
            auto* b=selectedBackend();
            chooseEndpoints(b,draftDirty&&!workspaceChanged?oldInput:0,draftDirty&&!workspaceChanged?oldOutput:0,!draftDirty||workspaceChanged);
            binding=false;
        }
        sync();
    }
    void ack(std::uint64_t ticket,bool accepted,std::uint64_t minRevision=0){
        if(!ticket||ticket!=pending||minimum)return;
        minimum=minRevision?minRevision:view.revision+1;
        if(!accepted)message="Device change not accepted; updating";
        if(minimum<=view.revision){pending=minimum=0;draftDirty=false;binding=true;
            selectToken(driver,backendTokens,uniqueBackend(view.backend));chooseEndpoints(selectedBackend(),0,0,true);binding=false;}
        sync();
    }
    void reset(){} // hide retains draft and in-flight operation
    void mouseDown(const juce::MouseEvent& e)override{headerDrag.down(*this,e,42);}
    void mouseDrag(const juce::MouseEvent& e)override{headerDrag.drag(*this,e);}
    void mouseUp(const juce::MouseEvent&)override{headerDrag.up();}
    void paint(juce::Graphics& g)override{
        art.drawConsoleChassis(g,getLocalBounds());
        auto r=getLocalBounds();
        auto header=r.removeFromTop(42);art.drawRackPlate(g,header);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(16.f,true));
        g.setColour(juce::Colour(0xffedf7fa));g.drawText("Audio I/O",header.reduced(12,0),juce::Justification::centredLeft);
        auto active=r.removeFromTop(82).reduced(12,4);art.drawRackWell(g,active);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,true));
        g.setColour(juce::Colour(view.live?0xff7fd9bc:0xffa9b7bf));
        g.drawFittedText(view.live?"CURRENT AUDIO DEVICE":"LAST CONFIRMED DEVICE",active.removeFromTop(22).reduced(8,0),juce::Justification::centredLeft,1);
        g.setColour(juce::Colour(0xffe6f0f5));
        g.drawFittedText(view.backend+"  /  "+view.playback,active.removeFromTop(21).reduced(8,0),juce::Justification::centredLeft,1);
        g.setColour(juce::Colour(0xffb9cbd3));
        g.drawFittedText("Input: "+(view.capture.isEmpty()?"None":view.capture),active.reduced(8,0),juce::Justification::centredLeft,1);
        r=r.reduced(12,0);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f,true));
        for(auto label:{"Driver","Input","Output"})g.drawText(label,r.removeFromTop(42).removeFromLeft(82),juce::Justification::centredLeft);
        auto footer=getLocalBounds().removeFromBottom(43).reduced(12,1);
        g.setColour(juce::Colour(pending?0xfff3bd73:0xffb6c8d1));
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));
        const auto state=message.isNotEmpty()?message:pending?juce::String("Waiting for device confirmation"):
            view.status.isNotEmpty()?view.status:juce::String("Settings apply to the remote mixer only");
        g.drawFittedText(state,footer,juce::Justification::centredLeft,2);
    }
    void resized()override{
        auto r=getLocalBounds().reduced(12,0);r.removeFromTop(124);
        for(auto* c:{&driver,&input,&output})c->setBounds(r.removeFromTop(42).withTrimmedLeft(82).reduced(0,4));
        apply.setBounds(r.removeFromTop(42).removeFromRight(112).reduced(0,3));
    }
private:
    static bool valid(const RemoteDeviceView& v){
        if(v.backends.size()>256)return false;
        std::set<std::uint64_t> backendIds;
        for(const auto& b:v.backends){
            if(!b.token||!backendIds.insert(b.token).second||b.inputs.size()>1024||b.outputs.size()>1024)return false;
            std::set<std::uint64_t> in,out;
            for(const auto& e:b.inputs)if(!e.token||!in.insert(e.token).second)return false;
            for(const auto& e:b.outputs)if(!e.token||!out.insert(e.token).second)return false;
        }
        return true;
    }
    static std::uint64_t selectedToken(const juce::ComboBox& combo,const std::vector<std::uint64_t>& tokens){
        const int i=combo.getSelectedId();return i>0&&std::size_t(i)<=tokens.size()?tokens[std::size_t(i-1)]:0;
    }
    static void selectToken(juce::ComboBox& combo,const std::vector<std::uint64_t>& tokens,std::uint64_t token){
        auto it=std::find(tokens.begin(),tokens.end(),token);
        combo.setSelectedId(it==tokens.end()?0:int(it-tokens.begin())+1,juce::dontSendNotification);
    }
    const DeviceBackend* selectedBackend()const{
        const auto token=selectedToken(driver,backendTokens);
        auto i=std::find_if(view.backends.begin(),view.backends.end(),[token](const auto& b){return b.token==token;});
        return i==view.backends.end()?nullptr:&*i;
    }
    std::uint64_t uniqueBackend(const juce::String& name)const{
        std::uint64_t out=0;
        for(auto& b:view.backends)if(b.token&&b.name==name){if(out)return 0;out=b.token;}
        return out;
    }
    static std::uint64_t uniqueEndpoint(const std::vector<DeviceEndpoint>& entries,const juce::String& name){
        std::uint64_t out=0;
        for(auto& e:entries)if(e.token&&e.name==name){if(out)return 0;out=e.token;}
        return out;
    }
    void chooseEndpoints(const DeviceBackend* b,std::uint64_t in,std::uint64_t out,bool fromActive){
        const bool oldBinding=binding;binding=true;
        input.clear(juce::dontSendNotification);output.clear(juce::dontSendNotification);
        inputTokens.clear();outputTokens.clear();
        if(b){
            if(b->separate){inputTokens.push_back(0);input.addItem("None",1);}
            for(auto& e:b->inputs)if(e.token){inputTokens.push_back(e.token);input.addItem(e.name,int(inputTokens.size()));}
            for(auto& e:b->outputs)if(e.token){outputTokens.push_back(e.token);output.addItem(e.name,int(outputTokens.size()));}
            if(fromActive&&b->name==view.backend){in=uniqueEndpoint(b->inputs,view.capture);out=uniqueEndpoint(b->outputs,view.playback);}
            selectToken(input,inputTokens,in);selectToken(output,outputTokens,out);
        }
        syncCombined();binding=oldBinding;
    }
    void syncCombined(){
        const auto* b=selectedBackend();if(!b||b->separate)return;
        const auto outputToken=selectedToken(output,outputTokens);
        auto e=std::find_if(b->outputs.begin(),b->outputs.end(),[outputToken](auto& item){return item.token==outputToken;});
        selectToken(input,inputTokens,e==b->outputs.end()?0:uniqueEndpoint(b->inputs,e->name));
    }
    bool ready()const{
        const auto* b=selectedBackend();
        return view.live&&view.canSelect&&!view.busy&&view.fence&&pending==0&&b&&selectedToken(output,outputTokens)&&
            (b->separate||selectedToken(input,inputTokens));
    }
    void sync(){
        const auto* b=selectedBackend();
        driver.setEnabled(view.live&&!view.backends.empty());
        output.setEnabled(view.live&&b&&!b->outputs.empty());
        input.setEnabled(view.live&&b&&b->separate);
        apply.setEnabled(ready()&&bool(onApply));repaint();
    }
    const HardwareArtwork& art;
    NativePanelLook look;
    RemoteDeviceView view;
    juce::ComboBox driver,input,output;
    juce::TextButton apply{"Apply"};
    std::vector<std::uint64_t> backendTokens,inputTokens,outputTokens;
    std::uint64_t pending=0,minimum=0,lastTicket=0;
    juce::String message;
    bool binding=false,draftDirty=false;
    NativeRemoteHeaderDrag headerDrag;
};
} // namespace armix::native_mixer
