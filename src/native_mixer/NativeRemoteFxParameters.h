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
struct RemoteFxParameter {
    juce::String id,name;
    float normalized=0;
    int steps=0;
    bool toggle=false,canWrite=false;
};
struct RemoteFxParameterView {
    std::uint64_t session=0,revision=0,channel=0;
    juce::String instance,catalog,name;
    bool live=false;
    std::vector<RemoteFxParameter> rows;
};

// Host-reported parameter metadata only. This is an accessible generic
// remote parameter face, not the plug-in's own custom editor or DSP.
class NativeRemoteFxParameters final:public juce::Component,private juce::ListBoxModel {
    class ParamLook final:public juce::LookAndFeel_V4 {
    public:
        explicit ParamLook(const HardwareArtwork& a):art(a){}
        juce::Slider::SliderLayout getSliderLayout(juce::Slider& s)override{
            auto r=s.getLocalBounds();
            auto box=r.removeFromRight(62);
            return {r.reduced(10,0),box.reduced(0,7)};
        }
        void drawLinearSlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float,float,
                              juce::Slider::SliderStyle,juce::Slider& s)override{
            const float cy=y+h*.5f;
            g.setColour(juce::Colour(0xff050c10));g.fillRoundedRectangle(float(x),cy-5,float(w),10,4);
            const auto fillWidth=std::max(0.f,pos-x);
            g.setColour(juce::Colour(0xff62cbd7));g.fillRoundedRectangle(float(x),cy-2,fillWidth,4,2);
            g.setOpacity(s.isEnabled()?1.f:.5f);
            HardwareArtwork::drawImage(g,art.panCap(),{pos-9,cy-20,18.f,40.f});g.setOpacity(1.f);
        }
    private:const HardwareArtwork& art;
    };
    class Row final:public juce::Component {
    public:
        explicit Row(NativeRemoteFxParameters& p):panel(p),sliderLook(p.art){
            addAndMakeVisible(slider);addAndMakeVisible(toggle);
            panelRibbonGlass(toggle);
            slider.setLookAndFeel(&sliderLook);
            slider.setSliderStyle(juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle(juce::Slider::TextBoxRight,true,62,25);
            slider.setRange(0.,1.,.001);
            slider.textFromValueFunction=[](double x){return juce::String(x*100.,1)+"%";};
            slider.setScrollWheelEnabled(false);slider.setSliderSnapsToMousePosition(false);
            slider.onDragStart=[this]{dragging=true;};
            slider.onDragEnd=[this]{if(dragging){dragging=false;submit(slider.getValue());}};
            slider.onValueChange=[this]{if(!dragging&&!binding)submit(slider.getValue());};
            toggle.onClick=[this]{submit(parameter.normalized>=.5f?0.:1.);};
        }
        ~Row()override{slider.setLookAndFeel(nullptr);}
        void cancel(){
            dragging=false;slider.setValue(parameter.normalized,juce::dontSendNotification);
        }
        void bind(const RemoteFxParameter& next){
            const bool changedId=next.id!=parameter.id||channel!=panel.view.channel||instance!=panel.view.instance;
            if(changedId||!panel.view.live)cancel();
            const bool format=next.steps!=parameter.steps||next.toggle!=parameter.toggle;
            parameter=next;channel=panel.view.channel;instance=panel.view.instance;catalog=panel.view.catalog;
            binding=true;
            if(format){
                const auto step=next.steps>=2&&next.steps<=1024?1./double(next.steps-1):.001;
                slider.setRange(0.,1.,step);
            }
            const auto key=panel.key(parameter.id);
            pending=panel.gate.pending(key);
            if(!dragging&&!pending)slider.setValue(next.normalized,juce::dontSendNotification);
            const bool ready=panel.view.live&&next.canWrite&&panel.gate.canWrite(key);
            slider.setEnabled(ready&&!next.toggle);
            toggle.setEnabled(ready&&next.toggle);
            slider.setVisible(!next.toggle);toggle.setVisible(next.toggle);
            toggle.setButtonText(next.normalized>=.5f?"ON":"OFF");
            panelTab(toggle,next.normalized>=.5f);
            slider.setTitle(next.name);toggle.setTitle(next.name);
            binding=false;resized();repaint();
        }
        void paint(juce::Graphics& g)override{
            auto r=getLocalBounds().reduced(2,2);
            panel.art.drawRackSlot(g,r,true);
            auto label=r.withTrimmedLeft(10).withWidth(std::min(158,r.getWidth()/2));
            g.setColour(juce::Colour(0xffe5eef3));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f,true));
            g.drawFittedText(parameter.name,label,juce::Justification::centredLeft,2);
            if(pending){g.setColour(juce::Colour(0xfff2bd6b));g.fillEllipse(float(r.getRight()-7),float(r.getY()+4),4,4);}
        }
        void resized()override{
            auto r=getLocalBounds().reduced(5,0);
            r.removeFromLeft(std::min(164,r.getWidth()/2));
            slider.setBounds(r);toggle.setBounds(r.removeFromRight(70).reduced(4,7));
        }
    private:
        void submit(double value){
            if(!panel.send(channel,instance,catalog,parameter.id,float(value)))
                slider.setValue(parameter.normalized,juce::dontSendNotification);
        }
        NativeRemoteFxParameters& panel;
        ParamLook sliderLook;
        juce::Slider slider;
        juce::TextButton toggle{"OFF"};
        RemoteFxParameter parameter;
        std::uint64_t channel=0;
        juce::String instance,catalog;
        bool dragging=false,pending=false,binding=false;
    };
