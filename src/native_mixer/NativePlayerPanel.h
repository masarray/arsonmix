// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeAuxiliaryPanels.h"
#include <map>
namespace armix::native_mixer {
// Accepted PlayerStateProjection is the sole library/transport model.
// Large track collections use a virtualized list, not per-song components.
class NativePlayerPanel final:public juce::Component,private juce::ListBoxModel{
public:
    explicit NativePlayerPanel(const HardwareArtwork& a):art(a){
        setLookAndFeel(&look);setOpaque(true);
        for(auto* b:{&play,&pause,&stop,&next,&previous,&add,&folder,&output,&tracksTab,&queueTab,&catalogueTab,&edit,&setApply,&keyMinus,&keyPlus,&tempoMinus,&tempoPlus,&pitchReset,&cueIn,&cueOut,&cueGo,&cueClear,&loop,&autoNext})addAndMakeVisible(*b);
        panelPrimary(play);panelDanger(stop);panelTab(tracksTab,true);
        addAndMakeVisible(sets);addAndMakeVisible(setName);addAndMakeVisible(volume);addAndMakeVisible(seek);addAndMakeVisible(fade);
        setName.setInputRestrictions(64);setName.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff11191d));setName.setColour(juce::TextEditor::textColourId,juce::Colour(0xffdce7eb));
        for(auto* s:{&volume,&seek}){s->setSliderStyle(juce::Slider::LinearHorizontal);s->setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);}
        volume.setRange(0.,100.,1.);seek.setRange(0.,1.,.01);
        volume.onDragStart=[this]{volumeDragging=true;lastVolumeDispatch=0;};
        volume.onDragEnd=[this]{send("playerVolume",volume.getValue());volumeDragging=false;sync();};
        volume.onValueChange=[this]{if(updatingControls)return;const auto now=juce::Time::getMillisecondCounter();if(!volumeDragging||now-lastVolumeDispatch>=32){lastVolumeDispatch=now;send("playerVolume",volume.getValue());}};
        seek.onDragStart=[this]{seekGeneration=transport().getProperty("generation",{}).toString();};
        seek.onDragEnd=[this]{if(seekGeneration.isNotEmpty()&&seekGeneration==transport().getProperty("generation",{}).toString())send("playerSeek",seek.getValue());seekGeneration.clear();sync();};
        seek.onValueChange=[this]{if(!updatingControls&&!seek.isMouseButtonDown()&&seekGeneration.isEmpty())send("playerSeek",seek.getValue());};
        for(int v:{0,180,500,1500})fade.addItem(juce::String(v)+" ms",v+1);
        fade.onChange=[this]{if(fade.getSelectedId()>0)send("playerFadeMs",fade.getSelectedId()-1);};
        play.onClick=[this]{send("playerPlay");};pause.onClick=[this]{send("playerPause");};stop.onClick=[this]{send("playerStop");};next.onClick=[this]{send("playerNext");};
        previous.onClick=[this]{const auto i=int(state.getProperty("current",-1))-1;if(i>=0)send("playerPlayNow",i);};
        add.onClick=[this]{send("playerAdd");};folder.onClick=[this]{send("playerAddFolder");};output.onClick=[this]{send("playerChooseOutput");};
        keyMinus.onClick=[this]{send("playerKeyStep",-1);};keyPlus.onClick=[this]{send("playerKeyStep",1);};tempoMinus.onClick=[this]{send("playerTempoStep",-1);};tempoPlus.onClick=[this]{send("playerTempoStep",1);};pitchReset.onClick=[this]{send("playerPitchTempoReset");};
        cueIn.onClick=[this]{send("playerCueIn");};cueOut.onClick=[this]{send("playerCueOut");};cueGo.onClick=[this]{send("playerCueGoIn");};cueClear.onClick=[this]{send("playerCueClear");};loop.onClick=[this]{send("playerLoopToggle",!bool(state.getProperty("loopAB",false)));};
        autoNext.onClick=[this]{send("playerPlaybackMode",!bool(state.getProperty("autoNext",false)));};
        sets.onChange=[this]{if(sets.getSelectedId()>0)send("playerSelectSetlist",sets.getSelectedId()-1);};
        setApply.onClick=[this]{if(setName.getText().trim().isNotEmpty())send("playerRenameSetlist",setName.getText().trim());};
        tracksTab.onClick=[this]{view(0);};queueTab.onClick=[this]{view(1);};catalogueTab.onClick=[this]{view(2);send("playerCatalogue");};
        edit.onClick=[this]{showActions();};
        list.setModel(this);list.setRowHeight(28);list.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff172025));addAndMakeVisible(list);sync();
    }
    ~NativePlayerPanel()override{list.setModel(nullptr);setLookAndFeel(nullptr);}
    std::function<void(const juce::var&)> dispatch;
    void receive(const juce::String& event,const juce::var& v){
        if(event=="arMixPlayerCatalogue"){catalogue=v.getProperty("rows",{});if(mode==2)refreshList();return;}
        if(event=="arMixPlayerActivity"){activity=v;repaint();return;}
        if(event=="arMixPlayerMediaReset"){media.clear();list.repaint();return;}
        if(event=="arMixPlayerMedia"){const auto rows=v.getProperty("rows",{});if(auto* a=rows.getArray())for(const auto& row:*a)if(row.getProperty("catalogId",{}).isInt())media[int(row.getProperty("catalogId",0))]=row;list.repaint();return;}
        if(event!="arMixPlayerState"||v.getProperty("schema",{})!=juce::var("arsonmix.player.v1"))return;
        const auto oldSet=state.getProperty("activeSetlist",{});state=v;
        const auto t=v.getProperty("tracks",{}),q=v.getProperty("queue",{}),s=v.getProperty("setlists",{});
        bool changed=false;
        if(t.isArray()){tracks=t;changed=true;}else if(oldSet!=v.getProperty("activeSetlist",{})){tracks=juce::var{};changed=true;}
        if(q.isArray()){queue=q;changed=true;}
        if(s.isArray()){
            setRows=s;sets.clear(juce::dontSendNotification);for(const auto& row:*s.getArray())sets.addItem(row.getProperty("name",{}).toString(),int(row.getProperty("id",0))+1);
            if(!setName.hasKeyboardFocus(true)||oldSet!=v.getProperty("activeSetlist",{}))for(const auto& row:*s.getArray())if(row.getProperty("id",{})==v.getProperty("activeSetlist",{}))setName.setText(row.getProperty("name","").toString(),false);
        }
        sets.setSelectedId(int(v.getProperty("activeSetlist",-1))+1,juce::dontSendNotification);
        if(changed)refreshList();else list.repaint();sync();repaint();
    }
    void reset(){state=tracks=queue=catalogue=activity=setRows=juce::var{};seekGeneration.clear();media.clear();volumeDragging=false;sets.clear(juce::dontSendNotification);setName.clear();refreshList();sync();}
    void resized()override{
        auto a=getLocalBounds().reduced(10);a.removeFromTop(108);auto row=a.removeFromTop(24);seek.setBounds(row);
        row=a.removeFromTop(30);split(row,{&previous,&play,&pause,&stop,&next});
        row=a.removeFromTop(28);volume.setBounds(row.removeFromLeft(row.getWidth()*2/3));output.setBounds(row.reduced(2));
        row=a.removeFromTop(28);split(row,{&keyMinus,&keyPlus,&tempoMinus,&tempoPlus,&pitchReset});
        row=a.removeFromTop(28);split(row,{&cueIn,&cueOut,&cueGo,&cueClear,&loop});
        row=a.removeFromTop(28);autoNext.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2));fade.setBounds(row.reduced(2));
        row=a.removeFromTop(28);split(row,{&add,&folder});
        row=a.removeFromTop(28);sets.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2));setApply.setBounds(row.removeFromRight(65).reduced(2));setName.setBounds(row.reduced(2));
        row=a.removeFromTop(29);split(row,{&tracksTab,&queueTab,&catalogueTab,&edit});
        a.removeFromBottom(38);list.setBounds(a);
    }
    void paint(juce::Graphics& g)override{
        art.drawUtilityMetal(g,getLocalBounds());auto a=getLocalBounds().reduced(10);auto t=transport();
        g.setColour(juce::Colour(0xffe2e9eb));g.setFont(juce::FontOptions(14.f,juce::Font::bold));g.drawText("ARSON PLAYER",a.removeFromTop(23),juce::Justification::centredLeft,true);
        auto display=a.removeFromTop(82);art.drawUtilityMetal(g,display,true);display.reduce(7,3);
        g.setColour(juce::Colour(0xffdce7eb));g.setFont(juce::FontOptions(12.f));g.drawText(t.getProperty("title","No music selected").toString(),display.removeFromTop(19),juce::Justification::centredLeft,true);
        auto wave=display.removeFromTop(29);const auto samples=t.getProperty("waveform",{});
        const auto duration=double(t.getProperty("durationSeconds",0)),position=double(t.getProperty("currentSeconds",0));
        if(auto* data=samples.getArray();data&&!data->isEmpty()){for(int i=0;i<data->size();++i){const auto x=wave.getX()+i*wave.getWidth()/data->size();const auto v=juce::jlimit(0.,1.,double((*data)[i])/65535.);const auto height=float(v*wave.getHeight());g.setColour(juce::Colour(duration>0&&double(i)/data->size()<=position/duration?0xff77d3dc:0xff596f78));g.drawVerticalLine(x,float(wave.getCentreY())-height*.5f,float(wave.getCentreY())+height*.5f);}}
        g.setFont(juce::FontOptions(10.f));g.setColour(juce::Colour(0xffb9cbd1));
        g.drawText(t.getProperty("state","EMPTY").toString()+" · "+auxMetric(t.getProperty("currentSeconds",{}),1," s")+" / "+auxMetric(t.getProperty("durationSeconds",{}),1," s")+" · KEY "+t.getProperty("keySemitones",0).toString()+" · TEMPO "+t.getProperty("tempoPercent",100).toString()+"%",display,juce::Justification::centredLeft,true);
        g.setColour(juce::Colour(0xffd6b77b));g.drawFittedText(state.getProperty("error",t.getProperty("error","")).toString(),getLocalBounds().reduced(12).removeFromBottom(35),juce::Justification::centredLeft,2);
    }
