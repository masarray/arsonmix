// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePanelLook.h"
#include "NativeSoundPadGlyphAtlas.h"
#include "../ArSonFloatingCloseButton.h"
#include "../../engine/soundpad/PreparedSoundPad.h"
#include <utility>
#include <cmath>

namespace armix::native_mixer {
// Visual parity with the assembled /preview/ SoundPad pickers. These are
// transient editors, not another owner of bank metadata or playback.
inline constexpr std::array<const char*,20> soundPadDefaultColours{
    "#00e1bc","#ffc420","#00dbb8","#ff793d","#ff7036","#ff6e41","#ff8035","#ff753a","#ffd314","#ff2b7f",
    "#ff282d","#1cc1ff","#a270f2","#72d86d","#ffb718","#4a9eff","#ff66a3","#5cd6ff","#b4dd66","#db9cff"};
inline constexpr std::array<const char*,32> soundPadSwatches{
    "#ff303d","#ff8740","#ffd52b","#a9e538","#25d878","#00e1bc","#19bfff","#4c79ff",
    "#df286e","#bf6330","#b6a11f","#65842a","#167c49","#00868c","#246fba","#5941bd",
    "#ff9bae","#ffc697","#fff0a3","#30b090","#a4dff1","#aebaff","#b080e0","#a020f0",
    "#f43be2","#a23c8b","#822c42","#2020f0","#908090","#f2f0eb","#a5aeb9","#535b65"};
inline bool validSoundPadHex(const juce::String& value){
    return value.startsWithChar('#')&&value.length()==7&&value.substring(1).containsOnly("0123456789abcdefABCDEF");
}
inline juce::String effectiveSoundPadColour(const juce::var& pad,int id){
    const auto value=pad.getProperty("color","").toString();
    return validSoundPadHex(value)?value:juce::String(soundPadDefaultColours[std::size_t(juce::jlimit(0,19,id))]);
}

class SoundPadContextLook final : public NativeSvgMenuLook {
public:
    SoundPadContextLook():NativeSvgMenuLook(Face::contextSingle){}
    int getPopupMenuBorderSize()override{return 4;}
    void getIdealPopupMenuItemSize(const juce::String& label,bool sep,int,int& w,int& h)override{
        h=sep?4:23;
        w=sep?0:juce::jmax(142,juce::roundToInt(juce::TextLayout::getStringWidth(getPopupMenuFont(),label))+36);
    }
};
inline juce::PopupMenu makeSoundPadContextMenu(){
    static SoundPadContextLook look;
    juce::PopupMenu m;m.setLookAndFeel(&look);return m;
}

// Dedicated to SoundPad: real JUCE bubble placement and hit testing,
// with the same ArSonMix dark chassis as the other anchored inspectors.
class SoundPadCalloutLook final:public NativePanelLook{
public:
    int getCallOutBoxBorderSize(const juce::CallOutBox&)override{return 15;}
    float getCallOutBoxCornerSize(const juce::CallOutBox&)override{return 6.f;}
    void drawCallOutBoxBackground(juce::CallOutBox& box,juce::Graphics& g,const juce::Path& outline,juce::Image& cachedShadow)override{
        if(outline.isEmpty()||box.getWidth()<=0||box.getHeight()<=0)return;
        // JUCE owns this cache per CallOutBox and clears it when the outline changes.
        // Blur only when the path is rebuilt, not when the editor repaints on hover.
        if(cachedShadow.isNull()){
            cachedShadow=juce::Image(juce::Image::ARGB,box.getWidth(),box.getHeight(),true,juce::SoftwareImageType{});
            juce::Graphics underlay(cachedShadow);
            juce::DropShadow(juce::Colour(0xa6000000),9,{0,5}).drawForPath(underlay,outline);
        }
        g.drawImageAt(cachedShadow,0,0);
        const auto r=outline.getBounds();
        // All layers use the same path: the top rim and anchor have no joint line.
        // A thin static stroke gives a restrained glow without a second blur.
        g.setColour(juce::Colour(0x3465ceed));g.strokePath(outline,juce::PathStrokeType(4.f));
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff282e32),0.f,r.getY(),
            juce::Colour(0xff1d2327),0.f,r.getBottom(),false));
        g.fillPath(outline);
        juce::ColourGradient rim(juce::Colour(0xf284cbe0),0.f,r.getY(),juce::Colour(0xe6517a8c),0.f,r.getBottom(),false);
        rim.addColour(.48,juce::Colour(0xd45b91a4));
        g.setGradientFill(rim);g.strokePath(outline,juce::PathStrokeType(1.25f));
    }
};
class NativeSoundPadEditPopover final:public juce::Component{
    enum class Glyph{open,record,loop,once,stop,clear};
    static const juce::Drawable* actionGlyph(Glyph id){
        // Lucide 0.456.0 (ISC), same licensed source as NativeSoundPadGlyphAtlas.
        static constexpr const char* source[]={
R"LUCIDE(<svg
  xmlns="http://www.w3.org/2000/svg"
  width="24"
  height="24"
  viewBox="0 0 24 24"
  fill="none"
  stroke="#e9f4f8"
  stroke-width="2"
  stroke-linecap="round"
  stroke-linejoin="round"
>
  <path d="m6 14 1.5-2.9A2 2 0 0 1 9.24 10H20a2 2 0 0 1 1.94 2.5l-1.54 6a2 2 0 0 1-1.95 1.5H4a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h3.9a2 2 0 0 1 1.69.9l.81 1.2a2 2 0 0 0 1.67.9H18a2 2 0 0 1 2 2v2" />
</svg>)LUCIDE",
R"LUCIDE(<svg
  xmlns="http://www.w3.org/2000/svg"
  width="24"
  height="24"
  viewBox="0 0 24 24"
  fill="none"
  stroke="#e9f4f8"
  stroke-width="2"
  stroke-linecap="round"
  stroke-linejoin="round"
>
  <circle cx="12" cy="12" r="10" />
  <circle cx="12" cy="12" r="1" />
</svg>)LUCIDE",
R"LUCIDE(<svg
  xmlns="http://www.w3.org/2000/svg"
  width="24"
  height="24"
  viewBox="0 0 24 24"
  fill="none"
  stroke="#e9f4f8"
  stroke-width="2"
  stroke-linecap="round"
  stroke-linejoin="round"
>
  <path d="m2 9 3-3 3 3" />
  <path d="M13 18H7a2 2 0 0 1-2-2V6" />
  <path d="m22 15-3 3-3-3" />
  <path d="M11 6h6a2 2 0 0 1 2 2v10" />
</svg>)LUCIDE",
R"LUCIDE(<svg
  xmlns="http://www.w3.org/2000/svg"
  width="24"
  height="24"
  viewBox="0 0 24 24"
  fill="none"
  stroke="#e9f4f8"
  stroke-width="2"
  stroke-linecap="round"
  stroke-linejoin="round"
