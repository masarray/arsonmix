// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeOwnedFloatingWindow.h"
#include "../engine/builtin_fx/VocalThrow.h"
#include "BinaryData.h"
#include <array>
#include <functional>
#include <optional>
#include <vector>

namespace armix::ui {
// Native sprite/paint surface, never a DocumentWindow, WebView, or PCM owner.
// The only top-level object is a borderless non-opaque owned peer for z-order.
class VocalThrowAfterglowWindow final : public juce::Component, private juce::Timer {
public:
    using Settings = builtin_fx::VocalThrowSettings;
    struct Snapshot {
        Settings settings;
        bool tail=false, blocked=false, canThrow=false, canSet=true, bypass=false;
        enum class Tempo { manual, listening, locked } tempo=Tempo::manual;
        float musicBpm=0.f;
        std::uint64_t musicSource=0;
        bool sending=false;
    };
    struct Entry {juce::String id,name;};
    struct Source {std::uint64_t id=0,epoch=0,revision=0;juce::String name;};
    enum class PresetEdit { saveAs, overwrite, rename, remove };
    struct Services {
        std::function<juce::Font(float)> inter;
        std::function<std::vector<Entry>()> presets;
        std::function<std::optional<Settings>(const juce::String&)> load;
        std::function<juce::String(PresetEdit,const juce::String&,const juce::String&)> edit;
        std::function<std::vector<Source>()> music;
        std::function<bool(const Source&)> selectMusic;
    };
    using Read = std::function<std::optional<Snapshot>()>;
    using Submit = std::function<bool(std::optional<Settings>)>;
    using Power = std::function<bool(bool)>;
    VocalThrowAfterglowWindow(juce::Component& mixer,Read read,Submit submit,Power power,Services services)
        : mixer_(mixer),read_(std::move(read)),submit_(std::move(submit)),power_(std::move(power)),
          services_(std::move(services)) {
        setOpaque(false);
        setName("Vocal Throw");
        setWantsKeyboardFocus(true);
        // Shell is exactly the exported asymmetric 715x288.5 metal silhouette.
        setSize(715,289);
        int closeSize=0;
        if(const auto* data=BinaryData::getNamedResource("vt6close_svg",closeSize))
            closeGlyph_=juce::Drawable::createFromImageData(data,std::size_t(closeSize));
        art_={image("vt6chassis_png"),image("vt6engravedtitle_png"),image("vt6serieslabel_png"),
              image("vt6throwchrome_png"),image("vt6throwplunger_png"),image("vt6throwlettering_png"),
              image("vt6throwletteringlit_png"),image("vt6throwringlit_png"),image("vt6mixrotor_png"),
              image("vt6lcdglass_png")};
        // Snapshot the three static Figma planes on a CPU ARGB image once.
        // Use the same cached alpha for painting and the window's hit map.
        if (art_[0].isValid()) {
            faceplate_ = juce::Image(juce::Image::ARGB,getWidth(),getHeight(),true,
                                      juce::SoftwareImageType{});
            juce::Graphics g(faceplate_);
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            layer(g,0,{0,0,715,288.5f});
            layer(g,1,{29,5,263,48});
            layer(g,2,{547,19,110,30});
            dragMask_.resize(std::size_t(getWidth())*std::size_t(getHeight()));
            juce::Image::BitmapData pixels(faceplate_,juce::Image::BitmapData::readOnly);
            for(int y=0;y<getHeight();++y)
                for(int x=0;x<getWidth();++x)
                    dragMask_[std::size_t(y*getWidth()+x)]=pixels.getPixelColour(x,y).getAlpha();
        }
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        close_.bind(*this,"Close",closeBox,[this]{hide();});
        trigger_.bind(*this,"THROW",triggerBox,[this]{accept({});});
        tap_.bind(*this,"TAP",{440,164,34,26},[this]{tap();});
        bypass_.bind(*this,"FX ON",powerBox,[this]{if(state_&&power_&&!power_(!state_->bypass))warn("FX state changed");});
        details_.bind(*this,"DETAILS",{570,245,65,27},[this]{detailsVisible_=!detailsVisible_;sync();});
        const std::array<const char*,4> divisions{{"1/4","1/8","1/8 D","1/2"}};
        const std::array<int,4> xs{{84,122,160,208}};
        const std::array<int,4> widths{{34,34,44,34}};
        for(int i=0;i<4;++i)
            rhythm_[std::size_t(i)].bind(*this,divisions[std::size_t(i)],{xs[std::size_t(i)],245,widths[std::size_t(i)],27},
                [this,i]{edit([i](Settings& s){s.division=i;});});
        hitMode_.bind(*this,"HIT",{380,245,90,27},[this]{
            edit([](Settings& s){s.mode=Settings::hitMode;});
        });
        for(int i=0;i<6;++i) {
            const auto y=109+(i/3)*24;const auto x=237+(i%3)*80;
            minus_[std::size_t(i)].bind(*this,"−",{x,y,17,20},[this,i]{editDetail(i,-1);});
            plus_[std::size_t(i)].bind(*this,"+",{x+59,y,17,20},[this,i]{editDetail(i,1);});
            minus_[std::size_t(i)].setVisible(false);plus_[std::size_t(i)].setVisible(false);
        }
        presets_.bind(*this,"PRESET",{319,164,54,26},[this]{openLibrary();});
        music_.bind(*this,"MUSIC",{377,164,58,26},[this]{openMusic();});
        previous_.bind(*this,"<",{240,114,25,24},[this]{advance(-1);});
        next_.bind(*this,">",{449,114,25,24},[this]{advance(1);});
        chosen_.bind(*this,"Select",{269,114,176,24},[this]{choose();});
        const std::array<const char*,4> actions{{"SAVE AS","OVERWRITE","RENAME","DELETE"}};
        for(int i=0;i<4;++i) libraryOps_[std::size_t(i)].bind(*this,actions[std::size_t(i)],
            {238+i*59,143,55,22},[this,i]{beginLibraryEdit(static_cast<PresetEdit>(i));});
        confirm_.bind(*this,"CONFIRM",{348,144,62,22},[this]{commitLibraryEdit();});
        return_.bind(*this,"BACK",{424,168,50,21},[this]{leaveMenu();});
        addChildComponent(name_);
        name_.setBounds(241,115,230,24);
        name_.setInputRestrictions(80);
        name_.setMultiLine(false);
        name_.setPopupMenuEnabled(false);
        name_.setFont(services_.inter?services_.inter(11.f):juce::Font(juce::FontOptions(11.f)));
        name_.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff181b21));
        name_.setColour(juce::TextEditor::textColourId,juce::Colour(0xffffe3c2));
        name_.setColour(juce::TextEditor::outlineColourId,juce::Colour(0xffa7724f));
        name_.onReturnKey=[this]{commitLibraryEdit();};
        name_.onEscapeKey=[this]{leaveMenu();};
        refreshMenu();
        range_.setRange(0.,100.,1.);
        range_.setSliderStyle(juce::Slider::RotaryVerticalDrag);
        range_.setTextBoxStyle(juce::Slider::NoTextBox,true,0,0);
        range_.setDoubleClickReturnValue(true,42.);
        range_.setWantsKeyboardFocus(true);
        range_.setName("Echo mix");
        range_.setBounds(mixBox);
        range_.setLookAndFeel(&dialLook_);
        range_.onValueChange=[this]{preview_=float(range_.getValue())*.01f;repaint(mixArea);if(!dragging_)sendMix();};
        range_.onDragStart=[this]{dragging_=true;};
        range_.onDragEnd=[this]{dragging_=false;sendMix();};
        addAndMakeVisible(range_);
    }
    ~VocalThrowAfterglowWindow() override {
        stopTimer();range_.setLookAndFeel(nullptr);
    }
    bool present(bool recenter) {
        if(!faceplate_.isValid()||!read_()){hide();return false;}
        const bool first=getPeer()==nullptr;
        placeFloatingEditor(*this,mixer_,first||recenter);
        if(first)addToDesktop(juce::ComponentPeer::windowIsSemiTransparent);
        auto* ownPeer=getPeer();
        if(ownPeer==nullptr)return false;
#if defined(_WIN32)
        if(first) {
            // Per-pixel alpha needs coherent pixels across partial LCD/knob
            // repaints. Keep this small transparent peer on JUCE's software
            // backend; do not change the mixer or other FX renderers.
            const int software=ownPeer->getAvailableRenderingEngines().indexOf("Software Renderer");
            if(software>=0)ownPeer->setCurrentRenderingEngine(software);
        }
#endif
        if(!attachOwnedFloatingWindow(*this,mixer_)){hide();return false;}
        setVisible(true);
        sync();
        startTimerHz(24);
        toFront(true);
#if defined(_WIN32)
        const auto* owner=mixer_.getPeer();
        const auto* peer=getPeer();
        const bool shown=owner&&peer&&win32::ensureOwnedPopupVisible(peer->getNativeHandle(),owner->getNativeHandle());
#else
        const bool shown=isShowing();
#endif
        if(!shown)hide();
        return shown;
    }
    void hide() {stopTimer();dragging_=movingWindow_=false;preview_.reset();menu_=Menu::closed;setVisible(false);}
    void mouseDown(const juce::MouseEvent& e) override {
        movingWindow_=e.mods.isLeftButtonDown()&&e.eventComponent==this;
        if(movingWindow_)drag_.startDraggingComponent(this,e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if(movingWindow_)drag_.dragComponent(this,e,nullptr);
    }
    void mouseUp(const juce::MouseEvent&) override {movingWindow_=false;}
    bool keyPressed(const juce::KeyPress& k) override {
        if(k==juce::KeyPress::escapeKey){if(menu_==Menu::closed)hide();else leaveMenu();return true;}
        return false;
    }
    bool hitTest(int x,int y) override {
        if(!faceplate_.getBounds().contains(x,y)||dragMask_.empty())return false;
        return dragMask_[std::size_t(y*faceplate_.getWidth()+x)]>=32;
    }
    void paint(juce::Graphics& g) override {
        {
            juce::Graphics::ScopedSaveState state(g);
            g.setOpacity(1.f);
            g.drawImageAt(faceplate_,0,0);
        }
        label(g,"PERFORMANCE",{56,67,128,17},10);
        label(g,"ECHO MIX",{531,67,128,17},10);
        layer(g,3,{56,81,128,128});
        auto cap=juce::Rectangle<float>{63,88,114,114};
        if(trigger_.isDown())cap=cap.reduced(2.9f).translated(0,2.3f);
        const bool tail=state_&&state_->tail;
        const bool sending=state_&&state_->sending;
        const bool lit=sending||tail||trigger_.isDown();
        layer(g,4,cap);layer(g,lit?6:5,cap);
        if(lit)layer(g,7,{67,92,106,106});
        label(g,sending?"SENDING":tail?"ECHO TAIL":"READY",{55,204,130,18},9,
              lit?amber:0xffb7aca0);
        layer(g,9,{223,79,269,128});
        if(state_){
            if(menu_==Menu::closed)paintLcd(g,*state_);
            else paintMenu(g);
        }
        layer(g,8,{531,75,128,128});paintMix(g);
        label(g,"RHYTHM",{28,245,53,27},9,0xff322721);
        label(g,"MODE",{329,245,49,27},9,0xff322721);
        if(state_&&state_->bypass)label(g,"BYPASSED",{256,117,204,53},29,0xffffdbbc);
    }
private:
    using R=juce::Rectangle<int>;
    static inline const R closeBox{664,21,27,27},powerBox{645,245,46,27},
                       triggerBox{63,88,114,114},mixBox{538,81,115,115},mixArea{527,74,136,147};
    static constexpr juce::uint32 amber=0xffffbc72;
    class Key final : public juce::Button {
    public:
        Key():juce::Button({}){}
        void bind(VocalThrowAfterglowWindow& view,const char* text,R r,std::function<void()> action) {
            view_=&view;setName(text);setButtonText(text);setBounds(r);
            setWantsKeyboardFocus(true);onClick=std::move(action);
            onStateChange=[this]{if(view_&&this==&view_->trigger_)view_->repaint(triggerBox.expanded(8));};
            view.addAndMakeVisible(*this);
        }
        void paintButton(juce::Graphics& g,bool over,bool down) override {
            if(this==&view_->trigger_) {
                if(hasKeyboardFocus(false)){
                    g.setColour(juce::Colour(amber).withAlpha(.46f));
                    g.drawEllipse(getLocalBounds().toFloat().reduced(5),1.f);
                }
                return;
            }
            const bool close=this==&view_->close_;
            const bool on=getToggleState()||down;
            const auto edge=juce::Colour(close&&(over||down)?0xfffa8676:on?0xffd79d66:0xff847068);
            auto r=getLocalBounds().toFloat().reduced(1);
            if(down)r=r.translated(0,1);
            if(on){g.setColour(edge.withAlpha(.35f));g.drawRoundedRectangle(r.expanded(.7f),6.f,1.3f);}
            g.setGradientFill(juce::ColourGradient(
                juce::Colour(close&&(over||down)?0xff63332c:on?0xff55382b:0xff3a4650),
                0,r.getY(),juce::Colour(on?0xff211916:0xff141a22),0,r.getBottom(),false));
            g.fillRoundedRectangle(r,5.f);
            g.setColour(edge.withMultipliedAlpha(isEnabled()?1.f:.5f));g.drawRoundedRectangle(r,5.f,1.f);
            if(close&&view_->closeGlyph_)view_->closeGlyph_->drawWithin(g,r.reduced(5),juce::RectanglePlacement::centred,1.f);
            else view_->label(g,getButtonText(),r.toNearestInt(),10,isEnabled()?0xfffae2cb:0xff978574);
            if(hasKeyboardFocus(false)){g.setColour(edge.brighter());g.drawRoundedRectangle(r.reduced(1.4f),4,1);}
        }
    private:
        VocalThrowAfterglowWindow* view_=nullptr;
    };
    struct DialLook final : juce::LookAndFeel_V4 {
        void drawRotarySlider(juce::Graphics&,int,int,int,int,float,float,float,juce::Slider&) override {}
        void drawLinearSlider(juce::Graphics&,int,int,int,int,float,float,float,
                              juce::Slider::SliderStyle,juce::Slider&) override {}
    };
    static juce::Image image(const char* id){
        int size=0;const auto* bytes=BinaryData::getNamedResource(id,size);
        return bytes?juce::ImageCache::getFromMemory(bytes,size):juce::Image{};
    }
    void label(juce::Graphics& g,const juce::String& text,R r,float points,
                      juce::uint32 colour=0xffded3c5,
                      juce::Justification align=juce::Justification::centred) {
        g.setColour(juce::Colour(colour));
        g.setFont(services_.inter?services_.inter(points):juce::Font(juce::FontOptions(points,juce::Font::bold)));
        g.drawFittedText(text,r,align,1);
    }
    void layer(juce::Graphics& g,int i,juce::Rectangle<float> r) {
        if(const auto& im=art_[std::size_t(i)];im.isValid()){
            juce::Graphics::ScopedSaveState state(g);
            g.setOpacity(1.f);
            g.drawImage(im,r,juce::RectanglePlacement::stretchToFit);
        }
    }
    void paintMix(juce::Graphics& g) {
        const float mix=preview_.value_or(state_?state_->settings.wet:.42f);
        constexpr float centre=595.2f,cy=138.8f,radius=45.f;
        const float start=-2.35619449f,last=start+4.71238898f*mix;
        juce::Path arc;
        if(mix>0)arc.addCentredArc(centre,cy,radius,radius,0,start,last,true);
        for(const auto& [width,colour]:std::array<std::pair<float,juce::uint32>,3>{{
            {5.8f,0x66e07e34},{3.3f,0xffff9a52},{1.25f,0xffffe3ac}}}) {
            g.setColour(juce::Colour(colour));g.strokePath(arc,{width,juce::PathStrokeType::curved,juce::PathStrokeType::rounded});
        }
        for(int i=0;i<25;++i){
            const float a=start+4.71238898f*float(i)/24.f;
            const float t=i%4?51.f:49.f;
            g.setColour(juce::Colour(i%4?0xff7e7065:0xffccb497));
            g.drawLine(centre+t*std::sin(a),cy-t*std::cos(a),
                       centre+54.f*std::sin(a),cy-54.f*std::cos(a),i%4?.8f:1.15f);
        }
        g.setColour(juce::Colour(0xffffdfac));
        g.drawLine(centre+20.f*std::sin(last),cy-20.f*std::cos(last),
                   centre+32.f*std::sin(last),cy-32.f*std::cos(last),2.2f);
        label(g,juce::String(juce::roundToInt(mix*100.f))+"%",{543,196,104,25},17,0xffffdfac);
    }
    void paintLcd(juce::Graphics& g,const Snapshot& s) {
        const bool hit=s.settings.mode==Settings::hitMode;
        label(g,detailsVisible_?(hit?"ECHO SETTINGS":"CAPTURE SETTINGS"):(hit?"HIT ECHO":"PHRASE TAIL"),{239,93,110,15},9,
              0xffb9a99c,juce::Justification::centredLeft);
        label(g,warning_.isNotEmpty()?warning_:s.sending?"SEND ON":s.tail?"ECHO TAIL":s.canThrow?"STANDBY":"OFFLINE",
              {318,93,156,15},9,amber,juce::Justification::centredRight);
        if(detailsVisible_){
            const auto& v=s.settings;
            const std::array<juce::String,6> vals{{
                juce::String(v.repeats)+(hit?" TAIL":" RPT"),juce::String(juce::roundToInt(v.captureMs))+" CAP",
                juce::String(juce::roundToInt(v.silenceMs))+" HOLD",
                juce::String(juce::roundToInt(v.thresholdDb))+" dB",
                juce::String(juce::roundToInt(v.decay*100.f))+" DEC",
                juce::String(juce::roundToInt(v.ducking*100.f))+" DUK"}};
            for(int i=0;i<6;++i)if(!hit||(i!=1&&i!=2))label(g,vals[std::size_t(i)],
                {254+(i%3)*80,109+(i/3)*24,42,20},9,amber);
        }else for(int side=0;side<2;++side){
            label(g,side?"R":"L",{239,112+20*side,14,15},9);
            for(int i=0;i<5;++i){
                const auto r=juce::Rectangle<float>{261.f+42.f*float(i),117.f+20.f*float(side),32.f,4.f};
                // Only animate on observed tail. This is status, not a claimed PCM level meter.
                if(s.tail){
                    const auto d=(step_+i+side*2)%9;
                    g.setColour(juce::Colour(amber).withAlpha(d<3?.22f:.06f));g.fillRoundedRectangle(r.expanded(d<3?3.f:1.f),4);
                    g.setColour(juce::Colour(amber).withAlpha(d<3?.9f:.23f));
                }else g.setColour(juce::Colour(0xff392923));
                g.fillRoundedRectangle(r,2);
            }
        }
        const bool musicLocked=s.tempo==Snapshot::Tempo::locked;
        label(g,juce::String(juce::roundToInt(musicLocked?s.musicBpm:s.settings.bpm)),{239,157,55,31},26,0xffffe7d6);
        label(g,musicLocked?"SYNC":s.tempo==Snapshot::Tempo::listening?"TAP*":"BPM",{292,162,28,27},8);
    }
    void timerCallback() override {
        if(!isShowing()){stopTimer();return;}
        ++step_;
        if(juce::Time::getMillisecondCounter()-warningAt_>1600u)warning_.clear();
        if(juce::Time::getMillisecondCounter()-previewAt_>180u&&!dragging_)preview_.reset();
        sync();
    }
    void sync() {
        state_=read_();
        if(!state_){hide();return;}
        const auto& s=*state_;
        trigger_.setEnabled(s.canThrow&&!s.bypass&&!s.blocked);
        range_.setEnabled(s.canSet);
        tap_.setEnabled(s.canSet);
        bypass_.setEnabled(bool(power_)&&s.canSet);
        bypass_.setButtonText(s.bypass?"FX OFF":"FX ON");
        bypass_.setToggleState(!s.bypass,juce::dontSendNotification);
        details_.setToggleState(detailsVisible_,juce::dontSendNotification);
        for(int i=0;i<4;++i){
            rhythm_[std::size_t(i)].setEnabled(s.canSet);
            rhythm_[std::size_t(i)].setToggleState(s.settings.division==i,juce::dontSendNotification);
        }
        const bool hit=s.settings.mode==Settings::hitMode;
        hitMode_.setButtonText(hit?"HIT":"USE HIT");
        hitMode_.setEnabled(!hit&&s.canSet&&!s.blocked);
        hitMode_.setToggleState(hit,juce::dontSendNotification);
        trigger_.setButtonText(hit?"HIT":"THROW");
        for(int i=0;i<6;++i){
            auto& minus=minus_[std::size_t(i)];auto& plus=plus_[std::size_t(i)];
            const bool shown=detailsVisible_&&menu_==Menu::closed&&(!hit||(i!=1&&i!=2));
            minus.setVisible(shown);plus.setVisible(shown);
            minus.setEnabled(s.canSet);plus.setEnabled(s.canSet);
        }
        refreshMenu();
        if(!preview_&&!dragging_)range_.setValue(double(s.settings.wet)*100.,juce::dontSendNotification);
        repaint({50,79,616,143});
    }
    void warn(const juce::String& text){warning_=text;warningAt_=juce::Time::getMillisecondCounter();repaint({223,79,269,128});}
    void accept(std::optional<Settings> next) {
        if(!submit_(next))warn(next?"SETTINGS UNAVAILABLE":"THROW NOT READY");
        sync();
    }
    template <class Fn> void edit(Fn fn) {
        auto current=read_();
        if(!current||!current->canSet){warn("SETTINGS UNAVAILABLE");return;}
        auto next=current->settings;fn(next);accept(next);
    }
    void sendMix(){
        if(preview_){previewAt_=juce::Time::getMillisecondCounter();edit([this](Settings& s){s.wet=*preview_;});}
    }
    void editDetail(int index,int delta){
        edit([index,delta](Settings& s){
            switch(index){
                case 0:s.repeats=juce::jlimit(1,6,s.repeats+delta);break;
                case 1:s.captureMs=juce::jlimit(80.f,1500.f,s.captureMs+float(delta*20));break;
                case 2:s.silenceMs=juce::jlimit(80.f,900.f,s.silenceMs+float(delta*20));break;
                case 3:s.thresholdDb=juce::jlimit(-65.f,-15.f,s.thresholdDb+float(delta));break;
                case 4:s.decay=juce::jlimit(.15f,.9f,s.decay+float(delta)*.05f);break;
                case 5:s.ducking=juce::jlimit(0.f,1.f,s.ducking+float(delta)*.05f);break;
                default:break;
            }
        });
    }
    void tap(){
        const auto now=juce::Time::getMillisecondCounter();
        const auto gap=now-lastTap_;lastTap_=now;
        if(gap>=300&&gap<=1000)edit([gap](Settings& s){s.bpm=60000.f/float(gap);});
    }
    enum class Menu { closed, presets, music, edit };
    static Settings factory(int index){
        Settings s{};s.mode=Settings::hitMode;
        if(index==1){s.division=1;s.repeats=4;s.decay=.6f;}
        else if(index==2){s.bpm=72.f;s.wet=.48f;}
        else if(index==3){s.repeats=1;s.wet=.35f;}
        return s;
    }
    void refreshMenu(){
        const bool closed=menu_==Menu::closed;
        const bool browsing=menu_==Menu::presets||menu_==Menu::music;
        const bool canEdit=state_&&state_->canSet&&!state_->blocked;
        tap_.setVisible(closed);
        presets_.setVisible(closed);music_.setVisible(closed);
        presets_.setEnabled(canEdit);
        music_.setEnabled(state_&&state_->canThrow&&bool(services_.music));
        previous_.setVisible(browsing);next_.setVisible(browsing);chosen_.setVisible(browsing);
        chosen_.setEnabled(menu_==Menu::music?!sources_.empty():canEdit&&!entries_.empty());
        return_.setVisible(!closed);confirm_.setVisible(menu_==Menu::edit);
        name_.setVisible(menu_==Menu::edit&&(operation_==PresetEdit::saveAs||operation_==PresetEdit::rename));
        for(std::size_t i=0;i<libraryOps_.size();++i){
            auto& key=libraryOps_[i];key.setVisible(menu_==Menu::presets);
            key.setEnabled(canEdit&&(i==0||index_>=4));
        }
        if(browsing){
            const auto n=menu_==Menu::music?sources_.size():entries_.size();
            if(index_<n)chosen_.setButtonText(menu_==Menu::music?sources_[index_].name:entries_[index_].name);
            previous_.setEnabled(n>1);next_.setEnabled(n>1);
        }
        repaint({223,79,269,128});
    }
    void paintMenu(juce::Graphics& g){
        const char* title=menu_==Menu::music?"SHARED TEMPO SOURCE":menu_==Menu::presets?"VOCAL THROW PRESETS":
            operation_==PresetEdit::remove?"DELETE PRESET?":operation_==PresetEdit::overwrite?"OVERWRITE SELECTED PRESET?":
            operation_==PresetEdit::rename?"RENAME PRESET":"SAVE ACCEPTED SETTINGS AS";
        label(g,title,{239,92,235,18},10,amber);
        if(menu_==Menu::edit&&!name_.isVisible()&&index_<entries_.size())
            label(g,entries_[index_].name,{239,115,235,21},10);
        if(warning_.isNotEmpty())label(g,warning_,{240,168,178,21},9,amber);
    }
    void openLibrary(){
        entries_={{"","Concert"},{"","Fast Echo"},{"","Ballad"},{"","Last Word"}};
        if(services_.presets){auto user=services_.presets();entries_.insert(entries_.end(),user.begin(),user.end());}
        index_=0;warning_.clear();menu_=Menu::presets;sync();
    }
    void openMusic(){
        sources_=services_.music?services_.music():std::vector<Source>{};
        if(sources_.empty()){warn("SOURCE UNAVAILABLE");return;}
        index_=0;
        if(state_)for(std::size_t i=0;i<sources_.size();++i)if(sources_[i].id==state_->musicSource)index_=i;
        warning_.clear();menu_=Menu::music;sync();
    }
    void leaveMenu(){
        menu_=Menu::closed;sync();grabKeyboardFocus();
    }
    void advance(int step){
        const auto n=menu_==Menu::music?sources_.size():entries_.size();
        if(n)index_=std::size_t((int(index_)+int(n)+step)%int(n));
        refreshMenu();
    }
    void choose(){
        if(menu_==Menu::music){
            if(index_>=sources_.size()||!services_.selectMusic||!services_.selectMusic(sources_[index_]))
                {warn("SOURCE CHANGED — REOPEN");return;}
        }else if(menu_==Menu::presets&&index_<entries_.size()){
            const auto s=index_<4?std::optional<Settings>{factory(int(index_))}:
                services_.load?services_.load(entries_[index_].id):std::nullopt;
            if(!s||!submit_(s)){warn("PRESET NOT APPLIED");return;}
        }else return;
        leaveMenu();
    }
    void beginLibraryEdit(PresetEdit op){
        if(index_>=entries_.size()||(op!=PresetEdit::saveAs&&index_<4))return;
        operation_=op;menu_=Menu::edit;
        name_.setText(op==PresetEdit::rename?entries_[index_].name:juce::String{},false);
        refreshMenu();
        if(name_.isVisible()){name_.grabKeyboardFocus();name_.selectAll();}
    }
    void commitLibraryEdit(){
        if(menu_!=Menu::edit||index_>=entries_.size()||!services_.edit)return;
        const auto error=services_.edit(operation_,entries_[index_].id,name_.getText().trim());
        if(error.isNotEmpty()){warn(error);return;}
        openLibrary();
    }
    juce::Component& mixer_;
    Read read_;
    Submit submit_;
    Power power_;
    Services services_;
    std::optional<Snapshot> state_;
    std::array<juce::Image,10> art_{};
    std::unique_ptr<juce::Drawable> closeGlyph_;
    Key close_,trigger_,tap_,bypass_,details_;
    std::array<Key,4> rhythm_{};
    Key hitMode_;
    std::array<Key,6> minus_{},plus_{};
    Key presets_,music_,previous_,next_,chosen_,confirm_,return_;
    std::array<Key,4> libraryOps_{};
    juce::TextEditor name_;
    std::vector<Entry> entries_;
    std::vector<Source> sources_;
    Menu menu_=Menu::closed;
    PresetEdit operation_=PresetEdit::saveAs;
    std::size_t index_=0;
    DialLook dialLook_;
    juce::Slider range_;
    juce::ComponentDragger drag_;
    juce::Image faceplate_;
    std::vector<juce::uint8> dragMask_;
    bool movingWindow_=false;
    std::optional<float> preview_;
    juce::String warning_;
    juce::uint32 warningAt_=0,previewAt_=0,lastTap_=0,step_=0;
    bool dragging_=false,detailsVisible_=false;
};
} // namespace armix::ui
