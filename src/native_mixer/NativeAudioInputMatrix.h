// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerBank.h"
#include "NativePanelLook.h"

namespace armix::native_mixer {
// Audio I/O Inputs is a view of the existing physical patch owner:
// one independent device epoch, one accepted source lease and one dispatcher.
class NativeAudioInputMatrix final : public juce::Component,private juce::TableListBoxModel{
public:
    explicit NativeAudioInputMatrix(NativeMixerBank& b,bool playback=false):bank(b),output(playback){
        setLookAndFeel(&look);
        addAndMakeVisible(table);table.setModel(this);
        table.setRowHeight(35);table.setHeaderHeight(34);
        table.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff171c1f));
        addAndMakeVisible(previous);addAndMakeVisible(next);
        addChildComponent(chooseDevice);panelRibbonGlass(chooseDevice);
        chooseDevice.onClick=[this]{if(onDeviceSetup)onDeviceSetup();};
        previous.onClick=[this]{if(page){--page;refresh();}};
        next.onClick=[this]{if((page+1)*perPage<total){++page;refresh();}};
    }
    ~NativeAudioInputMatrix()override{table.setModel(nullptr);setLookAndFeel(nullptr);}
    void setSuspended(bool state){suspended=state;}
    std::function<void()> onDeviceSetup;
    std::function<void(juce::Component&)> onMainOutput;
    void refresh(){
        const auto& p=bank.routingProjection();const auto& snapshot=bank.routingSnapshot();
        const auto installed=verifiedPhysicalPins(snapshot,output);
        total=installed.size();if(page*perPage>=total)page=0;
        const auto backend=snapshot.getProperty("device",{}).getProperty("backend",{}).toString();
        sharedOutputs=output&&backend.isNotEmpty()&&backend!="ASIO";
        chooseDevice.setVisible(!output&&total==0&&bool(onDeviceSetup));
        chooseDevice.setEnabled(!suspended);
        std::vector<std::pair<int,juce::String>> visible;
        auto it=installed.begin();std::advance(it,std::min(total,page*perPage));
        for(;it!=installed.end()&&visible.size()<perPage;++it)visible.emplace_back(it->first,it->second);
        const bool columns=pins!=visible||!initialized;
        const bool admitted=physicalPatchAdmitted(p,snapshot);
        const bool ready=!suspended&&bank.routingReady()&&snapshot.getProperty("driverReadbackStale",false)!=juce::var(true)&&admitted;
        const Context stamp{p.epoch,p.workspace,p.revision,p.roster,ready};
        std::vector<Row> fresh;fresh.reserve(p.channels.size());
        const auto acceptedRows=snapshot.getProperty("graph",{}).getProperty("channels",{});
        std::unordered_map<std::uint64_t,juce::var> sources;
        if(const auto* accepted=acceptedRows.getArray()){
            sources.reserve(static_cast<size_t>(accepted->size()));
            for(const auto& row:*accepted)if(const auto id=decimalId(row.getProperty("id",{})))
                sources.try_emplace(*id,row.getProperty("source",{}));
        }
        if(output){
            const auto playbackRows=snapshot.getProperty("externalOutputs",{});
            for(const auto& c:p.channels){
                if(!c.known)continue;
                const bool main=c.role=="MAIN",monitor=c.role=="MONITOR";
                const bool bus=main||monitor;
                if(!bus&&c.role!="INPUT"&&c.role!="GROUP"&&c.role!="FX_RETURN")continue;
                const auto ext=physicalRow(playbackRows,c.id,"channelId");
                const auto pair=bus?busPairReadback(snapshot,monitor):juce::var{};
                const auto left=bus?(pair.isArray()&&pair.size()==2?pair[0]:juce::var{}):ext.getProperty("physicalLeft",{});
                const auto right=bus?(pair.isArray()&&pair.size()==2?pair[1]:juce::var{}):ext.getProperty("physicalRight",{});
                const auto pin=[&](const juce::var& v){return admitted&&v.isInt()&&installed.contains(int(v))?int(v):-1;};
                const int l=pin(left),r=pin(right);
                const bool bound=l>=0&&r>=0&&l!=r;
                const auto external=ext.getProperty("status",{}).toString();
                const bool resolved=bus?bound:bound&&(external=="LIVE"||external=="ASSIGNED_SILENT");
                const auto active=snapshot.getProperty("device",{}).getProperty("outputArmed",{})==juce::var(true);
                const bool canEdit=ready&&(bus?!busPairs(p,snapshot,monitor).empty():
                    !physicalChoices(p,snapshot,c.id,true).empty()&&!hasLogicalOutputReference(snapshot,c.id));
                const auto source=resolved?juce::String(l+1)+"/"+juce::String(r+1)+" · "+installed.at(l)+" + "+installed.at(r):
                    !admitted?juce::String("Unavailable"):bus||ext.isObject()?juce::String("Needs remap"):juce::String("None");
                fresh.push_back({c.id,c.name,source,resolved?(active&&(bus||external=="LIVE")?"Assigned":"Muted / silent"):
                    ext.isObject()?"Review":juce::String{},resolved?l:-1,resolved?r:-1,canEdit,
                    main?juce::String("MAIN"):monitor?juce::String("MONITOR"):juce::String{}});
            }
            std::stable_partition(fresh.begin(),fresh.end(),[](const auto& row){return row.bus.isNotEmpty();});
        }else for(const auto& c:p.channels){
            if(c.role!="INPUT"||!c.known)continue;
            const auto hit=sources.find(c.id);
            const auto source=hit==sources.end()?juce::var{}:hit->second;
            const bool pending=bank.inputMatrixPending(c.id)||
                source.getProperty("requestedSwitchTicket",{}).toString()!=source.getProperty("appliedSwitchTicket",{}).toString();
            const auto mark=[&](const char* key){
                const auto id=source.getProperty(key,{}).toString();if(!id.startsWith("in:"))return -1;
                const auto n=id.substring(3);
                if(n.isEmpty()||n.length()>2||!n.containsOnly("0123456789"))return -1;
                return n.getIntValue();
            };
            const bool remap=source.getProperty("bindingState",{})==juce::var("NEEDS_REMAP");
            fresh.push_back({c.id,c.name,c.source.isNotEmpty()?c.source:juce::String("None"),
                pending?"Pending":p.logicalOnly?"Offline":remap?"Review":juce::String{},
                remap?-1:mark("portId"),remap?-1:mark("portIdRight"),ready&&!pending,{},
                !suspended&&!pending&&bank.matrixInternalSourceEditable(c.id)});
        }
        if(columns){
            initialized=true;pins=std::move(visible);
            auto& h=table.getHeader();h.removeAllColumns();h.addColumn(output?"Mixer output":"Mixer input",1,150);
            for(size_t n=0;n<pins.size();++n){
                const auto& [pin,name]=pins[n];
                h.addColumn(juce::String(pin+1)+" / "+name,int(n)+2,85);
            }
            h.addColumn("Source / pair",sourceColumn(),220);h.addColumn("Status",statusColumn(),90);
            resized();
        }
        const bool bounded=total>perPage;
        previous.setVisible(bounded);next.setVisible(bounded);
        previous.setEnabled(page>0);next.setEnabled((page+1)*perPage<total);
        if(columns||stamp!=context||fresh!=rows){
            context=stamp;rows=std::move(fresh);resized();table.updateContent();table.repaint();repaint();
        }
    }
    void resized()override{
        auto a=getLocalBounds();auto info=a.removeFromTop(output?83:46);
        if(!output&&total==0)chooseDevice.setBounds(info.removeFromRight(160).reduced(0,8));
        next.setBounds(info.removeFromRight(33).withSizeKeepingCentre(28,28));previous.setBounds(info.removeFromRight(33).withSizeKeepingCentre(28,28));
        table.setBounds(a.withHeight(std::min(a.getHeight(),38+35*static_cast<int>(rows.size()))));
        if(initialized){
            const int count=static_cast<int>(pins.size()),available=std::max(0,a.getWidth()-12);
            const int nameWidth=output?juce::jlimit(74,112,available/7):juce::jlimit(82,176,available/5);
            const int statusWidth=output?120:80;
            const int sourceWidth=juce::jlimit(127,190,available*27/100);
            const int pinWidth=juce::jlimit(44,105,(available-nameWidth-statusWidth-sourceWidth)/std::max(1,count));
            auto& h=table.getHeader();
            h.setColumnWidth(1,nameWidth);h.setColumnWidth(sourceColumn(),sourceWidth);
            h.setColumnWidth(statusColumn(),statusWidth);
            for(int i=0;i<count;++i)h.setColumnWidth(i+2,pinWidth);
        }
    }
    void paint(juce::Graphics& g)override{
        g.setFont(juce::FontOptions(12.f));g.setColour(juce::Colour(0xffd0e0e6));
        g.drawText(output?"Output patch matrix":"Input patch matrix",0,0,getWidth(),21,juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xffa4c4d0));
        const bool internal=std::any_of(rows.begin(),rows.end(),[](const auto& row){return row.internal;});
        const bool inputPending=!output&&std::any_of(rows.begin(),rows.end(),
            [](const auto& row){return row.status=="Pending";});
        const auto hint=inputPending?"Applying input patch...":context.ready?(output?(sharedOutputs?
            "MAIN uses the selected Windows device. Per-channel EXT needs a compatible ASIO pair.":"Select a compatible output pair."):
            (total==0?"No hardware inputs enabled. You can still choose an internal source or application.":"Click a pin or open Source / pair.")):
            internal?"Choose an internal source. Physical pins need a verified audio route.":"Waiting for verified routing or a pending change.";
        g.drawFittedText(hint,0,21,std::max(0,getWidth()-(chooseDevice.isVisible()?171:70)),22,juce::Justification::centredLeft,1);
    }