>
  <polygon points="6 3 20 12 6 21 6 3" />
</svg>)LUCIDE",
R"LUCIDE(<svg
  xmlns="http://www.w3.org/2000/svg"
  width="24"
  height="24"
  viewBox="0 0 24 24"
  fill="none"
  stroke="#e9f4f8"
  stroke-width="2"
  stroke-linecap="round"
  stroke-linejoin="round"
>
  <rect width="18" height="18" x="3" y="3" rx="2" />
</svg>)LUCIDE",
R"LUCIDE(<svg
  xmlns="http://www.w3.org/2000/svg"
  width="24"
  height="24"
  viewBox="0 0 24 24"
  fill="none"
  stroke="#ffac91"
  stroke-width="2"
  stroke-linecap="round"
  stroke-linejoin="round"
>
  <path d="M3 6h18" />
  <path d="M19 6v14c0 1-1 2-2 2H7c-1 0-2-1-2-2V6" />
  <path d="M8 6V4c0-1 1-2 2-2h4c1 0 2 1 2 2v2" />
  <line x1="10" x2="10" y1="11" y2="17" />
  <line x1="14" x2="14" y1="11" y2="17" />
</svg>)LUCIDE"
        };
        static const auto icons=[]{
            std::array<std::unique_ptr<juce::Drawable>,std::size(source)> out;
            for(std::size_t i=0;i<out.size();++i)
                if(const auto xml=juce::XmlDocument::parse(source[i]))out[i]=juce::Drawable::createFromSVG(*xml);
            return out;
        }();
        return icons[std::size_t(id)].get();
    }
    class ActionKey final:public juce::TextButton{
    public:
        ActionKey(const char* text,Glyph icon,bool textVisible=true)
            :TextButton(text),glyph(icon),caption(textVisible){setTitle(text);setTooltip(text);}
        void setGlyph(Glyph next){if(next!=glyph){glyph=next;repaint();}}
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            auto& look=getLookAndFeel();
            look.drawButtonBackground(g,*this,findColour(buttonColourId),hover,down);
            const auto box=getLocalBounds().reduced(7,0);
            const auto font=look.getTextButtonFont(*this,getHeight());
            const int captionWidth=caption?std::max(0,std::min(box.getWidth()-19,
                juce::roundToInt(juce::TextLayout::getStringWidth(font,getButtonText())))):0;
            auto group=box.withSizeKeepingCentre(caption?captionWidth+19:15,box.getHeight());
            auto icon=group.removeFromLeft(15).toFloat().withSizeKeepingCentre(15.f,15.f);
            if(const auto* shape=actionGlyph(glyph))
                shape->drawWithin(g,icon,juce::RectanglePlacement::centred,isEnabled()?1.f:.44f);
            if(caption&&captionWidth){
                group.removeFromLeft(4);g.setFont(font);
                g.setColour(juce::Colour(isEnabled()?0xffe9f4f8:0xff9eaaae));
                g.drawFittedText(getButtonText(),group,juce::Justification::centredLeft,1,.88f);
            }
        }
    private:
        Glyph glyph;
        bool caption;
    };
    class StyleKey final:public juce::TextButton{
    public:
        StyleKey(const char* title,const char* help):TextButton(title){setTitle(title);setTooltip(help);}
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            const auto r=getLocalBounds().toFloat().reduced(.4f,.35f);
            const bool selected=getToggleState();
            g.setColour(juce::Colour(selected?(down?0xff91c4d3:0xffb6dce5):
                down?0xff182731:hover?0xff334751:0xff28343b));
            g.fillRoundedRectangle(r,2.5f);
            if(hasKeyboardFocus(false)){
                g.setColour(juce::Colour(0xff77d5ed));g.drawRoundedRectangle(r.reduced(.5f),2.5f,1.f);
            }
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,true));
            g.setColour(juce::Colour(selected?0xff13262d:0xffe0e9ee));
            g.drawFittedText(getButtonText(),getLocalBounds().reduced(2,0),juce::Justification::centred,1);
        }
    };
    class Tile final:public juce::Button{
    public:
        Tile():Button("SoundPad choice"){setWantsKeyboardFocus(true);}
        const juce::Drawable* glyph=nullptr;
        juce::Colour tint;
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            const auto r=getLocalBounds().toFloat().reduced(1);
            const bool selected=getToggleState();
            const bool focus=hasKeyboardFocus(false);
            if(glyph){
                if(hover||down||selected||focus){
                    g.setColour(juce::Colour(down?0xff22323b:0xff34434b));g.fillRoundedRectangle(r,3);
                }
                glyph->drawWithin(g,r.withSizeKeepingCentre(15,15),juce::RectanglePlacement::centred,down?.78f:1.f);
            }else{
                const auto d=std::min(17.f,std::min(r.getWidth(),r.getHeight())-4.f);
                const auto dot=r.withSizeKeepingCentre(d,d);
                g.setColour(down?tint.darker(.22f):hover?tint.brighter(.16f):tint);
                g.fillEllipse(dot);
                if(selected||focus||hover){
                    g.setColour(juce::Colour(selected||focus?0xffcee6ed:0x90d1e0e4));
                    g.drawEllipse(dot.expanded(1.8f),1.f);
                }
                return;
            }
            if(selected||focus||hover){
                g.setColour(juce::Colour(selected||focus?0xffc5f4fb:0x90eaf7fb));
                g.drawRoundedRectangle(r.reduced(.5f),3,1);
            }
        }
    };
