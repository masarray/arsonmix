// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePanelLook.h"
#include "MixerHardwareArtwork.h"
#include "NativeSoundPadGlyphAtlas.h"
#include <cstdint>
#include <array>
#include <vector>
#include <algorithm>
#include <cmath>
#include <functional>

namespace armix::native_mixer {
inline juce::var auxiliaryCommand(const juce::String& action){
    auto p=std::make_unique<juce::DynamicObject>();p->setProperty("action",action);return juce::var(p.release());
}
inline juce::String auxMetric(const juce::var& v,int decimals=1,const juce::String& suffix={}){
    if(!(v.isDouble()||v.isInt()||v.isInt64())||!std::isfinite(double(v)))return juce::String::fromUTF8("\xe2\x80\x94");
    return juce::String(double(v),decimals)+suffix;
}
// All measurement values and completion receipts are native controller data.
// This view never starts a timer, samples a driver, or derives DSP load itself.
class NativePerformancePanel final:public juce::Component,private juce::TableListBoxModel{
public:
    static constexpr bool utilityCaption=true;
    explicit NativePerformancePanel(const HardwareArtwork& a):art(a){
        setLookAndFeel(&look);setOpaque(true);
        for(auto* b:{&record,&finish,&benchmark,&cancel,&copy,&all}){panelUtilityAction(*b);addAndMakeVisible(*b);}
        panelPrimary(record);panelPrimary(benchmark);
        record.onClick=[this]{start(false);};benchmark.onClick=[this]{start(true);};
        finish.onClick=[this]{if(busy()&&!bench&&!finishing){finishing=true;sync();send("performanceFinish",pending);}};
        cancel.onClick=[this]{if(busy()){const auto id=pending;pending.clear();data=retained;state="STOPPED";finishing=false;refresh();send("performanceStop",id);}};
        copy.onClick=[this]{if(!busy()&&!completed.isEmpty()&&!copying){copying=true;sync();send("performanceCopy",completed);}};
        all.onClick=[this]{if(!busy()){scope=juce::var{};repaint();sync();}};
        table.setModel(this);table.setRowHeight(25);table.setHeaderHeight(25);
        table.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff171f23));
        static constexpr const char* names[]={"FX","Channel","Avg \xc2\xb5s","P99 \xc2\xb5s","Peak \xc2\xb5s","RT %","Worker \xc2\xb5s","PDC ms","State"};
        static constexpr int widths[]={142,105,69,69,69,64,82,64,105};
        for(int i=0;i<9;++i)table.getHeader().addColumn(juce::String::fromUTF8(names[i]),i+1,widths[i],48,350);
        table.getHeader().setSortColumnId(6,false);addAndMakeVisible(table);sync();
    }
    ~NativePerformancePanel()override{table.setModel(nullptr);setLookAndFeel(nullptr);}
    std::function<void(const juce::var&)> dispatch;
    void setScope(const juce::var& v){if(!busy()){scope=v;sync();repaint();}}
    bool busy()const noexcept{return pending.isNotEmpty();}
    const juce::String& requestId()const noexcept{return pending;}
    bool hasReport()const noexcept{return completed.isNotEmpty();}
    void start(bool b){
        if(busy()||copying||!dispatch)return;
        bench=b;finishing=false;pending="performance-"+juce::Uuid().toDashedString();
        state="COLLECTING";data=juce::var{};refresh();
        auto q=auxiliaryCommand(b?"performanceBenchmark":"performanceStart");
        auto* p=q.getDynamicObject();p->setProperty("requestId",pending);
        for(const auto* k:{"channelId","instanceId"})p->setProperty(k,scope.getProperty(k,""));
        dispatch(q);
    }
    bool receive(const juce::var& v){
        const auto id=v.getProperty("requestId",{}).toString(),next=v.getProperty("state",{}).toString();
        if(id.isEmpty())return false;
        if(id==completed&&copying&&(next=="COPIED"||next=="COPY_FAILED"||next=="UNAVAILABLE")){
            copying=false;state=next;refresh();return true;
        }
        if(id!=pending)return false;
        const auto d=v.getProperty("data",{});
        if(next=="BASELINE"||next=="COLLECTING"||next=="OBSERVING"){
            if(d.isObject())data=d;state=next;refresh();return true;
        }
        if(next=="COMPLETE"&&d.getProperty("rows",{}).isArray()&&double(d.getProperty("callback",{}).getProperty("calls",0))>0){
            completed=id;retained=d;data=d;state=next;
        }else{state=next=="COMPLETE"?"NO_SAMPLES":next;data=retained;}
        pending.clear();finishing=false;refresh();return true;
    }
    void reset(){
        pending.clear();completed.clear();copying=finishing=bench=false;state="INACTIVE";
        data=juce::var{};retained=juce::var{};scope=juce::var{};refresh();
    }
    void resized()override{
        auto a=getLocalBounds().reduced(10);a.removeFromTop(72);auto bar=a.removeFromTop(UtilityMetrics::action+4);
        for(auto* b:{&record,&finish,&benchmark,&cancel,&copy,&all}){const int n=b==&all?1:b==&copy?2:b==&cancel?3:b==&benchmark?4:b==&finish?5:6;b->setBounds(bar.removeFromLeft(bar.getWidth()/n).reduced(2));}
        a.removeFromTop(25);a.removeFromBottom(68);table.setBounds(a);
    }
    void paint(juce::Graphics& g)override{
        art.drawUtilityMetal(g,getLocalBounds());
        auto a=getLocalBounds().reduced(10);auto top=a.removeFromTop(28);
        g.setColour(juce::Colour(0xffe2e9eb));g.setFont(juce::FontOptions(14.f,juce::Font::bold));
        g.drawText("Live callback",top.removeFromLeft(225),juce::Justification::centredLeft,true);
        g.setFont(juce::FontOptions(11.f));g.setColour(juce::Colour(0xffb7e4e8));
        g.drawText(state.replaceCharacter('_',' '),top,juce::Justification::centredRight,true);
        const auto cb=data.getProperty("callback",{}),config=data.getProperty("config",{});
        const std::array<juce::String,6> labels{"App CPU","System CPU","App RAM","RT load","Headroom","Callback budget"};
        const std::array<juce::String,6> values{auxMetric(data.getProperty("cpu",{}),1,"%"),auxMetric(data.getProperty("systemCpu",{}),1,"%"),auxMetric(data.getProperty("ram",{}),0," MiB"),auxMetric(cb.getProperty("loadPct",{}),1,"%"),auxMetric(cb.getProperty("headroomPct",{}),1,"%"),auxMetric(cb.getProperty("meanDeadlineUs",{}),0,juce::String::fromUTF8(" \xc2\xb5s"))};
        auto metrics=a.removeFromTop(40);
        for(int i=0;i<6;++i){auto b=metrics.removeFromLeft(metrics.getWidth()/(6-i)).reduced(2);art.drawUtilityMetal(g,b,true);
            g.setColour(juce::Colour(0xffa8bbc3));g.setFont(juce::FontOptions(10.f));g.drawText(labels[i],b.removeFromTop(15).reduced(5,0),juce::Justification::centredLeft,true);
            g.setColour(juce::Colour(0xffd4e8ed));g.setFont(juce::FontOptions(15.f));g.drawText(values[i],b.reduced(5,0),juce::Justification::centredLeft,true);}
        a.removeFromTop(40);auto line=a.removeFromTop(25);
        g.setFont(juce::FontOptions(11.f));g.setColour(juce::Colour(0xffc6d7dd));
        const auto label=config.getProperty("scopeLabel",scope.getProperty("channelId",{}).toString().isEmpty()?"All FX":"Selected target").toString();
        g.drawText(label+" / Deadline misses "+auxMetric(cb.getProperty("over",{}),0)+" / "+auxMetric(data.getProperty("seconds",{}),1," s"),line,juce::Justification::centredLeft,true);
        if(busy()){const auto elapsed=bench?double(data.getProperty("phaseElapsed",0))+(state=="BASELINE"?0:10):double(data.getProperty("seconds",0));auto progress=line.removeFromRight(130).removeFromBottom(3);g.setColour(juce::Colour(0xff151c20));g.fillRect(progress);g.setColour(juce::Colour(0xff70c6d1));g.fillRect(progress.withWidth(int(progress.getWidth()*juce::jlimit(0.,1.,elapsed/(bench?20.:60.)))));}
        auto note=getLocalBounds().reduced(12).removeFromBottom(62);g.setColour(juce::Colour(0xffc3d4da));
        const auto off=data.getProperty("baselineInterval",{}),on=data.getProperty("activeInterval",{});
        g.drawText("OFF "+auxMetric(off.getProperty("seconds",{}),1," s")+" / ON "+auxMetric(on.getProperty("seconds",{}),1," s")+" / Available RAM "+auxMetric(data.getProperty("availableRam",{}),0," MiB"),note.removeFromTop(18),juce::Justification::centredLeft,true);
        g.drawFittedText("RT is callback time, not CPU usage. Worker is elapsed DSP time; PDC is declared latency. Recording: up to 60 s.",note,juce::Justification::centredLeft,3);
    }
    void paintOverChildren(juce::Graphics& g)override{
        if(!rows.empty())return;
        const auto a=table.getBounds().withTrimmedTop(table.getHeader().getHeight()).reduced(8);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));
        g.setColour(juce::Colour(0xffb6c9d2));
        g.drawFittedText(busy()?"Collecting callback samples...":"No samples yet. Start a recording to see per-effect results.",
                         a,juce::Justification::centred,2);
    }