private:
    struct Context{
        std::uint64_t epoch=0,workspace=0,revision=0,roster=0;bool ready=false;
        bool operator==(const Context&)const=default;
    };
    struct Row{
        std::uint64_t id;juce::String name,source,status;int left,right;bool editable;juce::String bus;
        bool internal=false;
        bool operator==(const Row&)const=default;
    };
    struct CellButton final:juce::TextButton{
        std::function<void()> onInputContext;
        void mouseDown(const juce::MouseEvent& e)override{
            if(e.mods.isPopupMenu()&&onInputContext){onInputContext();return;}
            juce::TextButton::mouseDown(e);
        }
    };
    NativeMixerBank& bank;
    const bool output;
    NativePanelLook look;
    juce::TableListBox table;
    PopupGlyphButton previous{PopupGlyph::previous,"Previous pins"},next{PopupGlyph::next,"Next pins"};
    juce::TextButton chooseDevice{"Choose input device…"};
    static constexpr size_t perPage=6;
    size_t page=0,total=0;
    bool initialized=false,suspended=false,sharedOutputs=false;
    Context context;
    std::vector<std::pair<int,juce::String>> pins;
    std::vector<Row> rows;
    int sourceColumn()const{return static_cast<int>(pins.size())+2;}
    int statusColumn()const{return sourceColumn()+1;}
    int getNumRows()override{return static_cast<int>(rows.size());}
    void paintRowBackground(juce::Graphics& g,int row,int w,int h,bool selected)override{
        g.setColour(juce::Colour(selected?0xff263742:row%2?0xff292e32:0xff2f3336));g.fillRect(0,0,w,h);
    }
    void paintCell(juce::Graphics& g,int n,int col,int w,int h,bool)override{
        if(n<0||size_t(n)>=rows.size()||(col!=1&&col!=statusColumn()))return;
        g.setColour(juce::Colour(0xffd3dfe5));g.setFont(juce::FontOptions(11.f));
        g.drawText(col==1?rows[size_t(n)].name:rows[size_t(n)].status,5,0,w-10,h,juce::Justification::centredLeft,true);
    }
    juce::Component* refreshComponentForCell(int n,int col,bool,juce::Component* old)override{
        if(n<0||size_t(n)>=rows.size()||col<2||col>sourceColumn()){delete old;return nullptr;}
        auto* b=static_cast<CellButton*>(old);
        if(!b)b=new CellButton();
        const auto r=rows[size_t(n)];const auto stamp=context;
        const bool source=col==sourceColumn();
        const int pin=source?-1:pins[size_t(col-2)].first;
        const bool selected=!source&&(pin==r.left||pin==r.right);
        panelLcd(*b,source);
        b->setButtonText(source?r.source:selected?(r.right<0?"M":pin==r.left?"L":"R"):"");
        b->setTitle(r.name+(source?" source / pair":" pin "+juce::String(pin+1)));
        b->setComponentID(juce::String(output?"audio.out.":"audio.in.")+decimalText(r.id)+(source?".source":".pin."+juce::String(pin)));
        b->setColour(juce::TextButton::buttonColourId,juce::Colour(selected?0xff316680:0xff152832));
        // Shared Windows output pins are readback, not routable pairs.
        // MAIN's source cell links to the real device selector instead.
        const bool deviceLink=source&&output&&r.bus=="MAIN"&&!suspended&&bool(onMainOutput);
        b->setEnabled(r.editable||(source&&r.internal)||deviceLink);
        b->setTooltip(deviceLink?"Choose the MAIN playback device":source&&output&&!r.editable?
                      "No compatible physical output pair":juce::String{});
        b->onInputContext={};
        if(!output&&(r.editable||r.internal))
            b->onInputContext=[safe=juce::Component::SafePointer<NativeAudioInputMatrix>(this),id=r.id,stamp,b]{
                if(safe&&safe->isShowing())
                    safe->bank.openMatrixInputChoices(id,*b,stamp.epoch,stamp.workspace,stamp.revision,stamp.roster);
            };
        b->onClick=[safe=juce::Component::SafePointer<NativeAudioInputMatrix>(this),id=r.id,bus=r.bus,stamp,pin,b,deviceLink]{
            if(!safe||!safe->isShowing())return;
            if(deviceLink){if(safe->onMainOutput)safe->onMainOutput(*b);return;}
            if(safe->output)safe->bank.openPinCrosspoint(id,true,pin,bus,*b,stamp.epoch,stamp.workspace,stamp.revision,stamp.roster);
            else if(pin<0)safe->bank.openMatrixInputChoices(id,*b,stamp.epoch,stamp.workspace,stamp.revision,stamp.roster);
            else if(safe->bank.commitMatrixInput(id,pin,stamp.epoch,stamp.workspace,stamp.revision,stamp.roster))safe->refresh();
        };
        return b;
    }
};
}