public:
    using Edit=std::function<void(const char*,const juce::var&)>;
    NativeSoundPadEditPopover(const juce::var& row,int pad,Edit edit,std::function<void()> more)
        :id(pad),send(std::move(edit)),openMore(std::move(more)){
        static NativePanelLook look;
        setLookAndFeel(&look);
        setTitle("Pad "+juce::String(id+1));
        panelCenteredSearch(name);name.setTitle("Pad name");
        name.setInputRestrictions(64);
        savedName=row.getProperty("label",getTitle()).toString();
        name.setText(savedName,false);name.onReturnKey=[this]{commitName();};
        name.onFocusLost=[this]{commitName();};
        const auto make=[&](juce::TextButton& b,UtilityHue hue){
            panelUtilityAction(b);panelUtilityHue(b,hue);addAndMakeVisible(b);
        };
        make(file,UtilityHue::blue);make(record,UtilityHue::orange);
        make(loop,UtilityHue::magenta);make(stop,UtilityHue::blue);
        for(auto* key:styleKeys())addAndMakeVisible(*key);
        make(clear,UtilityHue::orange);
        make(reset,UtilityHue::cyan);make(moreButton,UtilityHue::blue);
        for(auto* c:std::array<juce::Component*,3>{&name,&gain,&close})addAndMakeVisible(*c);
        close.onClick=[this]{
            if(recording&&!finalizing)dispatch("soundPadRecord");
            dismiss();
        };
        file.onClick=[this]{
            commitName();auto load=send;dismiss();
            if(load)juce::MessageManager::callAsync([load]{load("soundPadLoad",{});});
        };
        record.onClick=[this]{if(!finalizing)dispatch("soundPadRecord");};
        refreshPlayback(row);
        for(int i=0;i<4;++i)styleKeys()[std::size_t(i)]->onClick=[this,i]{
            if(!styleKeys()[std::size_t(i)]->getToggleState())dispatch("soundPadPlaybackStyle",i);
        };
        loop.setTooltip("Loop: repeat until pressed again");
        loop.onClick=[this]{dispatch("soundPadLoop",!loop.getToggleState());};
        stop.onClick=[this]{dispatch("soundPadStop");};
        clear.onClick=[this]{
            auto confirm=makeSoundPadContextMenu();confirm.addItem(1,"Clear this pad");confirm.addItem(2,"Cancel");
            confirm.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&clear),
                [safe=juce::Component::SafePointer<NativeSoundPadEditPopover>(this)](int id){
                    if(id==1&&safe&&safe->isShowing()&&safe->clear.isEnabled()){
                        safe->dispatch("soundPadClear");if(safe)safe->dismiss();
                    }
                });
        };
        reset.onClick=[this]{selectColour(effectiveSoundPadColour({},id));dispatch("soundPadColor",juce::String{});};
        moreButton.setVisible(bool(openMore));
        moreButton.onClick=[this]{
            commitName();auto menu=openMore;dismiss();
            if(menu)juce::MessageManager::callAsync(std::move(menu));
        };
        gain.setTitle("Pad volume");
        gain.setSliderStyle(juce::Slider::LinearHorizontal);
        gain.setTextBoxStyle(juce::Slider::TextBoxRight,true,64,24);
        gain.setRange(-60.,12.,.1);
        gain.setColour(juce::Slider::trackColourId,juce::Colour(0xff72b7ea));
        gain.textFromValueFunction=[](double v){return v<=-60.?juce::String("Off"):juce::String(v,1)+" dB";};
        const auto linear=double(row.getProperty("gain",.25));
        gain.setValue(linear>0.?20.*std::log10(linear):-60.,juce::dontSendNotification);
        gain.onDragStart=[this]{dragging=true;};
        gain.onDragEnd=[this]{dragging=false;commitVolume();};
        gain.onValueChange=[this]{if(!dragging)commitVolume();};
        gain.setDoubleClickReturnValue(true,0.);
        static SoundPadGlyphAtlas atlas;
        for(std::size_t i=0;i<icons.size();++i){
            auto& icon=icons[i];const juce::String key=soundPadGlyphSources[i].id;
            icon.glyph=atlas.find(key);icon.setTitle(key);
            icon.onClick=[this,key]{selectIcon(key);dispatch("soundPadIcon",key);};
            addAndMakeVisible(icon);
            auto& swatch=colours[i];const juce::String hex=soundPadSwatches[i];
            swatch.tint=juce::Colour::fromString("ff"+hex.substring(1));swatch.setTitle("Color "+hex);
            swatch.onClick=[this,hex]{selectColour(hex);dispatch("soundPadColor",hex);};
            addAndMakeVisible(swatch);
        }
        selectIcon(row.getProperty("icon","wave").toString());selectColour(effectiveSoundPadColour(row,id));
        updateRecording(-1,false);
        setSize(342,476);
    }
    ~NativeSoundPadEditPopover()override{setLookAndFeel(nullptr);}
    void refreshPlayback(const juce::var& row){
        const auto mode=int(row.getProperty("playbackStyle",int(armix::soundpad::PlaybackStyle::replay)));
        for(int i=0;i<4;++i)styleKeys()[std::size_t(i)]->setToggleState(i==mode,juce::dontSendNotification);
        loop.setToggleState(bool(row.getProperty("loop",false)),juce::dontSendNotification);
    }
    void updateRecording(int recordPad,bool saving){
        const bool thisPad=recordPad==id;
        const auto caption=thisPad?(saving?"Saving…":"Stop recording"):"Record sound";
        if(record.getButtonText()!=juce::String::fromUTF8(caption)){
            record.setButtonText(juce::String::fromUTF8(caption));
            record.setTitle(record.getButtonText());record.setTooltip(record.getButtonText());
        }
        record.setGlyph(thisPad&&!saving?Glyph::stop:Glyph::record);
        record.setEnabled(recordPad<0||(thisPad&&!saving));
        file.setEnabled(!thisPad);clear.setEnabled(!thisPad);moreButton.setEnabled(!thisPad);
        record.setToggleState(thisPad&&!saving,juce::dontSendNotification);
        recording=thisPad;finalizing=saving;
    }
    void paint(juce::Graphics& g)override{
        const auto label=[&](const juce::String& s,juce::Rectangle<int> r,float size){
            g.setColour(juce::Colour(0xffdbe6eb));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(size,true));
            g.drawText(s,r,juce::Justification::centredLeft);
        };
        const auto content=[this](int y,int h){return innerRow(y,h);};
        label(getTitle(),content(6,24).withTrimmedRight(32),16);
        g.setColour(juce::Colour(0xff45545b));
        for(const int y:{34,211,435})g.drawHorizontalLine(y,float(inset),float(getWidth()-inset));
        label("Playback style",content(118,16),12);
        label("Pad volume",content(178,28).withWidth(volumeLabelWidth),12);
        label("Icon",content(216,16),12);
        label("Color",content(328,16),12);
        const auto rail=modeRail().toFloat();
        g.setColour(juce::Colour(0xff141d21));g.fillRoundedRectangle(rail,4.f);
        g.setColour(juce::Colour(0xff495b64));g.drawRoundedRectangle(rail.reduced(.5f),3.5f,1.f);
    }
    void resized()override{
        close.setBounds(innerRow(6,24).removeFromRight(24));
        name.setBounds(innerRow(40,28));
        auto source=innerRow(76,32);
        file.setBounds(source.removeFromLeft((source.getWidth()-gap)/2));
        source.removeFromLeft(gap);record.setBounds(source);
        const auto rail=modeRail().reduced(1);
        for(int i=0;i<4;++i){
            const int x0=rail.getX()+rail.getWidth()*i/4,x1=rail.getX()+rail.getWidth()*(i+1)/4;
            styleKeys()[std::size_t(i)]->setBounds(x0,rail.getY(),x1-x0,rail.getHeight());
        }
        loop.setBounds(innerRow(140,28).removeFromRight(loopWidth));
        gain.setBounds(innerRow(178,28).withTrimmedLeft(volumeLabelWidth+gap));
        auto footer=innerRow(440,28);
        reset.setBounds(footer.removeFromLeft(104));
        clear.setBounds(footer.removeFromRight(28));footer.removeFromRight(gap);
        if(moreButton.isVisible()){
            moreButton.setBounds(footer.removeFromRight(58));footer.removeFromRight(gap);
        }else moreButton.setBounds({});
        stop.setBounds(footer.removeFromRight(28));
        placeGrid(icons,238,20);placeGrid(colours,350,20);
    }
    int pad()const noexcept{return id;}