private:
    const HardwareArtwork& art;NativePanelLook look;
    juce::TextButton record{"Record"},finish{"Stop / Keep"},benchmark{"Benchmark"},cancel{"Cancel"},copy{"Copy Report"},all{"All FX"};
    juce::TableListBox table;juce::var scope,data,retained;
    juce::String state="INACTIVE",pending,completed;
    bool bench=false,finishing=false,copying=false,ascending=false;int sort=6;
    std::vector<juce::var> rows;
    void send(const char* action,const juce::String& id){if(dispatch){auto q=auxiliaryCommand(action);q.getDynamicObject()->setProperty("requestId",id);dispatch(q);}}
    void sync(){record.setEnabled(!busy()&&!copying);benchmark.setEnabled(!busy()&&!copying);finish.setEnabled(busy()&&!bench&&!finishing);cancel.setEnabled(busy());copy.setEnabled(!busy()&&!copying&&hasReport());all.setEnabled(!busy()&&!copying&&scope.getProperty("channelId",{}).toString().isNotEmpty());}
    juce::var cell(const juce::var& row,int column)const{
        const auto s=row.getProperty("stats",{});
        switch(column){case 1:return row.getProperty("name",{});case 2:return row.getProperty("channel",{});case 3:return s.getProperty("avgUs",{});case 4:return s.getProperty("p99Us",{});case 5:return s.getProperty("peakUs",{});case 6:return s.getProperty("loadPct",{});case 7:return row.getProperty("isolated",{})==juce::var(true)?row.getProperty("workerStats",{}).getProperty("avgUs",{}):juce::var{};case 8:{const auto rate=double(data.getProperty("config",{}).getProperty("rate",0));const auto samples=row.getProperty("declaredSamples",{});return rate>0&&(samples.isInt()||samples.isDouble()||samples.isInt64())?juce::var(1000.*double(samples)/rate):juce::var{};}default:return row.getProperty("state",{});}
    }
    void sortRows(){std::stable_sort(rows.begin(),rows.end(),[this](const auto& a,const auto& b){const auto x=cell(a,sort),y=cell(b,sort);if(x.isVoid()!=y.isVoid())return !x.isVoid();if(x.isVoid())return false;const int c=x.isString()?x.toString().compareIgnoreCase(y.toString()):double(x)<double(y)?-1:double(x)>double(y)?1:0;return ascending?c<0:c>0;});}
    void refresh(){rows.clear();const auto v=data.getProperty("rows",{});if(auto* a=v.getArray())for(const auto& row:*a)rows.push_back(row);sortRows();table.updateContent();table.repaint();sync();repaint();}
    int getNumRows()override{return int(rows.size());}
    void paintRowBackground(juce::Graphics& g,int row,int,int,bool selected)override{g.fillAll(juce::Colour(selected?0xff254750:row%2?0xff222b30:0xff293237));}
    void paintCell(juce::Graphics& g,int row,int column,int w,int h,bool)override{
        if(row<0||std::size_t(row)>=rows.size())return;
        const auto value=cell(rows[std::size_t(row)],column);g.setColour(juce::Colour(0xffdce7eb));g.setFont(juce::FontOptions(11.f));
        g.drawText(value.isString()?value.toString():auxMetric(value,column==8?2:1),4,0,juce::jmax(0,w-8),h,column<=2||column==9?juce::Justification::centredLeft:juce::Justification::centredRight,true);
    }
    void sortOrderChanged(int column,bool forward)override{sort=column;ascending=forward;sortRows();table.repaint();}
};