private:
    const HardwareArtwork& art;NativePanelLook look;juce::ListBox list;
    juce::TextButton play{"PLAY"},pause{"PAUSE"},stop{"STOP"},next{"NEXT"},previous{"PREV"},add{"ADD MUSIC"},folder{"ADD FOLDER"},output{"CHOOSE OUTPUT"},tracksTab{"SETLIST"},queueTab{"QUEUE"},catalogueTab{"LIBRARY"},edit{"ACTIONS"},setApply{"RENAME"},keyMinus{"KEY −"},keyPlus{"KEY +"},tempoMinus{"TEMPO −"},tempoPlus{"TEMPO +"},pitchReset{"RESET"},cueIn{"SET IN"},cueOut{"SET OUT"},cueGo{"GO IN"},cueClear{"CLEAR"},loop{"LOOP A/B"},autoNext{"AUTO NEXT"};
    juce::ComboBox sets,fade;juce::TextEditor setName;juce::Slider volume,seek;juce::var state,tracks,queue,catalogue,activity,setRows;int mode=0;juce::String seekGeneration;std::map<int,juce::var> media;bool volumeDragging=false,updatingControls=false;juce::uint32 lastVolumeDispatch=0;
    static void split(juce::Rectangle<int> a,std::initializer_list<juce::Component*> controls){int n=int(controls.size());for(auto* c:controls)c->setBounds(a.removeFromLeft(a.getWidth()/n--).reduced(2));}
    juce::var transport()const{return state.getProperty("transport",{});}
    const juce::var& items()const{return mode==0?tracks:mode==1?queue:catalogue;}
    juce::var item(int row)const{const auto& a=items();return a.isArray()&&row>=0&&row<a.size()?a[row]:juce::var{};}
    void send(const char* action,const juce::var& value={}){if(dispatch){auto q=auxiliaryCommand(action);q.getDynamicObject()->setProperty("value",value);dispatch(q);}}
    void view(int v){mode=v;panelTab(tracksTab,v==0);panelTab(queueTab,v==1);panelTab(catalogueTab,v==2);refreshList();}
    void refreshList(){list.updateContent();list.repaint();if(mode==0)list.selectRow(int(state.getProperty("selected",-1)),false,true);}
    void sync(){juce::ScopedValueSetter<bool> guard(updatingControls,true);const auto t=transport();const bool ready=state.isObject(),has=tracks.isArray()&&tracks.size()>0,pending=int(state.getProperty("pending",-1))>=0;
        const auto phase=t.getProperty("state","EMPTY").toString();
        play.setEnabled(ready&&has&&!pending);pause.setEnabled(ready&&phase=="PLAYING");stop.setEnabled(ready);next.setEnabled(has&&!pending);previous.setEnabled(!pending&&int(state.getProperty("current",-1))>0);
        add.setEnabled(ready&&!bool(state.getProperty("libraryBusy",false)));folder.setEnabled(add.isEnabled());sets.setEnabled(ready&&!pending);setApply.setEnabled(ready);
        output.setEnabled(bool(state.getProperty("chooseOutput",false)));for(auto* b:{&keyMinus,&keyPlus,&tempoMinus,&tempoPlus,&pitchReset,&cueIn,&cueOut,&cueGo,&cueClear,&loop})b->setEnabled(has&&!pending);
        panelTab(loop,bool(state.getProperty("loopAB",false)));panelTab(autoNext,bool(state.getProperty("autoNext",false)));autoNext.setEnabled(ready&&!pending);
        fade.setSelectedId(int(state.getProperty("crossfadeMs",180))+1,juce::dontSendNotification);fade.setEnabled(ready&&!pending);
        const auto duration=double(t.getProperty("durationSeconds",0));seek.setEnabled(duration>0&&!pending);
        if(seekGeneration.isEmpty()&&!seek.isMouseButtonDown()){seek.setRange(0.,juce::jmax(.01,duration),.01);seek.setValue(double(t.getProperty("currentSeconds",0)),juce::dontSendNotification);}
        volume.setEnabled(ready);if(!volumeDragging&&!volume.isMouseButtonDown())volume.setValue(double(t.getProperty("volumePercent",50)),juce::dontSendNotification);
    }
    int getNumRows()override{return items().isArray()?items().size():0;}
    void paintListBoxItem(int row,juce::Graphics& g,int w,int h,bool selected)override{
        const auto v=item(row);if(!v.isObject())return;
        const bool current=mode==0&&row==int(state.getProperty("current",-1));
        g.fillAll(juce::Colour(current?0xff254750:selected?0xff35454d:row%2?0xff222b30:0xff293237));g.setColour(juce::Colour(current?0xff9de1e8:0xffdce7eb));g.setFont(juce::FontOptions(11.f));
        auto title=v.getProperty("title","").toString();const auto it=media.find(int(v.getProperty("catalogId",-1)));if(it!=media.end()){const auto artist=it->second.getProperty("artist","").toString();title=it->second.getProperty("title",title).toString();if(artist.isNotEmpty())title+=" · "+artist;}if(bool(v.getProperty("missing",false)))title+=" · MISSING";
        g.drawText(juce::String(row+1),6,0,25,h,juce::Justification::centredLeft,true);g.drawText(title,33,0,juce::jmax(0,w-39),h,juce::Justification::centredLeft,true);
    }
    void listBoxItemClicked(int row,const juce::MouseEvent&)override{if(mode==0&&item(row).isObject())send("playerSelect",row);}
    void listBoxItemDoubleClicked(int row,const juce::MouseEvent&)override{if(mode==0&&item(row).isObject()&&!bool(item(row).getProperty("missing",false)))send("playerPlayNow",row);}
    void showActions(){
        const int row=list.getSelectedRow(),set=int(state.getProperty("activeSetlist",-1)),revision=int(state.getProperty("queueRevision",-1)),v=mode;
        const auto chosen=item(row),previous=items();juce::PopupMenu menu;
        menu.addItem(1,"New setlist");menu.addItem(2,"Delete current setlist (confirm)",setRows.size()>1);menu.addItem(3,"Undo remove",bool(state.getProperty("canUndoRemove",false)));
        menu.addSeparator();if(v==0){menu.addItem(4,"Play now",chosen.isObject()&&!bool(chosen.getProperty("missing",false)));menu.addItem(5,"Play next",chosen.isObject());menu.addItem(6,"Add to queue",chosen.isObject());menu.addItem(7,"Move earlier",row>0);menu.addItem(8,"Move later",row>=0&&row+1<getNumRows());menu.addItem(9,"Remove song (confirm)",chosen.isObject());menu.addItem(10,"Locate missing file",chosen.isObject()&&bool(chosen.getProperty("missing",false)));menu.addItem(11,"Toggle favorite",chosen.getProperty("catalogId",{}).isInt());}
        if(v==1){menu.addItem(12,"Remove queue entry",chosen.isObject());menu.addItem(13,"Move earlier",row>0);menu.addItem(14,"Move later",row>=0&&row+1<getNumRows());}
        if(v==2)menu.addItem(15,"Add to current setlist",chosen.getProperty("catalogId",{}).isInt());
        menu.addSeparator();menu.addItem(16,"Repeat one");menu.addItem(17,"Repeat all");menu.addItem(18,"Stop after song");menu.addItem(19,"Clear history");menu.addItem(23,"Refresh media metadata");if(v==0&&chosen.getProperty("catalogId",{}).isInt()){menu.addItem(20,"After track: follow setlist");menu.addItem(21,"After track: stop");menu.addItem(22,"After track: continue");}
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&edit),[safe=juce::Component::SafePointer<NativePlayerPanel>(this),row,set,revision,v,chosen,previous](int n){
            if(!safe||!safe->isShowing()||n==0||safe->mode!=v||int(safe->state.getProperty("activeSetlist",-1))!=set)return;
            if(n==1)return safe->send("playerNewSetlist");if(n==2)return safe->send("playerDeleteSetlist",set);if(n==3)return safe->send("playerUndoRemove");
            if(n==16||n==17)return safe->send("playerRepeat",n-15);if(n==18)return safe->send("playerPlaybackMode",false);if(n==19)return safe->send("playerClearHistory");if(n==23)return safe->send("playerMediaRefresh");
            if(!chosen.isObject()||juce::JSON::toString(previous,true)!=juce::JSON::toString(safe->items(),true))return;
            if(n==4)return safe->send("playerPlayNow",row);if(n==5)return safe->send("playerQueueNext",row);if(n==6)return safe->send("playerQueueAppend",row);if(n==9)return safe->send("playerRemoveSong",row);
            if(n==10){safe->send("playerSelect",row);return safe->send("playerRelink");}
            auto value=juce::var(new juce::DynamicObject());auto* obj=value.getDynamicObject();
            if(n==11){const auto id=chosen.getProperty("catalogId",{}),favorites=safe->activity.getProperty("favorites",{});obj->setProperty("id",id);obj->setProperty("enabled",!favorites.isArray()||!favorites.getArray()->contains(id));return safe->send("playerFavorite",value);}
            if(n>=20&&n<=22){obj->setProperty("id",chosen.getProperty("catalogId",{}));obj->setProperty("index",row);obj->setProperty("set",set);obj->setProperty("mode",n-21);return safe->send("playerAutoAfter",value);}
            if(n==15){obj->setProperty("id",chosen.getProperty("catalogId",{}));obj->setProperty("set",set);return safe->send("playerCatalogueAdd",value);}
            obj->setProperty("from",row);obj->setProperty("to",row+((n==7||n==13)?-1:1));obj->setProperty("revision",revision);
            if(n==7||n==8)return safe->send("playerMoveSong",value);
            if(int(safe->state.getProperty("queueRevision",-1))!=revision)return;
            if(n==12)return safe->send("playerQueueRemove",value);if(n==13||n==14)return safe->send("playerQueueMove",value);
        });
    }
};
}