private:
    static constexpr int inset=14,gap=8,loopWidth=34,volumeLabelWidth=86;
    juce::Rectangle<int> innerRow(int y,int h)const noexcept{return {inset,y,getWidth()-2*inset,h};}
    juce::Rectangle<int> modeRail()const noexcept{return innerRow(140,28).withTrimmedRight(loopWidth+gap);}
    std::array<StyleKey*,4> styleKeys()noexcept{return {&latch,&pause,&replay,&play};}
    void placeGrid(std::array<Tile,32>& grid,int top,int pitch){
        const int width=getWidth()-2*inset;
        for(int i=0;i<32;++i){
            const int x0=inset+width*(i%8)/8,x1=inset+width*(i%8+1)/8;
            grid[std::size_t(i)].setBounds(x0,top+(i/8)*pitch,x1-x0,pitch);
        }
    }
    void selectIcon(const juce::String& key){
        for(auto& icon:icons)icon.setToggleState(icon.getTitle()==key,juce::dontSendNotification);
    }
    void selectColour(const juce::String& hex){
        for(auto& c:colours)c.setToggleState(c.getTitle().equalsIgnoreCase("Color "+hex),juce::dontSendNotification);
    }
    void dispatch(const char* action,const juce::var& value={}){if(send)send(action,value);}
    void commitName(){
        const auto next=name.getText().trim();
        if(next.isEmpty()){name.setText(savedName,false);return;}
        if(next==savedName)return;
        savedName=next;dispatch("soundPadRename",next);
    }
    void commitVolume(){
        const auto value=gain.getValue();
        dispatch("soundPadGain",value<=-60.?0.:std::min(double(armix::soundpad::maxPadGain),std::pow(10.,value/20.)));
    }
    void dismiss(){
        if(auto* box=findParentComponentOfClass<juce::CallOutBox>())box->dismiss();
    }
    int id;
    Edit send;
    std::function<void()> openMore;
    juce::String savedName;
    bool dragging=false,recording=false,finalizing=false;
    juce::TextEditor name;
    juce::Slider gain;
    std::array<Tile,32> icons,colours;
    ActionKey file{"Choose audio file",Glyph::open},record{"Record sound",Glyph::record},
        loop{"Loop play",Glyph::loop,false},stop{"Stop sample",Glyph::stop,false},clear{"Clear pad",Glyph::clear,false};
    StyleKey latch{"Latch","Press to start or stop"},pause{"Pause","Press again to pause or resume"},
        replay{"Replay","Press again to replay from the beginning"},play{"Play","Plays to the end; extra presses are ignored"};
    juce::TextButton reset{"Default color"},moreButton{"More"};
    armix::ui::FloatingCloseButton close{"Close pad editor"};
};
}