public:
    explicit NativeRemoteFxParameters(const HardwareArtwork& a):art(a),list("FX parameters",this){
        setOpaque(true);setLookAndFeel(&look);
        list.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff10191e));
        list.setRowHeight(50);addAndMakeVisible(list);
        empty.setJustificationType(juce::Justification::centred);
        empty.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f));
        empty.setColour(juce::Label::textColourId,juce::Colour(0xffafc0c8));
        empty.setInterceptsMouseClicks(false,false);addAndMakeVisible(empty);
        setSize(478,500);update(true);
    }
    ~NativeRemoteFxParameters()override{list.setModel(nullptr);setLookAndFeel(nullptr);}
    std::function<std::uint64_t(std::uint64_t,const juce::String&,const juce::String&,const juce::String&,float)> onControl;
    void select(std::uint64_t session,std::uint64_t channel,const juce::String& instance){
        if(!session||!channel||instance.isEmpty()||session<gate.session())return;
        if(session==view.session&&channel==view.channel&&instance==view.instance)return;
        if(session!=view.session)lastRevision=0;
        gate.select(session);reset();
        view={};view.session=session;view.channel=channel;view.instance=instance;
        notice="Loading parameters";update(true);
    }
    void observe(RemoteFxParameterView incoming){
        if(incoming.session!=view.session||incoming.channel!=view.channel||
           incoming.instance!=view.instance||!incoming.revision||incoming.revision<=lastRevision)return;
        if(incoming.live&&!valid(incoming)){
            view.live=false;notice="Waiting for valid parameter state";update(false);return;
        }
        lastRevision=incoming.revision;
        if(!gate.observe(incoming.session,incoming.revision,incoming.live))return;
        if(!incoming.live){
            view.live=false;notice="Disconnected / Terputus";reset();update(false);return;
        }
        const bool structure=changed(incoming);view=std::move(incoming);
        if(!gate.count())notice.clear();
        update(structure);
    }
    void ack(std::uint64_t ticket,bool accepted,std::uint64_t minimum=0){
        if(!gate.ack(ticket,minimum))return;
        notice=accepted?"":"Change not accepted; updating";
        update(false);
    }
    void reset(){
        for(int i=0;i<getNumRows();++i)
            if(auto* row=dynamic_cast<Row*>(list.getComponentForRowNumber(i)))row->cancel();
    }
    void paint(juce::Graphics& g)override{
        art.drawConsoleChassis(g,getLocalBounds());
        auto header=getLocalBounds().removeFromTop(46);art.drawRackPlate(g,header);
        g.setColour(juce::Colour(0xffe7f2f6));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(16.f,true));
        g.drawFittedText(view.name.isNotEmpty()?view.name:"FX Parameters",header.reduced(12,0),juce::Justification::centredLeft,1);
        g.setColour(juce::Colour(0xffafc0c8));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));
        g.drawText("PARAMETER",getLocalBounds().withY(46).withHeight(30).reduced(12,0),juce::Justification::centredLeft);
        g.drawText("VALUE (%)",getLocalBounds().withY(46).withHeight(30).reduced(12,0),juce::Justification::centredRight);
        auto footer=getLocalBounds().removeFromBottom(32).reduced(9,0);
        g.setColour(juce::Colour(gate.count()?0xfff3bf77:0xffafc0c8));
        g.drawFittedText(notice.isNotEmpty()?notice:gate.count()?"Waiting for mixer confirmation":"Remote control - normalized values",
                         footer,juce::Justification::centred,1);
    }
    void resized()override{
        auto r=getLocalBounds().withTrimmedTop(76).withTrimmedBottom(32).reduced(8,0);
        list.setBounds(r);empty.setBounds(r);
    }