inline juce::var soundPadTriggerRequest(const juce::var& state,int id){
    const auto rows=state.getProperty("pads",{});if(!rows.isArray()||id<0||id>=rows.size())return {};
    const auto p=rows[id],epoch=state.getProperty("epoch",{}),gen=p.getProperty("generation",{});
    if(p.getProperty("id",{})!=juce::var(id)||p.getProperty("ready",{})!=juce::var(true)||!epoch.isString()||epoch.toString()=="0"||!gen.isString()||gen.toString()=="0")return {};
    auto q=auxiliaryCommand("soundPadTrigger");auto* o=q.getDynamicObject();o->setProperty("pad",id);o->setProperty("epoch",epoch);o->setProperty("generation",gen);
    o->setProperty("requestId","soundpad-trigger-"+juce::Uuid().toDashedString());return q;
}
class NativeSoundPadPanel final:public juce::Component{
public:
    static constexpr int count=20;
    explicit NativeSoundPadPanel(const HardwareArtwork& a):art(a){
        setLookAndFeel(&look);setOpaque(true);
        for(int i=0;i<count;++i){
            auto& b=pads[std::size_t(i)];addAndMakeVisible(b);panelLcd(b);
            b.setName("SoundPad "+juce::String(i+1));b.onClick=[this,i]{hit(i);};
            chooser.addItem("Pad "+juce::String(i+1),i+1);
        }
        for(auto* b:{&stopAll,&load,&stop,&clear,&loop,&rename,&colour,&iconApply,&gainApply,&mute,&solo,&pfl}){panelSilicone(*b);addAndMakeVisible(*b);}
        panelDanger(stopAll);panelPrimary(load);
        addAndMakeVisible(chooser);addAndMakeVisible(name);addAndMakeVisible(colorText);addAndMakeVisible(icon);addAndMakeVisible(gain);addAndMakeVisible(fader);
        name.setInputRestrictions(64);colorText.setInputRestrictions(7);
        for(auto* e:{&name,&colorText}){e->setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff11191d));e->setColour(juce::TextEditor::textColourId,juce::Colour(0xffdce7eb));}
        for(int i=0;i<32;++i)icon.addItem(soundPadGlyphSources[std::size_t(i)].id,i+1);
        for(auto* s:{&gain,&fader}){s->setSliderStyle(juce::Slider::LinearHorizontal);s->setTextBoxStyle(juce::Slider::TextBoxRight,false,55,20);}
        gain.setRange(0.,1.,.01);fader.setRange(-60.,10.,.1);fader.setTextValueSuffix(" dB");
        chooser.onChange=[this]{selected=chooser.getSelectedId()-1;loadDraft();sync();};
        chooser.setSelectedId(1,juce::dontSendNotification);
        stopAll.onClick=[this]{emit(auxiliaryCommand("soundPadStopAll"));};
        load.onClick=[this]{edit("soundPadLoad");};stop.onClick=[this]{edit("soundPadStop");};
        clear.onClick=[this]{const auto id=selected;const auto expected=row(id);const auto epoch=state.getProperty("epoch",{});const auto presentation=presentationGeneration;auto menu=makeMixerSvgMenu();menu.addItem(1,"Confirm clear "+expected.getProperty("label","").toString());menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&clear),[safe=juce::Component::SafePointer<NativeSoundPadPanel>(this),id,expected,epoch,presentation](int n){if(safe&&safe->isShowing()&&n==1&&safe->presentationGeneration==presentation&&safe->state.getProperty("epoch",{})==epoch&&safe->selected==id&&safe->sameRow(id,expected))safe->edit("soundPadClear");});};
        loop.onClick=[this]{edit("soundPadLoop",!bool(row(selected).getProperty("loop",false)));};
        rename.onClick=[this]{if(name.getText().trim().isNotEmpty())edit("soundPadRename",name.getText().trim());};
        colour.onClick=[this]{edit("soundPadColor",colorText.getText().trim());};
        iconApply.onClick=[this]{edit("soundPadIcon",icon.getText());};
        gainApply.onClick=[this]{edit("soundPadGain",gain.getValue());};
        mute.onClick=[this]{switchKey("mute");};solo.onClick=[this]{switchKey("solo");};pfl.onClick=[this]{switchKey("pfl");};
        fader.onDragStart=[this]{faderLease=state.getProperty("fader",{});lastFaderDispatch=0;};
        fader.onDragEnd=[this]{if(faderLease.isObject())sendFader(faderLease);faderLease=juce::var{};sync();};
        fader.onValueChange=[this]{
            if(faderLease.isObject()){
                const auto now=juce::Time::getMillisecondCounter();if(now-lastFaderDispatch>=32){lastFaderDispatch=now;sendFader(faderLease);}
            }else if(!fader.isMouseButtonDown())sendFader(state.getProperty("fader",{}));
        };
        sync();
    }
    ~NativeSoundPadPanel()override{setLookAndFeel(nullptr);}
    std::function<void(const juce::var&)> dispatch;
    void receive(const juce::var& next){
        const auto rows=next.getProperty("pads",{});if(!rows.isArray()||rows.size()!=count)return;
        const auto before=row(selected);const auto oldEpoch=state.getProperty("epoch",{});
        state=next;
        if(oldEpoch!=state.getProperty("epoch",{})||!sameRow(selected,before))loadDraft();
        sync();repaint();
    }
    void reset(){++presentationGeneration;state=juce::var{};faderLease=juce::var{};triggerId.clear();triggerNotice.clear();loadDraft();sync();repaint();}
    void selectPad(int id){if(id>=0&&id<count){selected=id;chooser.setSelectedId(id+1,juce::dontSendNotification);loadDraft();sync();}}
    juce::Rectangle<int> statusBounds()const{return getLocalBounds().reduced(10).removeFromBottom(48);}
    void ack(const juce::var& v){if(triggerId.isEmpty()||v.getProperty("requestId",{})!=juce::var(triggerId))return;triggerId.clear();triggerNotice=bool(v.getProperty("ok",false))?"Trigger admitted":"Trigger rejected · check pad and route";repaint();}
    void resized()override{
        auto a=getLocalBounds().reduced(10);a.removeFromBottom(48);a.removeFromTop(32);auto top=a.removeFromTop(30);stopAll.setBounds(top.removeFromRight(110).reduced(2));chooser.setBounds(top.removeFromLeft(125).reduced(2));
        a.removeFromTop(4);
        const int gridHeight=juce::jlimit(0,5*38,a.getHeight()-5-4*29-31);
        auto grid=a.removeFromTop(gridHeight);
        for(int i=0;i<5;++i){auto line=grid.removeFromTop(grid.getHeight()/(5-i));for(int j=0;j<4;++j)pads[std::size_t(i*4+j)].setBounds(line.removeFromLeft(line.getWidth()/(4-j)).reduced(2));}
        a.removeFromTop(5);auto controls=a.removeFromTop(29);
        for(auto* b:{&load,&stop,&clear,&loop})b->setBounds(controls.removeFromLeft(controls.getWidth()/ (b==&load?4:b==&stop?3:b==&clear?2:1)).reduced(2));
        auto row=a.removeFromTop(29);rename.setBounds(row.removeFromRight(78).reduced(2));name.setBounds(row.reduced(2));
        row=a.removeFromTop(29);colour.setBounds(row.removeFromRight(78).reduced(2));colorText.setBounds(row.removeFromRight(90).reduced(2));iconApply.setBounds(row.removeFromRight(70).reduced(2));icon.setBounds(row.reduced(2));
        row=a.removeFromTop(29);gainApply.setBounds(row.removeFromRight(78).reduced(2));gain.setBounds(row.reduced(2));
        row=a.removeFromTop(31);pfl.setBounds(row.removeFromRight(52).reduced(2));solo.setBounds(row.removeFromRight(48).reduced(2));mute.setBounds(row.removeFromRight(48).reduced(2));fader.setBounds(row.reduced(2));
    }
    void paint(juce::Graphics& g)override{
        art.drawUtilityMetal(g,getLocalBounds());g.setColour(juce::Colour(0xffe2e9eb));g.setFont(juce::FontOptions(14.f,juce::Font::bold));
        auto a=getLocalBounds().reduced(10);g.drawText("ARSON SOUNDPAD",a.removeFromTop(28),juce::Justification::centredLeft,true);
        g.setFont(juce::FontOptions(11.f));g.setColour(juce::Colour(0xffbdd1d7));
        g.drawText(state.getProperty("routed",{})==juce::var(true)?"Route verified":"Route not verified",a.removeFromTop(30).withTrimmedLeft(130).withTrimmedRight(115),juce::Justification::centredLeft,true);
        const auto f=state.getProperty("fader",{});
        auto status=statusBounds().reduced(2,0);
        if(f.getProperty("meterValid",{})==juce::var(true)){
            for(const auto* k:{"peakL","peakR"}){auto meter=status.removeFromTop(4);g.setColour(juce::Colour(0xff12191c));g.fillRect(meter);const auto value=double(f.getProperty(k,-60.));if(std::isfinite(value)){g.setColour(juce::Colour(0xff5bd28d));g.fillRect(meter.withWidth(int(meter.getWidth()*juce::jlimit(0.,1.,(value+60.)/60.))));}}
        }
        g.setColour(juce::Colour(0xffd6c09a));g.drawFittedText(state.getProperty("error","").toString().isNotEmpty()?state.getProperty("error","").toString():triggerNotice,status,juce::Justification::centredLeft,2);
    }
