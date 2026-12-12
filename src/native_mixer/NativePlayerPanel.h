// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeAuxiliaryPanels.h"
#include "PlayerPrismArtwork.h"
#include <map>
namespace armix::native_mixer {
// Accepted PlayerStateProjection is the sole library/transport model.
// Large track collections use a virtualized list, not per-song components.
class NativePlayerPanel final:public juce::Component,private juce::ListBoxModel{
    class PrismLook final:public NativePanelLook {
        void drawLinearSlider(juce::Graphics& g,int x,int y,int w,int h,float sliderPos,
            float,float,juce::Slider::SliderStyle style,juce::Slider& slider) override {
            if(style!=juce::Slider::LinearHorizontal)return;
            const float centre=float(y)+float(h)*.5f;
            const float start=float(x)+4.f,end=juce::jmax(start,float(x+w)-4.f);
            const float knob=juce::jlimit(start,end,sliderPos);
            g.setColour(juce::Colour(0xff55656b));
            g.fillRoundedRectangle({start,centre-1.f,end-start,2.f},1.f);
            g.setColour(juce::Colour(slider.isEnabled()?0xff8acdb9:0xff718a85));
            g.fillRoundedRectangle({start,centre-1.f,knob-start,2.f},1.f);
            prism::disc(g,{knob-5.f,centre-5.f,10.f,10.f},slider.isEnabled(),
                slider.isMouseOver()||slider.hasKeyboardFocus(false),slider.isMouseButtonDown(),false);
        }
    };
    class OpticalKey final:public juce::TextButton{
    public:
        OpticalKey(const char* label,const char* svg,int length,int designSize):
            juce::TextButton(label),size(designSize){
            if(auto xml=juce::parseXML(juce::String::fromUTF8(svg,length)))glyph=juce::Drawable::createFromSVG(*xml);
            setTitle(label);setTooltip(label);
        }
        void showPause(bool on){if(pausedFace!=on){pausedFace=on;setTitle(on?"Pause":"Play");repaint();}}
    private:
        const int size;
        std::unique_ptr<juce::Drawable> glyph;
        bool pausedFace=false;
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            const auto b=getLocalBounds().toFloat().reduced(1.f);
            if(b.isEmpty())return;
            const auto opacity=isEnabled()?1.f:.56f;
            const auto d=prism::disc(g,b,isEnabled(),hover||hasKeyboardFocus(false),down,pausedFace||getToggleState());
            const float glyphSize=juce::jmin(d.getWidth()*.53f,float(size)*1.38f);
            const auto target=d.withSizeKeepingCentre(glyphSize,glyphSize);
            if(pausedFace){
                g.setColour(juce::Colour(0xffe5f7f7).withAlpha(opacity));
                g.fillRoundedRectangle(target.withSizeKeepingCentre(3,14).translated(-3,0),1);
                g.fillRoundedRectangle(target.withSizeKeepingCentre(3,14).translated(3,0),1);
            }else if(glyph)glyph->drawWithin(g,target,juce::RectanglePlacement::centred,opacity);
        }
    };
    // Player's small controls are optical glass, not the mixer's metal keys.
    // Keep them as real Buttons for pointer, focus, keyboard and accessibility.
    class GlassKey final:public juce::TextButton{
    public:
        enum class Ink { label, minus, plus, reset, folder, dots };
        GlassKey(const char* label,Ink ink=Ink::label):juce::TextButton(label),mark(ink){}
    private:
        Ink mark;
        void paintButton(juce::Graphics& g,bool hover,bool down) override{
            const auto b=getLocalBounds().toFloat().reduced(1.f);
            const bool selected=getToggleState(),focus=hasKeyboardFocus(false);
            if(selected||hover||down||focus){
                const auto top=juce::Colour(down?0xff3d666d:selected?0xff31535b:0xff29444b);
                g.setGradientFill(juce::ColourGradient(top,0,b.getY(),
                    juce::Colour(0xff243740),0,b.getBottom(),false));
                g.fillRoundedRectangle(b,5.f);
            }
            g.setColour(juce::Colour(selected?0xffd1f4ed:0xffb6cbd2).withAlpha(isEnabled()?1.f:.58f));
            const auto x=b.getCentreX(),y=b.getCentreY();
            switch(mark){
                case Ink::label:
                    g.setFont(juce::FontOptions(11.f,selected?juce::Font::bold:juce::Font::plain));
                    g.drawFittedText(getButtonText(),getLocalBounds().reduced(3,0),juce::Justification::centred,1);
                    break;
                case Ink::minus: case Ink::plus:
                    g.drawLine(x-4,y,x+4,y,1.f);
                    if(mark==Ink::plus)g.drawLine(x,y-4,x,y+4,1.f);
                    break;
                case Ink::reset:{
                    juce::Path p;p.addCentredArc(x,y,4.f,4.f,0,-1.1f,4.8f,true);
                    p.startNewSubPath(x-4,y-4);p.lineTo(x-4,y-.5f);p.lineTo(x-.5f,y-.5f);
                    g.strokePath(p,juce::PathStrokeType(1.f));break;
                }
                case Ink::folder:{
                    juce::Path p;p.startNewSubPath(x-6,y+4);p.lineTo(x-6,y-5);
                    p.lineTo(x-1,y-5);p.lineTo(x+1,y-3);p.lineTo(x+6,y-3);
                    p.lineTo(x+6,y+4);p.closeSubPath();p.startNewSubPath(x-6,y-.5f);p.lineTo(x+6,y-.5f);
                    g.strokePath(p,juce::PathStrokeType(1.f));break;
                }
                case Ink::dots:
                    for(float dx:{-3.f,0.f,3.f})g.fillEllipse(x+dx-.65f,y-.65f,1.3f,1.3f);
                    break;
            }
        }
    };

public:
    static constexpr int opticalWindowWidth=452,opticalWindowHeight=684,opticalTitleHeight=44;
    static constexpr int opticalCompactHeight=390; // window, including the shared caption
    static void paintPrismWindowSurface(juce::Graphics& g,juce::Rectangle<int> r,bool translucent){
        prism::surface(g,r.toFloat().reduced(translucent?1.f:0.f),translucent);
    }
    void setPrismWindowBacked(){
        prismWindowBacked=true;
        setOpaque(false); // The owned window paints the pane once behind us.
    }
    static void paintPrismWindowEdge(juce::Graphics& g,juce::Rectangle<int> r){prism::bezel(g,r.toFloat());}
    static void paintPrismCaption(juce::Graphics& g,const juce::String& title,int w,int h){
        prism::brand(g,{22.f,19.f,21.f,21.f});
        g.setColour(juce::Colour(0xfff2f5f3));g.setFont(juce::FontOptions(16.f,juce::Font::bold));
        g.drawFittedText(title,{51,6,juce::jmax(0,juce::jmin(w-112,171)),h},juce::Justification::centredLeft,1,.85f);
        if(w>=380){
            g.setColour(juce::Colour(0xffc3d1d1));g.setFont(juce::FontOptions(9.f,juce::Font::bold));
            g.drawFittedText("PRISM",{204,1,70,h},juce::Justification::centredLeft,1);
        }
    }
    explicit NativePlayerPanel(const HardwareArtwork&){
        setLookAndFeel(&look);setOpaque(true);
        const std::array<juce::Button*,19> controls{&pause,&add,&folder,&output,&tracksTab,&queueTab,&catalogueTab,&edit,&setApply,&keyMinus,&keyPlus,&tempoMinus,&tempoPlus,&pitchReset,&cueIn,&cueOut,&cueGo,&cueClear,&autoNext};
        for(auto* b:controls)addAndMakeVisible(*b);
        addAndMakeVisible(options);
        addAndMakeVisible(compactKey);compactKey.setTitle("Compact Player");
        compactKey.onClick=[this]{setCompact(!compact);};
        for(auto* b:{&previous,&stop,&play,&next,&loop})addAndMakeVisible(*b);
        pause.setVisible(false);
        panelTab(tracksTab,true);
        options.onClick=[this]{more=!more;resized();repaint();};
        addAndMakeVisible(sets);addAndMakeVisible(setName);addAndMakeVisible(volume);addAndMakeVisible(seek);addAndMakeVisible(fade);
        addAndMakeVisible(search);search.setTitle("Search music");
        search.setInputRestrictions(120);
        search.setTextToShowWhenEmpty("Search songs...",juce::Colour(0xffa8bbc4));
        search.setColour(juce::TextEditor::textColourId,juce::Colour(0xffe9f1f3));
        search.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff132127));
        search.setColour(juce::TextEditor::outlineColourId,juce::Colour(0xff567477));
        search.onTextChange=[this]{refreshList();};
        search.onEscapeKey=[this]{if(search.getText().isNotEmpty())search.clear();};
        setName.setInputRestrictions(64);setName.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff11191d));setName.setColour(juce::TextEditor::textColourId,juce::Colour(0xffdce7eb));
        for(auto* s:{&volume,&seek}){s->setSliderStyle(juce::Slider::LinearHorizontal);s->setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);}
        volume.setRange(0.,100.,1.);volume.setDoubleClickReturnValue(true,50.);seek.setRange(0.,1.,.01);
        volume.onDragStart=[this]{volumeDragging=true;lastVolumeDispatch=0;};
        volume.onDragEnd=[this]{send("playerVolume",volume.getValue());volumeDragging=false;sync();};
        volume.onValueChange=[this]{if(updatingControls)return;const auto now=juce::Time::getMillisecondCounter();if(!volumeDragging||now-lastVolumeDispatch>=32){lastVolumeDispatch=now;send("playerVolume",volume.getValue());}};
        seek.onDragStart=[this]{seekGeneration=transport().getProperty("generation",{}).toString();};
        seek.onDragEnd=[this]{if(seekGeneration.isNotEmpty()&&seekGeneration==transport().getProperty("generation",{}).toString())send("playerSeek",seek.getValue());seekGeneration.clear();sync();};
        seek.onValueChange=[this]{if(!updatingControls&&!seek.isMouseButtonDown()&&seekGeneration.isEmpty())send("playerSeek",seek.getValue());};
        for(int v:{0,180,500,1500})fade.addItem(juce::String(v)+" ms",v+1);
        fade.onChange=[this]{if(fade.getSelectedId()>0)send("playerFadeMs",fade.getSelectedId()-1);};
        play.onClick=[this]{send(transport().getProperty("state",{}).toString()=="PLAYING"?"playerPause":"playerPlay");};pause.onClick=[this]{send("playerPause");};stop.onClick=[this]{send("playerStop");};next.onClick=[this]{send("playerNext");};
        previous.onClick=[this]{const auto i=int(state.getProperty("current",-1))-1;if(i>=0)send("playerPlayNow",i);};
        add.setTitle("Add music");folder.setTitle("Add folder");edit.setTitle("Setlist options");options.setTitle("Playback controls");
        add.onClick=[this]{send("playerAdd");};folder.onClick=[this]{send("playerAddFolder");};output.onClick=[this]{send("playerChooseOutput");};
        keyMinus.setTitle("Key down");keyPlus.setTitle("Key up");
        tempoMinus.setTitle("Tempo down");tempoPlus.setTitle("Tempo up");pitchReset.setTitle("Reset key and tempo");
        keyMinus.onClick=[this]{send("playerKeyStep",-1);};keyPlus.onClick=[this]{send("playerKeyStep",1);};tempoMinus.onClick=[this]{send("playerTempoStep",-1);};tempoPlus.onClick=[this]{send("playerTempoStep",1);};pitchReset.onClick=[this]{send("playerPitchTempoReset");};
        cueIn.onClick=[this]{send("playerCueIn");};cueOut.onClick=[this]{send("playerCueOut");};cueGo.onClick=[this]{send("playerCueGoIn");};cueClear.onClick=[this]{send("playerCueClear");};loop.onClick=[this]{send("playerLoopToggle",!bool(state.getProperty("loopAB",false)));};
        autoNext.onClick=[this]{send("playerPlaybackMode",!bool(state.getProperty("autoNext",false)));};
        sets.onChange=[this]{if(sets.getSelectedId()>0)send("playerSelectSetlist",sets.getSelectedId()-1);};
        setApply.onClick=[this]{if(setName.getText().trim().isNotEmpty())send("playerRenameSetlist",setName.getText().trim());};
        tracksTab.onClick=[this]{view(0);};queueTab.onClick=[this]{view(1);};catalogueTab.onClick=[this]{view(2);send("playerCatalogue");};
        edit.onClick=[this]{showActions();};
        list.setModel(this);list.setRowHeight(28);list.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff1a272d));addAndMakeVisible(list);sync();
    }
    ~NativePlayerPanel()override{list.setModel(nullptr);setLookAndFeel(nullptr);}
    std::function<void(const juce::var&)> dispatch;
    std::function<void(bool)> onCompactChanged;
    bool isCompact() const noexcept{return compact;}
    void setCompact(bool nextMode){
        if(compact==nextMode)return;
        // Layout only. Keep the accepted transport, list selection, search,
        // seek gestures and subscription on the same live Player panel.
        compact=nextMode;
        compactKey.setButtonText(compact?"Show library":"Compact");
        compactKey.setTitle(compact?"Show library":"Compact Player");
        resized();repaint();
        if(onCompactChanged)onCompactChanged(compact);
        if(isShowing())compactKey.grabKeyboardFocus();
    }
    void showQueue(){view(1);}
    void receive(const juce::String& event,const juce::var& v){
        if(event=="arMixPlayerCatalogue"){catalogue=v.getProperty("rows",{});if(mode==2)refreshList();return;}
        if(event=="arMixPlayerActivity"){activity=v;return;}
        if(event=="arMixPlayerMediaReset"){media.clear();if(filtering)refreshList();else list.repaint();return;}
        if(event=="arMixPlayerMedia"){const auto rows=v.getProperty("rows",{});if(auto* a=rows.getArray())for(const auto& row:*a)if(row.getProperty("catalogId",{}).isInt())media[int(row.getProperty("catalogId",0))]=row;if(filtering)refreshList();else list.repaint();return;}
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
    void reset(){state=tracks=queue=catalogue=activity=setRows=juce::var{};seekGeneration.clear();media.clear();volumeDragging=false;sets.clear(juce::dontSendNotification);setName.clear();search.setText({},false);more=false;resized();refreshList();sync();}
    void resized()override{
        const int center=getWidth()/2;
        const bool optical=usesApprovedLayout();
        const int transportY=optical?270:y(245);
        const int diameter=optical?54:juce::jlimit(32,54,getHeight()/13);
        const int pitch=juce::jlimit(40,78,(getWidth()-diameter-52)/4);
        const std::array<juce::Button*,5> lenses{&previous,&stop,&play,&next,&loop};
        for(int i=0;i<int(lenses.size());++i)
            lenses[std::size_t(i)]->setBounds(center+(i-2)*pitch-diameter/2,
                transportY-diameter/2,diameter,diameter);
        if(optical) seek.setBounds(24,194,getWidth()-48,22);
        else seek.setBounds(59,y(194),std::max(0,getWidth()-118),getHeight()<700?12:20);
        auto key=band(280,344).reduced(8,6);
        auto left=key.removeFromLeft(key.getWidth()/2),right=key;
        auto step=[&](juce::Rectangle<int> r,juce::TextButton& minus,juce::TextButton& plus){
            r=r.withSizeKeepingCentre(r.getWidth(),23).translated(0,8);minus.setBounds(r.removeFromLeft(26));plus.setBounds(r.removeFromRight(26));
        };
        step(left,keyMinus,keyPlus);right.removeFromRight(25);step(right,tempoMinus,tempoPlus);
        pitchReset.setBounds(key.getRight()-24,y(303),24,23);
        for(auto* c:std::array<juce::Component*,9>{&tracksTab,&catalogueTab,&queueTab,&add,&folder,&edit,&sets,&list,&setApply})
            c->setVisible(!compact);
        compactKey.setBounds(13,y(353),88,23);
        const auto collection=y(459);
        options.setBounds(getWidth()-38,y(353),25,23);
        autoNext.setBounds(getWidth()-159,y(353),116,23);
        tracksTab.setBounds(13,collection+7,54,27);catalogueTab.setBounds(71,collection+7,62,27);queueTab.setBounds(140,collection+7,62,27);
        add.setBounds(getWidth()-42,collection+7,29,27);folder.setBounds(getWidth()-74,collection+7,29,27);
        edit.setBounds(getWidth()-45,collection+40,32,27);
        sets.setBounds(13,collection+41,getWidth()-66,25);
        const auto cue=band(383,435);
        for(auto* b:{&cueIn,&cueOut,&cueGo,&cueClear,&output})b->setVisible(more);
        for(auto* v:std::array<juce::Component*,2>{&volume,&fade})v->setVisible(more);
        setName.setVisible(more&&!compact);setApply.setVisible(more&&!compact);
        search.setVisible(!more&&!compact);search.setBounds(13,collection+75,getWidth()-26,34);
        if(more){
            split(cue.withHeight(24),{&cueIn,&cueOut,&cueGo,&cueClear,&output});
            auto row=cue.withTrimmedTop(25).withHeight(22);volume.setBounds(row.removeFromLeft(row.getWidth()-95));fade.setBounds(row);
            auto name=juce::Rectangle<int>{13,collection+75,getWidth()-26,26};setApply.setBounds(name.removeFromRight(74));setName.setBounds(name.withTrimmedRight(6));
        }
        list.setBounds(13,collection+134,getWidth()-26,std::max(0,getHeight()-collection-151));
        if(optical){
            // Exact Prism face positions relative to the shared 44px caption.
            // Keep existing library actions, search and cue settings on the
            // same live panel; opening the latter changes layout only.
            volume.setVisible(true);volume.setBounds(85,331,132,22);
            const auto pitchBox=approvedBox(22,426,408,36);
            keyMinus.setBounds(pitchBox.getX()+136,pitchBox.getY()+5,22,24);
            keyPlus.setBounds(pitchBox.getX()+164,pitchBox.getY()+5,22,24);
            tempoMinus.setBounds(pitchBox.getRight()-61,pitchBox.getY()+5,22,24);
            tempoPlus.setBounds(pitchBox.getRight()-33,pitchBox.getY()+5,22,24);
            pitchReset.setBounds(pitchBox.getX()+288,pitchBox.getY()+5,22,24);
            autoNext.setBounds(pitchBox.getRight()-124,329,111,25);
            options.setBounds(pitchBox.getRight()-39,19,24,24);
            compactKey.setBounds(pitchBox.getRight()-112,19,70,24);
            const auto shelf=approvedBox(22,479,408,180);
            tracksTab.setBounds(shelf.getX()+11,shelf.getY()+9,81,30);
            catalogueTab.setBounds(shelf.getX()+97,shelf.getY()+9,81,30);
            queueTab.setBounds(shelf.getX()+183,shelf.getY()+9,81,30);
            add.setBounds(shelf.getRight()-40,shelf.getY()+9,30,30);
            folder.setBounds(shelf.getRight()-73,shelf.getY()+9,30,30);
            edit.setBounds(shelf.getRight()-106,shelf.getY()+9,30,30);
            auto filters=shelf.withTrimmedTop(44).withHeight(23).reduced(11,0);
            sets.setBounds(filters.removeFromLeft(123).withTrimmedRight(5));
            search.setBounds(filters);
            auto rows=shelf.withTrimmedTop(73).withTrimmedBottom(9).reduced(11,0);
            if(more){
                auto cueRow=rows.removeFromTop(24);auto fadeCell=cueRow.removeFromRight(71);
                fade.setBounds(fadeCell);split(cueRow,{&cueIn,&cueOut,&cueGo,&cueClear,&output});
                auto rename=filters;
                setApply.setBounds(rename.removeFromRight(66));
                setName.setBounds(rename.withTrimmedRight(5));
            }
            list.setBounds(rows);
        }
    }
    void paint(juce::Graphics& g)override{
        if(!prismWindowBacked)prism::surface(g,getLocalBounds().toFloat());
        const auto t=transport();
        const auto duration=double(t.getProperty("durationSeconds",0)),position=double(t.getProperty("currentSeconds",0));
        const bool optical=usesApprovedLayout();
        const int coverY=optical?17:y(22),textX=optical?114:97,
                  rightInset=optical?24:13;
        const juce::Rectangle<float> coverBox(optical?24.f:13.f,float(coverY),optical?75.f:70.f,optical?75.f:70.f);
        if(cover.isValid()){
            juce::Graphics::ScopedSaveState state(g);
            juce::Path mask;mask.addRoundedRectangle(coverBox,13.f);g.reduceClipRegion(mask);
            g.drawImage(cover,coverBox,juce::RectanglePlacement::fillDestination);
        }
        g.setColour(juce::Colour(0x42d5ebf1));g.drawRoundedRectangle(coverBox,13.f,.8f);
        auto write=[&](const juce::String& v,juce::Rectangle<int> r,float size,juce::Colour c,juce::Justification j=juce::Justification::centredLeft){
            g.setColour(c);g.setFont(juce::FontOptions(size));g.drawFittedText(v,r,j,1,.83f);
        };
        const juce::Colour light(0xffe9f1f3),sub(0xff9bb0ba);
        const auto title=t.getProperty("title","").toString(),phase=t.getProperty("state","EMPTY").toString();
        g.setColour(juce::Colour(0xff9ed8cb));if(!optical)g.fillEllipse(float(textX),float(coverY+6),7.f,7.f);
        write(title.isEmpty()?"NO TRACK":phase,{textX+(optical?0:14),coverY,std::max(50,getWidth()-223),16},11,juce::Colour(0xff9ed8cb));
        write(title.isEmpty()?"No music loaded":title,{textX,coverY+21,std::max(50,getWidth()-223),optical?30:22},optical?23.f:15.f,light);
        write("Music player",{textX,coverY+(optical?53:46),150,16},11,sub);
        write("-"+timeLabel(std::max(0.,duration-position)),{getWidth()-107-rightInset,coverY+(optical?31:8),107,25},18,light,juce::Justification::centredRight);
        write("Remaining",{getWidth()-107-rightInset,coverY+(optical?56:37),107,18},10,sub,juce::Justification::centredRight);
        auto waveform=optical?approvedBox(23,153,406,78):band(110,180);well(g,waveform);
        if(optical){
            write("PLAYHEAD",waveform.withHeight(23).reduced(12,0),9,sub);
            waveform=waveform.withTrimmedTop(22);
        }
        const auto samples=t.getProperty("waveform",{});
        waveform=waveform.reduced(5,4);
        if(auto* data=samples.getArray();data&&!data->isEmpty())for(int i=0;i<data->size();++i){
            const auto x=waveform.getX()+i*waveform.getWidth()/data->size();
            const auto v=juce::jlimit(0.,1.,double((*data)[i])/65535.0);
            const float height=float(v*waveform.getHeight());
            g.setColour(juce::Colour(duration>0&&double(i)/data->size()<=position/duration?0xff77d3dc:0xff596f78));
            g.drawVerticalLine(x,float(waveform.getCentreY())-height*.5f,float(waveform.getCentreY())+height*.5f);
        }
        const int timeY=optical?210:y(194);
        write(timeLabel(position),{rightInset,timeY,43,20},10,sub);
        write(timeLabel(duration),{getWidth()-43-rightInset,timeY,43,20},10,sub,juce::Justification::centredRight);
        if(optical){
            const auto settings=approvedBox(22,359,408,54);well(g,settings);
            const auto vol=transport().getProperty("volumePercent",50).toString()+"%";
            write("VOL",{settings.getX()+11,settings.getY()+17,43,20},10,sub);
            write(vol,{settings.getX()+200,settings.getY()+17,43,20},10,light);
            const auto pitch=approvedBox(22,426,408,36);well(g,pitch);
            write("KEY  "+t.getProperty("keySemitones",0).toString()+" st",pitch.withWidth(130).reduced(10,0),10,light);
            write("TEMPO  "+t.getProperty("tempoPercent",100).toString()+"%",pitch.withTrimmedLeft(196).withWidth(100).reduced(3,0),10,light);
            well(g,approvedBox(22,479,408,180));
            write(state.getProperty("error",t.getProperty("error","")).toString(),
                getLocalBounds().removeFromBottom(18).reduced(24,0),10,juce::Colour(0xffefd09b));
            return;
        }
        auto key=band(280,344);well(g,key);
        g.setColour(juce::Colour(0x4988a2ae));g.drawVerticalLine(key.getCentreX(),float(key.getY()+8),float(key.getBottom()-8));
        write(title.isEmpty()?"KEY - NO TRACK":"KEY",key.withHeight(23).reduced(10,0),10,sub);
        write("TEMPO",key.withTrimmedLeft(key.getWidth()/2+10).withHeight(23),10,sub);
        write(t.getProperty("keySemitones",0).toString()+" st",key.withWidth(key.getWidth()/2).withTrimmedTop(18),14,juce::Colour(0xffaee5db),juce::Justification::centred);
        write(t.getProperty("tempoPercent",100).toString()+"%",key.withTrimmedLeft(key.getWidth()/2).withTrimmedRight(24).withTrimmedTop(18),14,juce::Colour(0xffaee5db),juce::Justification::centred);
        write(title.isEmpty()?"Add music to begin":phase,band(353,378).withTrimmedLeft(96).withTrimmedRight(156),11,sub);
        write(state.getProperty("error",t.getProperty("error","")).toString(),getLocalBounds().removeFromBottom(20).reduced(13,0),
              10,juce::Colour(0xffefd09b));
        if(!more){
            const auto nextBand=band(383,435);well(g,nextBand);
            write("UP NEXT",nextBand.withHeight(19).reduced(8,0),10,sub);
            const auto queued=queue.isArray()&&queue.size()?queue[0]:juce::var{};
            write(queued.getProperty("title","End of setlist").toString(),nextBand.withTrimmedTop(19).reduced(8,0),11,light);
        }
        if(compact)return;
        const auto header=band(459,459).withHeight(1);g.setColour(juce::Colour(0x3b9eb6be));g.fillRect(header);
        auto columns=list.getBounds().translated(0,-21).withHeight(21);
        g.setColour(juce::Colour(0xff263b44));g.fillRoundedRectangle(columns.toFloat(),3.f);
        const auto time=columns.removeFromRight(52),keyColumn=columns.removeFromRight(52),number=columns.removeFromLeft(30);
        write("#",number.reduced(6,0),10,sub);write("Title",columns,10,sub);
        write("Key",keyColumn,10,sub);write("Time",time.reduced(4,0),10,sub,juce::Justification::centredRight);
    }
private:
    PrismLook look;juce::ListBox list;
    OpticalKey previous{"Previous",NativeMixerArtworkBinary::player_optical_prev_svg,NativeMixerArtworkBinary::player_optical_prev_svgSize,15},
        stop{"Stop",NativeMixerArtworkBinary::player_optical_stop_svg,NativeMixerArtworkBinary::player_optical_stop_svgSize,12},
        play{"Play",NativeMixerArtworkBinary::player_optical_play_svg,NativeMixerArtworkBinary::player_optical_play_svgSize,19},
        next{"Next",NativeMixerArtworkBinary::player_optical_next_svg,NativeMixerArtworkBinary::player_optical_next_svgSize,15},
        loop{"Loop A/B",NativeMixerArtworkBinary::player_optical_loop_svg,NativeMixerArtworkBinary::player_optical_loop_svgSize,15};
    const juce::Image cover=juce::ImageCache::getFromMemory(NativeMixerArtworkBinary::player_optical_cover_png,NativeMixerArtworkBinary::player_optical_cover_pngSize);
    juce::TextButton pause{"Pause"},output{"OUT"},setApply{"Rename"},cueIn{"Set IN"},cueOut{"Set OUT"},cueGo{"Go IN"},cueClear{"Clear"};
    GlassKey add{"Add music",GlassKey::Ink::plus},folder{"Add folder",GlassKey::Ink::folder},
        tracksTab{"Setlist"},queueTab{"Queue"},catalogueTab{"Library"},
        edit{"Setlist options",GlassKey::Ink::dots},keyMinus{"Key down",GlassKey::Ink::minus},keyPlus{"Key up",GlassKey::Ink::plus},
        tempoMinus{"Tempo down",GlassKey::Ink::minus},tempoPlus{"Tempo up",GlassKey::Ink::plus},pitchReset{"Reset key and tempo",GlassKey::Ink::reset},
        autoNext{"Stop after song"},options{"Playback controls",GlassKey::Ink::dots},compactKey{"Compact"};
    bool more=false,compact=false,prismWindowBacked=false;
    int y(int design)const{
        if(getHeight()>=670)return design;
        if(design<=110)return design;
        // Keep the cover at true size; only compress vertical whitespace/raster.
        const float compression=juce::jlimit(.60f,1.f,float(getHeight()-260)/410.f);
        return 110+juce::roundToInt(float(design-110)*compression);
    }
    juce::Rectangle<int> band(int a,int b)const{return {13,y(a),std::max(0,getWidth()-26),std::max(0,y(b)-y(a))};}
    bool usesApprovedLayout()const noexcept{return !compact&&getWidth()>=440&&getHeight()>=620;}
    juce::Rectangle<int> approvedBox(int left,int top,int width,int height)const noexcept{
        return {left,top-opticalTitleHeight,std::max(0,getWidth()-(opticalWindowWidth-width)),height};
    }
    static void well(juce::Graphics& g,juce::Rectangle<int> b){
        if(b.isEmpty())return;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff152229),0,float(b.getY()),
            juce::Colour(0xff10191e),0,float(b.getBottom()),false));
        g.fillRoundedRectangle(b.toFloat(),5);g.setColour(juce::Colour(0x3fa9c5ca));g.drawRoundedRectangle(b.toFloat().reduced(.5f),5,1);
    }
    static juce::String timeLabel(double seconds){
        if(!std::isfinite(seconds)||seconds<0)return "00:00";
        const auto t=int(std::min(seconds,359999.));
        return juce::String(t/60).paddedLeft('0',2)+":"+juce::String(t%60).paddedLeft('0',2);
    }
    juce::ComboBox sets,fade;juce::TextEditor setName,search;
    std::vector<int> filteredRows;bool filtering=false;juce::Slider volume,seek;juce::var state,tracks,queue,catalogue,activity,setRows;int mode=0;juce::String seekGeneration;std::map<int,juce::var> media;bool volumeDragging=false,updatingControls=false;juce::uint32 lastVolumeDispatch=0;
    static void split(juce::Rectangle<int> a,std::initializer_list<juce::Component*> controls){int n=int(controls.size());for(auto* c:controls)c->setBounds(a.removeFromLeft(a.getWidth()/n--).reduced(2));}
    juce::var transport()const{return state.getProperty("transport",{});}
    const juce::var& items()const{return mode==0?tracks:mode==1?queue:catalogue;}
    juce::var item(int row)const{const auto& a=items();return a.isArray()&&row>=0&&row<a.size()?a[row]:juce::var{};}
    void send(const char* action,const juce::var& value={}){if(dispatch){auto q=auxiliaryCommand(action);q.getDynamicObject()->setProperty("value",value);dispatch(q);}}
    void view(int v){mode=v;panelTab(tracksTab,v==0);panelTab(queueTab,v==1);panelTab(catalogueTab,v==2);refreshList();}
    // The visual index can change when filtering; commands retain the
    // accepted source index, never the index shown in the search results.
    int sourceRow(int visible)const{
        if(visible<0)return -1;
        if(!filtering)return visible<items().size()?visible:-1;
        return visible<int(filteredRows.size())?filteredRows[std::size_t(visible)]:-1;
    }
    juce::String searchableTitle(const juce::var& v)const{
        auto title=v.getProperty("title","").toString();
        if(const auto it=media.find(int(v.getProperty("catalogId",-1)));it!=media.end()){
            title=it->second.getProperty("title",title).toString();
            const auto artist=it->second.getProperty("artist","").toString();
            if(artist.isNotEmpty())title+=juce::String::fromUTF8(" \xC2\xB7 ")+artist;
        }
        return title;
    }
    void refreshList(){
        const auto q=search.getText().trim();filtering=q.isNotEmpty();filteredRows.clear();
        const auto* rows=items().getArray();
        if(filtering&&rows)for(int i=0;i<rows->size();++i)
            if(searchableTitle((*rows)[i]).containsIgnoreCase(q))filteredRows.push_back(i);
        list.updateContent();list.repaint();
        if(mode!=0){list.deselectAllRows();return;}
        int selected=int(state.getProperty("selected",-1));
        if(filtering){const auto it=std::find(filteredRows.begin(),filteredRows.end(),selected);selected=it==filteredRows.end()?-1:int(it-filteredRows.begin());}
        if(selected<0)list.deselectAllRows();else list.selectRow(selected,false,true);
    }
    void sync(){juce::ScopedValueSetter<bool> guard(updatingControls,true);const auto t=transport();const bool ready=state.isObject(),has=tracks.isArray()&&tracks.size()>0,pending=int(state.getProperty("pending",-1))>=0;
        const auto phase=t.getProperty("state","EMPTY").toString();
        play.showPause(phase=="PLAYING");play.setEnabled(ready&&((has&&!pending)||phase=="PLAYING"));pause.setEnabled(ready&&phase=="PLAYING");stop.setEnabled(ready);next.setEnabled(has&&!pending);previous.setEnabled(!pending&&int(state.getProperty("current",-1))>0);
        add.setEnabled(ready&&!bool(state.getProperty("libraryBusy",false)));folder.setEnabled(add.isEnabled());sets.setEnabled(ready&&!pending);setApply.setEnabled(ready);
        output.setEnabled(bool(state.getProperty("chooseOutput",false)));for(auto* b:std::array<juce::TextButton*,9>{&keyMinus,&keyPlus,&tempoMinus,&tempoPlus,&pitchReset,&cueIn,&cueOut,&cueGo,&cueClear})b->setEnabled(has&&!pending);loop.setEnabled(has&&!pending);
        loop.setToggleState(bool(state.getProperty("loopAB",false)),juce::dontSendNotification);panelTab(autoNext,bool(state.getProperty("autoNext",false)));autoNext.setButtonText(bool(state.getProperty("autoNext",false))?"Continue setlist":"Stop after song");autoNext.setEnabled(ready&&!pending);
        fade.setSelectedId(int(state.getProperty("crossfadeMs",180))+1,juce::dontSendNotification);fade.setEnabled(ready&&!pending);
        const auto duration=double(t.getProperty("durationSeconds",0));seek.setEnabled(duration>0&&!pending);
        if(seekGeneration.isEmpty()&&!seek.isMouseButtonDown()){seek.setRange(0.,juce::jmax(.01,duration),.01);seek.setValue(double(t.getProperty("currentSeconds",0)),juce::dontSendNotification);}
        volume.setEnabled(ready);if(!volumeDragging&&!volume.isMouseButtonDown())volume.setValue(double(t.getProperty("volumePercent",50)),juce::dontSendNotification);
    }
    int getNumRows()override{return filtering?int(filteredRows.size()):items().size();}
    void paintListBoxItem(int shown,juce::Graphics& g,int w,int h,bool selected)override{
        const int row=sourceRow(shown);const auto v=item(row);if(!v.isObject())return;
        const bool current=mode==0&&row==int(state.getProperty("current",-1));
        g.fillAll(juce::Colour(current?0xff29464f:selected?0xff30454e:row%2?0xff1b292f:0xff202f36));g.setColour(juce::Colour(current?0xff9de1e8:0xffdce7eb));g.setFont(juce::FontOptions(11.f));
        auto title=searchableTitle(v);
        if(bool(v.getProperty("missing",false)))title+=juce::String::fromUTF8(" \xC2\xB7 MISSING");
        g.drawText(juce::String(row+1),6,0,25,h,juce::Justification::centredLeft,true);g.drawText(title,33,0,juce::jmax(0,w-143),h,juce::Justification::centredLeft,true);
        const auto meta=media.find(int(v.getProperty("catalogId",-1)));
        const auto seconds=(meta==media.end()?v:meta->second).getProperty("durationSeconds",{});
        g.drawText("-",w-104,0,52,h,juce::Justification::centredLeft,true); // no key estimate in the accepted catalogue model
        if(!seconds.isVoid())g.drawText(timeLabel(double(seconds)),w-52,0,48,h,juce::Justification::centredRight,true);
    }
    void listBoxItemClicked(int visible,const juce::MouseEvent&)override{
        const int row=sourceRow(visible);if(mode==0&&item(row).isObject())send("playerSelect",row);
    }
    void listBoxItemDoubleClicked(int visible,const juce::MouseEvent&)override{
        const int row=sourceRow(visible);if(mode==0&&item(row).isObject()&&!bool(item(row).getProperty("missing",false)))send("playerPlayNow",row);
    }
    void showActions(){
        const int row=sourceRow(list.getSelectedRow()),set=int(state.getProperty("activeSetlist",-1)),revision=int(state.getProperty("queueRevision",-1)),v=mode;
        const auto chosen=item(row),previous=items();auto menu=makeMixerSvgMenu();
        menu.addItem(1,"New setlist");menu.addItem(2,"Delete current setlist (confirm)",setRows.size()>1);menu.addItem(3,"Undo remove",bool(state.getProperty("canUndoRemove",false)));
        menu.addSeparator();if(v==0){menu.addItem(4,"Play now",chosen.isObject()&&!bool(chosen.getProperty("missing",false)));menu.addItem(5,"Play next",chosen.isObject());menu.addItem(6,"Add to queue",chosen.isObject());menu.addItem(7,"Move earlier",row>0);menu.addItem(8,"Move later",row>=0&&row+1<items().size());menu.addItem(9,"Remove song (confirm)",chosen.isObject());menu.addItem(10,"Locate missing file",chosen.isObject()&&bool(chosen.getProperty("missing",false)));menu.addItem(11,"Toggle favorite",chosen.getProperty("catalogId",{}).isInt());}
        if(v==1){menu.addItem(12,"Remove queue entry",chosen.isObject());menu.addItem(13,"Move earlier",row>0);menu.addItem(14,"Move later",row>=0&&row+1<items().size());}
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