private:
    static bool valid(const RemoteFxParameterView& v){
        if(v.rows.size()>128||v.catalog.isEmpty())return false;
        std::set<juce::String> ids;
        for(const auto& p:v.rows)
            if(p.id.isEmpty()||p.id.length()>128||!ids.insert(p.id).second||
               !std::isfinite(p.normalized)||p.normalized<0||p.normalized>1)return false;
        return true;
    }
    bool changed(const RemoteFxParameterView& v)const{
        if(v.rows.size()!=view.rows.size()||v.catalog!=view.catalog)return true;
        for(std::size_t i=0;i<v.rows.size();++i)if(v.rows[i].id!=view.rows[i].id)return true;
        return false;
    }
    remote_parameter::Target key(const juce::String& id)const{
        return {view.channel,view.instance.toStdString(),id.toStdString()};
    }
    bool send(std::uint64_t channel,const juce::String& instance,const juce::String& catalog,const juce::String& id,float val){
        if(!view.live||channel!=view.channel||instance!=view.instance||catalog!=view.catalog||!onControl||!std::isfinite(val))return false;
        const auto item=std::find_if(view.rows.begin(),view.rows.end(),[&](const auto& p){return p.id==id;});
        if(item==view.rows.end()||!item->canWrite)return false;
        auto k=key(id);
        if(!gate.canWrite(k))return false;
        val=std::clamp(val,0.f,1.f);
        if(item->toggle)val=val>=.5f?1.f:0.f;
        else if(item->steps>=2&&item->steps<=1024)val=std::round(val*float(item->steps-1))/float(item->steps-1);
        if(std::abs(item->normalized-val)<.0001f)return false;
        const auto ticket=onControl(channel,instance,catalog,id,val);
        if(!gate.begin(std::move(k),ticket))return false;
        notice.clear();update(false);return true;
    }
    void update(bool structure){
        if(structure)list.updateContent();
        for(int i=0;i<getNumRows();++i)
            if(auto* row=dynamic_cast<Row*>(list.getComponentForRowNumber(i)))row->bind(view.rows[std::size_t(i)]);
        empty.setText(!view.live?"Waiting for mixer":"No remote parameters available",juce::dontSendNotification);
        empty.setVisible(getNumRows()==0);repaint();
    }
    int getNumRows()override{return int(view.rows.size());}
    void paintListBoxItem(int,juce::Graphics&,int,int,bool)override{}
    juce::Component* refreshComponentForRow(int i,bool,juce::Component* old)override{
        if(i<0||i>=getNumRows()){delete old;return nullptr;}
        auto* row=static_cast<Row*>(old);if(!row)row=new Row(*this);
        row->bind(view.rows[std::size_t(i)]);return row;
    }
    const HardwareArtwork& art;
    NativePanelLook look;
    RemoteFxParameterView view;
    remote_parameter::Readback gate;
    juce::ListBox list;
    juce::Label empty;
    juce::String notice;
    std::uint64_t lastRevision=0;
};
} // namespace armix::native_mixer