private:
    const HardwareArtwork& art;NativePanelLook look;SoundPadGlyphAtlas glyphAtlas;std::array<NativeSoundPadButton,count> pads;
    juce::TextButton stopAll{"STOP ALL"},load{"LOAD / REPLACE"},stop{"STOP PAD"},clear{"CLEAR"},loop{"LOOP"},rename{"RENAME"},colour{"COLOR"},iconApply{"ICON"},gainApply{"PAD LEVEL"},mute{"MUTE"},solo{"SOLO"},pfl{"PFL"};
    juce::ComboBox chooser,icon;juce::TextEditor name,colorText;juce::Slider gain,fader;
    juce::var state,faderLease;std::uint64_t presentationGeneration=0;int selected=0;juce::uint32 lastFaderDispatch=0;juce::String triggerId,triggerNotice;
    void sendFader(const juce::var& lease){
        const auto current=state.getProperty("fader",{});
        if(!lease.isObject()||lease.getProperty("channel","0").toString()=="0")return;
        for(const auto* k:{"channel","deviceEpoch","graphRevision"})if(lease.getProperty(k,{})!=current.getProperty(k,{}))return;
        auto q=faderCommand("soundPadFader",lease);q.getDynamicObject()->setProperty("db",fader.getValue());emit(q);
    }
    juce::var row(int i)const{const auto p=state.getProperty("pads",{});return p.isArray()&&i>=0&&i<p.size()?p[i]:juce::var{};}
    bool sameRow(int id,const juce::var& old)const{const auto now=row(id);for(const auto* k:{"id","generation","label","color","icon","gain","loop","loaded"})if(now.getProperty(k,{})!=old.getProperty(k,{}))return false;return now.isObject();}
    void emit(const juce::var& q){if(q.isObject()&&dispatch)dispatch(q);}
    void edit(const char* action,const juce::var& value={}){
        if(!row(selected).isObject())return;
        auto q=auxiliaryCommand(action);q.getDynamicObject()->setProperty("pad",selected);q.getDynamicObject()->setProperty("value",value);emit(q);
    }
    void hit(int i){
        const auto p=row(i);if(!p.isObject())return;
        selected=i;chooser.setSelectedId(i+1,juce::dontSendNotification);loadDraft();sync();
        if(p.getProperty("loading",{})==juce::var(true))return;
        if(p.getProperty("loaded",{})==juce::var(false))edit("soundPadLoad");else {auto q=soundPadTriggerRequest(state,i);if(q.isObject()){triggerId=q.getProperty("requestId",{}).toString();triggerNotice.clear();emit(q);}else{triggerNotice="Pad not ready";repaint();}}
    }
    juce::var faderCommand(const char* action,const juce::var& f)const{
        auto q=auxiliaryCommand(action);for(const auto* k:{"channel","deviceEpoch","graphRevision"})q.getDynamicObject()->setProperty(k,f.getProperty(k,{}));return q;
    }
    void switchKey(const char* kind){const auto f=state.getProperty("fader",{});auto q=faderCommand("soundPadSwitch",f);q.getDynamicObject()->setProperty("kind",kind);q.getDynamicObject()->setProperty("enabled",!bool(f.getProperty(juce::String(kind)=="pfl"?"pflApplied":kind,false)));emit(q);}
    void loadDraft(){const auto p=row(selected);name.setText(p.getProperty("label","").toString(),false);colorText.setText(p.getProperty("color","").toString(),false);icon.setText(p.getProperty("icon","wave").toString(),juce::dontSendNotification);gain.setValue(double(p.getProperty("gain",.25)),juce::dontSendNotification);}
    void sync(){
        for(int i=0;i<count;++i){const auto p=row(i);auto& b=pads[std::size_t(i)];const bool active=p.getProperty("active",{})==juce::var(true),loading=p.getProperty("loading",{})==juce::var(true);
            b.setButtonText(p.getProperty("label","Pad "+juce::String(i+1)).toString()+(loading?" · Loading":active?" · Playing":""));
            const auto* glyph=glyphAtlas.find(p.getProperty("icon","wave").toString());
            b.setGlyphs(glyph?glyph:glyphAtlas.find("wave"),bool(p.getProperty("loop",false))?glyphAtlas.find("__loop"):nullptr);
            const auto tint=p.getProperty("color","").toString();auto bg=juce::Colour(active?0xff254750:0xff30393d);
            if(tint.length()==7&&tint.startsWithChar('#'))bg=juce::Colour::fromString("ff"+tint.substring(1)).withMultipliedSaturation(.65f).darker(.45f);
            if(active)bg=bg.brighter(.22f);b.setColour(juce::TextButton::buttonColourId,bg);b.setEnabled(p.isObject()&&!loading);
        }
        const auto p=row(selected);const bool valid=p.isObject(),loaded=p.getProperty("loaded",{})==juce::var(true);
        for(auto* b:{&load,&rename,&colour,&iconApply,&gainApply})b->setEnabled(valid);
        for(auto* b:{&stop,&clear,&loop})b->setEnabled(valid&&loaded);panelTab(loop,bool(p.getProperty("loop",false)));
        const auto f=state.getProperty("fader",{});const bool routed=f.getProperty("channel","0").toString()!="0";
        mute.setEnabled(routed);solo.setEnabled(routed);pfl.setEnabled(routed&&bool(f.getProperty("pflAvailable",false))&&bool(f.getProperty("pflSettled",false)));
        panelTab(mute,bool(f.getProperty("mute",false)));panelTab(solo,bool(f.getProperty("solo",false)));panelTab(pfl,bool(f.getProperty("pflApplied",false)));
        fader.setEnabled(routed);if(!faderLease.isObject())fader.setValue(double(f.getProperty("db",-60.)),juce::dontSendNotification);
    }
};
}
