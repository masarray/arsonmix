// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePanelLook.h"
#include "NativeSoundPadGlyphAtlas.h"
#include <utility>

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

class NativeSoundPadEditPopover final:public juce::Component{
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
                g.setColour(down?tint.darker(.24f):hover?tint.brighter(.18f):tint);g.fillRoundedRectangle(r.reduced(1),3);
            }
            if(selected||focus||hover){
                g.setColour(juce::Colour(selected||focus?0xffc5f4fb:0x90eaf7fb));
                g.drawRoundedRectangle(r.reduced(.5f),3,1);
            }
        }
    };
public:
    enum class Mode { rename, icon, colour, level };
    NativeSoundPadEditPopover(Mode mode,const juce::var& row,int id,std::function<void(const juce::var&)> commit)
        :kind(mode),applyChange(std::move(commit)){
        static NativePanelLook look;
        setLookAndFeel(&look);
        setTitle(mode==Mode::rename?"Pad name":mode==Mode::icon?"Pad icon":mode==Mode::colour?"Pad color":"Pad level");
        if(mode==Mode::icon||mode==Mode::colour){
            const bool icons=mode==Mode::icon;
            const auto current=icons?row.getProperty("icon","wave").toString():effectiveSoundPadColour(row,id);
            for(unsigned i=0;i<tiles.size();++i){
                auto& tile=*(tiles[i]=std::make_unique<Tile>());
                const juce::String value=icons?soundPadGlyphSources[i].id:soundPadSwatches[i];
                tile.setTitle(icons?value:"Color "+value);
                if(icons){static SoundPadGlyphAtlas atlas;tile.glyph=atlas.find(value);}
                else tile.tint=juce::Colour::fromString("ff"+value.substring(1));
                tile.setToggleState(current.equalsIgnoreCase(value),juce::dontSendNotification);
                if(tile.getToggleState())focusTarget=&tile;
                tile.setExplicitFocusOrder(int(i)+1);
                tile.onClick=[this,value]{finish(value);};addAndMakeVisible(tile);
            }
            if(!focusTarget)focusTarget=tiles.front().get();
        }
        if(mode!=Mode::icon){
            if(mode==Mode::level){
                gain.setSliderStyle(juce::Slider::LinearHorizontal);
                gain.setTextBoxStyle(juce::Slider::TextBoxRight,false,42,22);
                gain.setRange(0.,1.,.01);gain.setValue(double(row.getProperty("gain",.25)),juce::dontSendNotification);
                gain.setTitle("Pad level");gain.setColour(juce::Slider::trackColourId,juce::Colour(0xff82bded));
                addAndMakeVisible(gain);focusTarget=&gain;
            }else{
                field.setTitle(mode==Mode::rename?"Pad name":"Pad color (hex)");
                field.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));
                field.setInputRestrictions(mode==Mode::rename?64:7);
                field.setText(mode==Mode::rename?row.getProperty("label","").toString():effectiveSoundPadColour(row,id),false);
                field.selectAll();
                field.onReturnKey=[this]{apply();};
                field.onTextChange=[this]{validate();};
                addAndMakeVisible(field);focusTarget=&field;
            }
            applyButton.onClick=[this]{apply();};
            applyButton.setExplicitFocusOrder(34);
            addAndMakeVisible(applyButton);validate();
        }
        if(mode==Mode::colour){
            restore.onClick=[this]{finish(juce::String{});};
            restore.setExplicitFocusOrder(35);addAndMakeVisible(restore);
        }
        field.setExplicitFocusOrder(33);gain.setExplicitFocusOrder(33);
        setSize(mode==Mode::colour||mode==Mode::icon?220:162,
            mode==Mode::colour?184:mode==Mode::icon?112:62);
    }
    ~NativeSoundPadEditPopover()override{setLookAndFeel(nullptr);}
    void focusFirst(){
        if(focusTarget)focusTarget->grabKeyboardFocus();
        if(field.isVisible())field.selectAll();
    }
    void resized()override{
        auto r=getLocalBounds().reduced(4);
        if(kind==Mode::icon||kind==Mode::colour){
            const auto grid=r.removeFromTop(104);
            for(unsigned i=0;i<tiles.size();++i){
                const int col=int(i%8),row=int(i/8);
                const auto x=[&](int c){return grid.getX()+grid.getWidth()*c/8;};
                tiles[i]->setBounds(x(col),grid.getY()+row*26,x(col+1)-x(col),26);
            }
        }
        if(kind==Mode::icon)return;
        r.removeFromTop(2);
        if(kind==Mode::level)gain.setBounds(r.removeFromTop(26));
        else field.setBounds(r.removeFromTop(24));
        r.removeFromTop(3);
        if(kind==Mode::colour){
            applyButton.setBounds(r.removeFromTop(22));r.removeFromTop(2);restore.setBounds(r.removeFromTop(22));
        }else applyButton.setBounds(r.removeFromTop(21));
    }
private:
    void validate(){
        const auto text=field.getText().trim();
        const bool ok=kind==Mode::level||(kind==Mode::rename?text.isNotEmpty():validSoundPadHex(text));
        applyButton.setEnabled(ok);
        if(kind==Mode::colour)field.setColour(juce::TextEditor::focusedOutlineColourId,
            juce::Colour(ok?0xff8ac8ed:0xffd99477));
    }
    void apply(){
        if(!applyButton.isEnabled())return;
        if(kind==Mode::level)finish(gain.getValue());
        else finish(kind==Mode::colour?field.getText().trim().toLowerCase():field.getText().trim());
    }
    void finish(const juce::var& value){
        if(!applyChange)return;
        auto commit=std::exchange(applyChange,{});
        if(auto* box=findParentComponentOfClass<juce::CallOutBox>())box->dismiss();
        commit(value);
    }
    Mode kind;
    std::function<void(const juce::var&)> applyChange;
    juce::Component* focusTarget=nullptr;
    std::array<std::unique_ptr<Tile>,32> tiles;
    juce::TextEditor field;
    juce::Slider gain;
    juce::TextButton applyButton{"Apply"},restore{"Default color"};
};
}
