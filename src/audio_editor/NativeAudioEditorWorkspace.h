// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/audio_editor/EditorService.h"
#include "../../engine/audio_editor/WorkspacePlacement.h"
#include "../../engine/audio_editor/ClipPixels.h"
#include "../NativeOwnedFloatingWindow.h"
#include "../ArSonFloatingCloseButton.h"
#include "../MixerLedMeter.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <ARMixReverbInterBinary.h>
#include <AudioEditorArtworkData.h>
#include <BinaryData.h>
#include <functional>

namespace armix::editor::ui {
using RectI=juce::Rectangle<int>;
inline juce::Font inter(float size){
    static const auto face=juce::Typeface::createSystemTypefaceFor(
        ARMixReverbInter::InterRegular_ttf,static_cast<std::size_t>(ARMixReverbInter::InterRegular_ttfSize));
    return juce::Font(juce::FontOptions(face).withHeight(size));
}
inline juce::Colour color(unsigned v){return juce::Colour(v);}
inline void label(juce::Graphics& g,juce::String s,RectI r,float size=11.f,
                  unsigned ink=0xffc9d5d6,juce::Justification align=juce::Justification::centredLeft){
    if(r.isEmpty())return;
    g.setFont(inter(size));g.setColour(color(ink));g.drawFittedText(s,r,align,1);
}
inline fs::path pathFor(const juce::File& file){
#if JUCE_WINDOWS
    return fs::path(file.getFullPathName().toWideCharPointer());
#else
    return fs::path(file.getFullPathName().toStdString());
#endif
}
inline juce::File fileFor(const fs::path& path){
#if JUCE_WINDOWS
    return juce::File(juce::String(path.wstring().c_str()));
#else
    return juce::File(juce::String(path.string()));
#endif
}
// Reuse the native player's installed JUCE codecs. Decoder + conversion
// remain on the application worker. Mono is explicitly duplicated; no
// implicit multichannel downmix. The source is never rewritten.
inline bool decodeAudio(ProjectStore& store,const fs::path& path,const EditorService::Cancel& cancel){
    juce::AudioFormatManager formats;formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(fileFor(path)));
    if(!reader||reader->numChannels<1||reader->numChannels>2||
       !std::isfinite(reader->sampleRate)||reader->sampleRate<8000||reader->sampleRate>384000||
       reader->lengthInSamples<=0)return false;
    const auto rate=static_cast<unsigned>(std::llround(reader->sampleRate));
    return store.importDecoded(rate,reader->lengthInSamples,
        [&](Frame at,int n,float* l,float* r){
            float* dest[]{l,r};
            if(!reader->read(dest,static_cast<int>(reader->numChannels),at,n))return false;
            if(reader->numChannels==1)std::copy_n(l,n,r);
            return true;
        },cancel);
}
inline std::unique_ptr<juce::Drawable> glyph(const char* file){
    for(int i=0;i<AudioEditorArtworkData::namedResourceListSize;++i){
        const auto* name=AudioEditorArtworkData::namedResourceList[i];
        if(juce::String(AudioEditorArtworkData::getNamedResourceOriginalFilename(name))!=file)continue;
        int n=0;const auto* bytes=AudioEditorArtworkData::getNamedResource(name,n);
        if(!bytes||n<=0)return {};
        // Only currentColor tint changes; retain original 24x24 SVG geometry.
        const auto svg=juce::String::fromUTF8(bytes,n).replace("currentColor","#dfe4e5");
        if(auto xml=juce::parseXML(svg))return juce::Drawable::createFromSVG(*xml);
        return {};
    }
    return {};
}
inline juce::Image brushed(){
    for(int i=0;i<BinaryData::namedResourceListSize;++i){
        const auto* name=BinaryData::namedResourceList[i];
        if(juce::String(BinaryData::getNamedResourceOriginalFilename(name))=="dlms-v71-brushed.png"){
            int n=0;const auto* bytes=BinaryData::getNamedResource(name,n);
            return juce::ImageFileFormat::loadFrom(bytes,static_cast<std::size_t>(n));
        }
    }
    return {};
}
// Actual Figma V3 Lucide assets, fixed socket and moving metal cap.
// One cached SVG per control; no parsing, blur or image allocation in paint.
class Key final:public juce::Button{
public:
    Key(juce::String title,const char* icon,int glyphSize):juce::Button(title),icon_(glyph(icon)),glyphSize_(glyphSize){
        setButtonText(title);setTooltip(title);setTitle(title);setWantsKeyboardFocus(true);
        juce::GlyphArrangement glyphs;glyphs.addLineOfText(inter(10.f),title,0.f,0.f);
        textWidth_=static_cast<int>(std::ceil(glyphs.getBoundingBox(0,-1,true).getWidth()))+2;
    }
    void compact(bool b){if(compact_!=b){compact_=b;repaint();}}
    void recordLamp(bool b){if(record_!=b){record_=b;repaint();}}
    void paintButton(juce::Graphics& g,bool hover,bool down)override{
        const auto r=getLocalBounds().toFloat().reduced(.5f);
        g.setColour(color(0xff0d1114));g.fillRoundedRectangle(r,4.f);
        auto cap=r.reduced(1.f).withTrimmedBottom(2.f).translated(0.f,down?1.f:0.f);
        if(cap.isEmpty())return;
        const bool on=getToggleState()||record_;
        const auto top=color(record_?0xff923f3d:on?0xff52786d:0xff485157);
        const auto bottom=color(record_?0xff4e2528:on?0xff30483f:0xff292f33);
        g.setColour(color(0x88000000));g.fillRoundedRectangle(cap.translated(0,1),3.f);
        juce::ColourGradient grad(top.brighter(hover?.09f:0.f),cap.getX(),cap.getY(),bottom,cap.getX(),cap.getBottom(),false);
        g.setGradientFill(grad);g.fillRoundedRectangle(cap,3.f);
        g.setColour(color(on?0xff739387:0xff626a6d).withMultipliedAlpha(isEnabled()?1.f:.5f));
        g.drawRoundedRectangle(cap,3.f,.7f);
        if(hasKeyboardFocus(false)){g.setColour(color(0xff8dc9c3));g.drawRoundedRectangle(r.reduced(1),3,1);}
        const float opacity=isEnabled()?1.f:.42f;
        const bool showText=!compact_&&getWidth()>46;
        const int h=std::max(8,std::min({glyphSize_-2,getWidth()-6,getHeight()-6})); // preserve SVG viewBox breathing room
        const auto font=inter(10.f);
        const int textWidth=showText?juce::jmin(juce::jmax(0,getWidth()-h-12),textWidth_):0;
        const int x=std::max(2,(getWidth()-h-(showText?textWidth+4:0))/2);
        if(icon_)icon_->drawWithin(g,juce::Rectangle<float>(float(x),float((getHeight()-h)/2+(down?1:0)),float(h),float(h)),
                                   juce::RectanglePlacement::centred,opacity);
        if(showText){g.setFont(font);g.setColour(color(0xffdfe4e5).withMultipliedAlpha(opacity));
            g.drawFittedText(getButtonText(),{x+h+4,down?1:0,textWidth,getHeight()},juce::Justification::centredLeft,1);}
    }
private:
    std::unique_ptr<juce::Drawable> icon_;
    int glyphSize_{},textWidth_{};
    bool compact_{},record_{};
};
class RailGainLook final:public juce::LookAndFeel_V4{
public:
    void drawLinearSlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float,float,
                          const juce::Slider::SliderStyle,juce::Slider&)override{
        auto track=juce::Rectangle<float>(float(x),float(y+h/2)-2.5f,float(w),5.f);
        g.setColour(color(0xff11191b));g.fillRoundedRectangle(track,2.5f);
        g.setColour(color(0xff60716f));g.fillRoundedRectangle(track.withWidth(std::clamp(pos-float(x),0.f,float(w))),2.5f);
        auto cap=juce::Rectangle<float>(12.f,14.f).withCentre({pos,float(y+h/2)});
        g.setColour(color(0xff101619));g.fillRoundedRectangle(cap.translated(0,1.5f),2);
        g.setGradientFill(juce::ColourGradient(color(0xffbfc7c6),cap.getX(),cap.getY(),color(0xff667174),cap.getX(),cap.getBottom(),false));
        g.fillRoundedRectangle(cap,2);
    }
};
class Workspace final:public juce::Component,private juce::Timer{
    struct Control{std::unique_ptr<Key> key;int width{};bool keepText{};};
    enum class Gesture{none,range,move,trimLeft,trimRight,overview};
public:
    Workspace(EditorService& service,RecorderService& recorder,PreviewTransport& preview)
        :service_(service),recorder_(recorder),preview_(preview),grain_(brushed()){
        setOpaque(true);setWantsKeyboardFocus(true);meterPainter_.prepare(20);
        add(header_,"Dock L","arrow-left-right.svg",84,[this]{place(Placement::dockLeft);});
        add(header_,"Dock R","arrow-left-right.svg",84,[this]{place(Placement::dockRight);});
        add(header_,"Float","scan.svg",76,[this]{place(Placement::floating);});
        add(header_,"Layout","chevron-down.svg",80,[this]{layoutMenu();});
        add(header_,"Open","folder-open.svg",32,[this]{choose(EditorOp::open);});
        add(header_,"Save","save.svg",32,[this]{command(EditorOp::save);});
        exportAll_=add(header_,"Export","download.svg",100,[this]{choose(EditorOp::exportAudio,false);});
        exportAll_->setTooltip("Export entire edited audio (WAV24)");
        rec_=add(captureKeys_,"REC","circle.svg",64,[this]{service_.record();});
        add(captureKeys_,"Pause REC","pause.svg",32,[this]{service_.pause();});
        add(captureKeys_,"Stop REC","square.svg",32,[this]{service_.stopCapture();});
        add(audition_,"Start","skip-back.svg",32,[this]{cursor_=0;service_.stopPreview();repaint(plot_);repaint(cursorDisplay_);});
        play_=add(audition_,"Play","play.svg",56,[this]{play();});
        add(audition_,"Pause","pause.svg",32,[this]{pausePreview();});
        add(audition_,"Stop","square.svg",32,[this]{service_.stopPreview();cursor_=selection_.valid()?selection_.begin:0;repaint(plot_);repaint(cursorDisplay_);});
        add(audition_,"End","skip-forward.svg",32,[this]{service_.stopPreview();cursor_=length();repaint(plot_);repaint(cursorDisplay_);});
        loopKey_=add(audition_,"Loop","repeat.svg",32,[this]{loop_=!loop_;loopKey_->setToggleState(loop_,juce::dontSendNotification);});
        add(nav_,"Zoom out","zoom-out.svg",32,[this]{zoom(2.0);});
        add(nav_,"Zoom in","zoom-in.svg",32,[this]{zoom(.5);});
        add(nav_,"Fit","maximize.svg",32,[this]{fit();});
        snapKey_=add(nav_,"Snap","magnet.svg",64,[this]{snap_=!snap_;snapKey_->setToggleState(snap_,juce::dontSendNotification);});
        snapKey_->setToggleState(true,juce::dontSendNotification);
        add(edits_,"Select","mouse-pointer-2.svg",66,[this]{gesture_=Gesture::none;grabKeyboardFocus();});
        add(edits_,"Split","split.svg",64,[this]{command(EditorOp::split);});
        add(edits_,"Trim","crop.svg",64,[this]{trimSelection();});
        add(edits_,"Cut","scissors.svg",60,[this]{command(EditorOp::cut);});
        add(edits_,"Copy","copy.svg",64,[this]{command(EditorOp::copy);});
        add(edits_,"Paste","clipboard-paste.svg",68,[this]{command(EditorOp::paste);});
        add(edits_,"Delete","trash-2.svg",72,[this]{command(EditorOp::erase);});
        add(edits_,"Join","link-2.svg",60,[this]{command(EditorOp::join);});
        add(edits_,"Silence","volume-x.svg",76,[this]{command(EditorOp::silence);});
        add(edits_,"Gain","volume-2.svg",62,[this]{gainMenu();});
        add(edits_,"Fade in","trending-up.svg",76,[this]{command(EditorOp::fadeIn);});
        add(edits_,"Fade out","trending-down.svg",82,[this]{command(EditorOp::fadeOut);});
        add(edits_,"Normalize","audio-lines.svg",92,[this]{command(EditorOp::normalize,.891250938);});
        undo_=add(edits_,"Undo","undo-2.svg",66,[this]{command(EditorOp::undo);});
        redo_=add(edits_,"Redo","redo-2.svg",66,[this]{command(EditorOp::redo);});
        rippleKey_=add(edits_,"Ripple","move-horizontal.svg",82,[this]{ripple_=!ripple_;rippleKey_->setToggleState(ripple_,juce::dontSendNotification);});
        rippleKey_->setToggleState(true,juce::dontSendNotification);
        add(footerKeys_,"Import","file-plus.svg",86,[this]{choose(EditorOp::importAudio);});
        exportRange_=add(footerKeys_,"Export selection","download.svg",140,[this]{choose(EditorOp::exportAudio,true);});
        exportRange_->setTooltip("Select a time range, then export only that range");
        initTime(start_,"Selection start");initTime(end_,"Selection end");
        start_.setText(time(0),false);end_.setText(time(0),false);
        start_.onReturnKey=[this]{readSelection();};end_.onReturnKey=[this]{readSelection();};
        mute_=add(railKeys_,"Mute","volume-x.svg",62,[this]{
            monitorMuted_=!monitorMuted_;mute_->setToggleState(monitorMuted_,juce::dontSendNotification);applyMonitorGain();
        });
        mute_->setTooltip("Mute playback only; recording and export unaffected");
        monitorGain_.setName("Editor monitor gain");monitorGain_.setTitle("Editor monitor gain");
        monitorGain_.setSliderStyle(juce::Slider::LinearHorizontal);monitorGain_.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
        monitorGain_.setRange(-60.,12.,.5);monitorGain_.setValue(0.,juce::dontSendNotification);
        monitorGain_.setSkewFactorFromMidPoint(0.);
        monitorGain_.setDoubleClickReturnValue(true,0.);monitorGain_.setTooltip("Audition gain only; double-click resets to 0 dB");
        monitorGain_.setLookAndFeel(&railLook_);monitorGain_.onValueChange=[this]{applyMonitorGain();};
        addAndMakeVisible(monitorGain_);
        refresh();
    }
    ~Workspace()override{stopTimer();chooser_.reset();monitorGain_.setLookAndFeel(nullptr);}
    std::function<void(Placement)> onPlacement;
    void setPlacementFeedback(Placement desired,Placement effective){
        if(desiredPlacement_==desired&&effectivePlacement_==effective)return;
        desiredPlacement_=desired;effectivePlacement_=effective;
        header_[0].key->setToggleState(effective==Placement::dockLeft,juce::dontSendNotification);
        header_[1].key->setToggleState(effective==Placement::dockRight,juce::dontSendNotification);
        header_[2].key->setToggleState(effective==Placement::floating,juce::dontSendNotification);
        repaint(title_);repaint(footerText_);
    }
    void visibilityChanged()override{
        if(isShowing()){refresh();startTimerHz(15);}else stopTimer();
    }
    void parentHierarchyChanged()override{visibilityChanged();}
    void resized()override{
        auto area=getLocalBounds().reduced(7);
        title_=area.removeFromTop(35);area.removeFromTop(5);
        auto right=title_.reduced(5,4);
        const bool compactHeader=right.getWidth()<760;
        for(auto it=header_.rbegin();it!=header_.rend();++it){
            const int w=compactHeader?32:it->width;
            it->key->compact(compactHeader||it->width<=32);
            it->key->setBounds(right.removeFromRight(w));right.removeFromRight(5);
        }
        titleText_=right;
        const bool narrow=area.getWidth()<900;
        const bool compactTransport=area.getWidth()<1180;
        transport_=area.removeFromTop(narrow?128:81);area.removeFromTop(5);
        auto tr=transport_.reduced(8,4);
        auto second=narrow?tr.removeFromBottom(58):RectI{};
        auto left=tr.removeFromLeft(compactTransport?150:170);
        captureLabel_=left.removeFromTop(13);layoutSingle(captureKeys_,left.removeFromTop(33),false);
        captureStatus_=left.removeFromTop(18);tr.removeFromLeft(8);
        auto audition=tr.removeFromLeft(compactTransport?204:240);
        auditionLabel_=audition.removeFromTop(13);layoutSingle(audition_,audition.removeFromTop(33),true);
        auditionStatus_=audition.removeFromTop(18);tr.removeFromLeft(8);
        if(narrow)tr=second;
        auto tc=tr.removeFromLeft(std::min(254,std::max(110,tr.getWidth()/3)));
        cursorLabel_=tc.removeFromTop(13);cursorDisplay_=tc.removeFromTop(40);
        tr.removeFromLeft(8);
        auto meter=tr.removeFromLeft(std::min(160,std::max(0,tr.getWidth()/2)));
        meterLabel_=meter.removeFromTop(13);meterBounds_=meter.removeFromTop(26);
        tr.removeFromLeft(6);
        navLabel_=tr.removeFromTop(13);layoutSingle(nav_,tr.removeFromTop(28),compactTransport);
        formatStatus_=tr.removeFromTop(20);
        // Keep labels in compact dock; wrap at actual key boundaries.
        const int editWidth=std::max(1,area.getWidth()-14);
        const bool compactTools=area.getWidth()<760;
        int rows=1,used=0;
        for(std::size_t i=0;i<edits_.size();++i){const int w=std::min(editKeyWidth(i,compactTools),editWidth);if(used&&used+w>editWidth){++rows;used=0;}used+=w+4;}
        toolbar_=area.removeFromTop(13+rows*28+5);area.removeFromTop(5);
        layoutWrap(edits_,toolbar_.reduced(7,3).withTrimmedTop(11),compactTools);
        const bool compactFooter=area.getWidth()<780;
        footer_=area.removeFromBottom(compactFooter?76:64);area.removeFromBottom(4);
        timeline_=area;auto body=timeline_.reduced(3);
        rail_=body.removeFromLeft(area.getWidth()<1000?92:130);
        ruler_=body.removeFromTop(22);
        overview_=body.removeFromBottom(21).reduced(1,2);
        plot_=body.reduced(1,1);
        mute_->setBounds(rail_.getX()+7,rail_.getY()+40,std::min(62,rail_.getWidth()-14),23);
        gainLabel_=RectI(rail_.getX()+7,rail_.getY()+66,rail_.getWidth()-14,12);
        monitorGain_.setBounds(gainLabel_.withY(gainLabel_.getBottom()).withHeight(18));
        mute_->setVisible(rail_.getHeight()>=105);monitorGain_.setVisible(rail_.getHeight()>=105);
        auto f=footer_.reduced(8,4);
        auto fields=compactFooter?f.removeFromTop(39):f.removeFromLeft(std::min(400,f.getWidth()/2));
        fieldLabel_=fields.removeFromTop(13);
        auto values=fields.removeFromTop(24);
        const int fieldWidth=values.getWidth()/3;
        start_.setBounds(values.removeFromLeft(fieldWidth).reduced(2,0));
        end_.setBounds(values.removeFromLeft(fieldWidth).reduced(2,0));
        selectionLength_=values.reduced(2,0);
        auto keys=f.removeFromRight(std::min(238,f.getWidth()));
        layoutSingle(footerKeys_,keys.removeFromTop(27),keys.getWidth()<180);
        footerText_=f;requestWave(false);
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(color(0xff23282c));
        juce::ColourGradient body(color(0xff3a4145),0,0,color(0xff23282c),0,float(getHeight()),false);
        g.setGradientFill(body);g.fillRect(getLocalBounds());
        g.setColour(color(0xff596268));g.drawRect(getLocalBounds(),1);
        panel(g,title_,0xff30373b);if(grain_.isValid()){
            juce::Graphics::ScopedSaveState saved(g);g.reduceClipRegion(title_);
            g.setTiledImageFill(grain_,0,0,.15f);g.fillRect(title_);
        }
        label(g,"RECORD",titleText_.withWidth(112),11.f,0xffb7c5c7);
        const bool dockFallback=(desiredPlacement_==Placement::dockLeft||desiredPlacement_==Placement::dockRight)&&effectivePlacement_==Placement::full;
        label(g,dockFallback?juce::String("Dock pending - widen window"):projectName(),titleText_.withTrimmedLeft(112),11.f,dockFallback?0xffe3aa83:0xff9facae);
        panel(g,transport_,0xff242a2e);panel(g,toolbar_,0xff252c30);
        label(g,"CAPTURE / MAIN L/R",captureLabel_,10,0xffaeb9b9);
        label(g,"PLAYBACK / MAIN",auditionLabel_,10,0xffaeb9b9);
        label(g,captureText(),captureStatus_,10,recording()?0xffe2a39c:0xffaeb9b9);
        label(g,previewText(),auditionStatus_,10,0xffb3c9c8);
        label(g,"EDIT CURSOR",cursorLabel_,10);
        recess(g,cursorDisplay_);label(g,time(cursor_),cursorDisplay_.reduced(8,0),23.f,0xffd0e4d7);
        label(g,"CAPTURE LEVEL",meterLabel_,9);
        if(g.clipRegionIntersects(meterBounds_))paintMeter(g);
        label(g,"VIEW / SNAP",navLabel_,10);
        label(g,juce::String(rate())+" Hz · Stereo · WAV24",formatStatus_,10);
        label(g,"EDIT TOOLS / CLIP / PROCESS / HISTORY",toolbar_.reduced(8,2).withHeight(13),9,0xffaeb9b9);
        if(g.clipRegionIntersects(timeline_))paintTimeline(g);
        panel(g,footer_,0xff252c30);
        label(g,"START",fieldLabel_.withX(start_.getX()).withWidth(start_.getWidth()),9,0xffb1bebf);
        label(g,"END",fieldLabel_.withX(end_.getX()).withWidth(end_.getWidth()),9,0xffb1bebf);
        label(g,"LENGTH",fieldLabel_.withX(selectionLength_.getX()).withWidth(selectionLength_.getWidth()),9,0xffb1bebf);
        recess(g,selectionLength_);label(g,time(selection_.valid()?selection_.length():0),selectionLength_.reduced(4,0),11,0xffd0e4d7);
        label(g,juce::String(view_?static_cast<int>(view_->timeline.clips.size()):0)+" clips · "+time(length()),footerText_.withHeight(19),11);
        const auto status=dockFallback?juce::String("Dock unavailable here; resize or Float"):view_?juce::String::fromUTF8(view_->message.c_str()):juce::String("Ready");
        label(g,status,footerText_.withTrimmedTop(20).withHeight(19),10,view_&&!view_->ok?0xffe3aa83:0xff9faeb0);
    }
    void mouseDown(const juce::MouseEvent& e)override{
        if(e.mods.isPopupMenu()&&plot_.contains(e.getPosition())){editMenu();return;}
        if(ruler_.contains(e.getPosition())&&length()){
            grabKeyboardFocus();cursor_=snapFrame(frameAt(e.x));selection_={cursor_,cursor_};syncFields();repaint(plot_);repaint(cursorDisplay_);return;
        }
        if(overview_.contains(e.getPosition())){
            gesture_=Gesture::overview;overviewAt(e.x);return;
        }
        if(!plot_.contains(e.getPosition())||!length())return;
        grabKeyboardFocus();anchor_=snapFrame(frameAt(e.x));cursor_=anchor_;
        selection_={anchor_,anchor_};gesture_=Gesture::range;dragClip_=0;
        if(view_&&e.y<plot_.getY()+20){
            for(const auto& c:view_->timeline.clips){
                const bool leftEdge=c.start>=viewStart_&&c.start<=viewStart_+visibleFrames_&&std::abs(e.x-xAt(c.start))<=7;
                const bool rightEdge=c.end()>=viewStart_&&c.end()<=viewStart_+visibleFrames_&&std::abs(e.x-xAt(c.end()))<=7;
                if(leftEdge||rightEdge||(c.start<=anchor_&&anchor_<c.end())){
                    dragClip_=c.id;dragClipRange_={c.start,c.end()};
                    if(rightEdge&&!leftEdge)gesture_=Gesture::trimRight;
                    else if(leftEdge)gesture_=Gesture::trimLeft;
                    else gesture_=Gesture::move;
                    selection_=dragClipRange_;break;
                }
            }
        }
        syncFields();repaint(plot_);repaint(cursorDisplay_);
    }
    void mouseDrag(const juce::MouseEvent& e)override{
        if(gesture_==Gesture::overview){overviewAt(e.x);return;}
        if(gesture_==Gesture::none)return;
        const auto f=snapFrame(frameAt(e.x));cursor_=f;
        if(gesture_==Gesture::range)selection_={std::min(anchor_,f),std::max(anchor_,f)};
        else if(gesture_==Gesture::move){
            const auto start=std::clamp<Frame>(dragClipRange_.begin+f-anchor_,0,maxFrame-dragClipRange_.length());
            selection_={start,start+dragClipRange_.length()};
        }else if(gesture_==Gesture::trimLeft)selection_={std::clamp(f,dragClipRange_.begin,dragClipRange_.end-1),dragClipRange_.end};
        else selection_={dragClipRange_.begin,std::clamp(f,dragClipRange_.begin+1,dragClipRange_.end)};
        syncFields();repaint(plot_);repaint(cursorDisplay_);
    }
    void mouseUp(const juce::MouseEvent&)override{
        if(gesture_==Gesture::move&&dragClip_&&selection_.begin!=dragClipRange_.begin){
            EditorCommand c;c.op=EditorOp::move;c.clip=dragClip_;c.at=selection_.begin;submit(c);
        }else if((gesture_==Gesture::trimLeft||gesture_==Gesture::trimRight)&&dragClip_&&selection_.valid()&&(selection_.begin!=dragClipRange_.begin||selection_.end!=dragClipRange_.end)){
            EditorCommand c;c.op=EditorOp::trim;c.clip=dragClip_;c.range=selection_;submit(c);
        }
        gesture_=Gesture::none;
    }
    void mouseWheelMove(const juce::MouseEvent& e,const juce::MouseWheelDetails& wheel)override{
        if(!plot_.contains(e.getPosition()))return;
        if(e.mods.isCtrlDown()||e.mods.isCommandDown()){cursor_=frameAt(e.x);zoom(wheel.deltaY>0?.7:1.4);}
        else{
            const auto d=wheel.deltaX!=0?wheel.deltaX:wheel.deltaY;
            viewStart_=std::clamp<Frame>(viewStart_-static_cast<Frame>(d*double(visibleFrames_)*.25),0,std::max<Frame>(0,length()-visibleFrames_));
            requestWave(true);repaint(timeline_);
        }
    }
    bool keyPressed(const juce::KeyPress& k)override{
        if(start_.hasKeyboardFocus(true)||end_.hasKeyboardFocus(true))return false;
        const bool cmd=k.getModifiers().isCommandDown()||k.getModifiers().isCtrlDown();
        const auto ch=juce::CharacterFunctions::toLowerCase(k.getTextCharacter());
        if(k==juce::KeyPress::spaceKey){play();return true;}
        if(k==juce::KeyPress::deleteKey||k==juce::KeyPress::backspaceKey){if(selection_.valid())command(EditorOp::erase);return true;}
        if(k==juce::KeyPress::escapeKey){if(gesture_!=Gesture::none){gesture_=Gesture::none;return true;}place(Placement::hidden);return true;}
        if(cmd){
            switch(ch){
            case 'a':selection_={0,length()};cursor_=0;syncFields();repaint(plot_);repaint(cursorDisplay_);return true;
            case 'x':command(EditorOp::cut);return true;case 'c':command(EditorOp::copy);return true;
            case 'v':command(EditorOp::paste);return true;case 'j':command(EditorOp::join);return true;
            case 'z':command(k.getModifiers().isShiftDown()?EditorOp::redo:EditorOp::undo);return true;
            case 'y':command(EditorOp::redo);return true;case 's':command(EditorOp::save);return true;
            default:break;
            }
        }
        return false;
    }
private:
    Key* add(std::vector<Control>& group,const char* title,const char* icon,int width,std::function<void()> action){
        const int glyphSize=(&group==&captureKeys_||&group==&audition_)?18:16;
        auto key=std::make_unique<Key>(title,icon,glyphSize);auto* result=key.get();
        result->onClick=std::move(action);addAndMakeVisible(*result);group.push_back({std::move(key),width,width>45});return result;
    }
    void applyMonitorGain(){preview_.setMonitorGain(monitorMuted_?0.f:static_cast<float>(std::pow(10.,monitorGain_.getValue()/20.)));repaint(gainLabel_);}
    static void panel(juce::Graphics& g,RectI r,unsigned fill){
        if(r.isEmpty())return;g.setColour(color(fill));g.fillRoundedRectangle(r.toFloat(),4);
        g.setColour(color(0xff404a4e));g.drawRoundedRectangle(r.toFloat().reduced(.5f),4,.65f);
    }
    static void recess(juce::Graphics& g,RectI r){
        if(r.isEmpty())return;g.setColour(color(0xff101a1a));g.fillRoundedRectangle(r.toFloat(),3);
        g.setColour(color(0xff0a1012));g.drawRoundedRectangle(r.toFloat().reduced(.5f),3,1);
    }
    void initTime(juce::TextEditor& t,const char* name){
        t.setName(name);t.setTitle(name);t.setFont(inter(11));t.setColour(juce::TextEditor::backgroundColourId,color(0xff101a1a));
        t.setColour(juce::TextEditor::textColourId,color(0xffd0e4d7));t.setColour(juce::TextEditor::outlineColourId,color(0xff3b4b4b));
        t.setInputRestrictions(18,"0123456789:.");addAndMakeVisible(t);
    }
    void layoutSingle(std::vector<Control>& group,RectI row,bool compact){
        const int available=std::max(1,row.getWidth());
        int wanted=0;for(auto& c:group)wanted+=(compact?32:c.width)+4;
        for(auto& c:group){
            const bool tiny=compact||wanted>available;
            const int w=tiny?std::clamp((available-4*int(group.size()))/std::max(1,int(group.size())),12,32):c.width;
            c.key->compact(tiny||c.width<=32);c.key->setBounds(row.removeFromLeft(std::min(w,row.getWidth())));row.removeFromLeft(std::min(4,row.getWidth()));
        }
    }
    int editKeyWidth(std::size_t i,bool compact)const{return compact&&i>=8?32:edits_[i].width;}
    void layoutWrap(std::vector<Control>& group,RectI area,bool compact){
        int x=area.getX(),y=area.getY();
        for(std::size_t i=0;i<group.size();++i){auto& c=group[i];
            const int w=editKeyWidth(i,compact);
            if(x+w>area.getRight()&&x!=area.getX()){x=area.getX();y+=28;}
            c.key->compact(w<=32);c.key->setBounds(x,y,std::min(w,area.getWidth()),25);x+=w+4;
        }
    }
    void paintMeter(juce::Graphics& g){
        if(meterBounds_.isEmpty())return;
        juce::Graphics::ScopedSaveState save(g);g.reduceClipRegion(meterBounds_);
        const float scale=std::min(float(meterBounds_.getWidth())/280.f,float(meterBounds_.getHeight())/24.f);
        if(scale<=0)return;
        g.setColour(color(0xff10191c));g.fillRect(meterBounds_);
        g.addTransform(juce::AffineTransform(0,-scale,float(meterBounds_.getX())+280.f*scale,
            scale,0,float(meterBounds_.getY())));
        meterPainter_.paint(g,0,0,meterL_);meterPainter_.paint(g,12,0,meterR_);
    }
    void timerCallback()override{refresh();}
    void refresh(){
        const auto next=service_.view();const auto oldLength=length();const auto old= view_;
        const auto capture=recorder_.snapshot();const auto ps=preview_.status();
        const bool changed=next!=view_;
        const bool activeCapture=capture.revision!=capture_.revision||capture.desired!=capture_.desired;
        const bool activePreview=ps.phase!=previewState_.phase||ps.cursor!=previewState_.cursor;
        capture_=capture;previewState_=ps;view_=next;
        const auto db=[](float a,float b){return 20.f*std::log10(std::max(1e-6f,std::max(std::abs(a),std::abs(b))));};
        const auto now=juce::Time::getMillisecondCounterHiRes();
        const auto& peak=capture_.recentPeak;
        const bool meterChanged=meterL_.observe(activeCapture,peak.present?db(peak.minL,peak.maxL):-120.f,now,20);
        const bool meterChangedR=meterR_.observe(activeCapture,peak.present?db(peak.minR,peak.maxR):-120.f,now,20);
        if(meterChanged||meterChangedR)repaint(meterBounds_);
        if(changed){
            if(view_&&(!old||old->folder!=view_->folder||old->timeline.revision!=view_->timeline.revision)){
                cursor_=std::clamp<Frame>(cursor_,0,length());
                selection_.begin=std::clamp<Frame>(selection_.begin,0,length());
                selection_.end=std::clamp<Frame>(selection_.end,selection_.begin,length());
                if(!old||old->folder!=view_->folder||visibleFrames_>=oldLength){viewStart_=0;visibleFrames_=std::max<Frame>(1,length());}
                else viewStart_=std::clamp<Frame>(viewStart_,0,std::max<Frame>(0,length()-visibleFrames_));
                requestWave(true);syncFields();
            }
            undo_->setEnabled(view_&&view_->canUndo);redo_->setEnabled(view_&&view_->canRedo);
        }
        exportAll_->setEnabled(length()>0);exportRange_->setEnabled(selection_.valid());
        rec_->recordLamp(recording());play_->setToggleState(ps.phase==PreviewTransport::Phase::playing,juce::dontSendNotification);
        if(activePreview&&ps.phase==PreviewTransport::Phase::playing){cursor_=ps.cursor;ensureCursorVisible();}
        if(changed)repaint();
        else{
            if(activeCapture){repaint(captureStatus_);if(!length())repaint(timeline_);else repaint(overview_);}
            if(activePreview){repaint(auditionStatus_);repaint(cursorDisplay_);repaint(timeline_);}
        }
    }
    void ensureCursorVisible(){
        if(cursor_>=viewStart_&&cursor_<=viewStart_+visibleFrames_)return;
        viewStart_=std::clamp<Frame>(cursor_-visibleFrames_/4,0,std::max<Frame>(0,length()-visibleFrames_));
        requestWave(true);
    }
    Frame length()const{return view_?view_->timeline.length():0;}
    unsigned rate()const{return view_&&view_->rate?view_->rate:48000;}
    Range visibleRange()const{return {viewStart_,std::min(length(),viewStart_+visibleFrames_)};}
    bool recording()const{return capture_.phase==CapturePhase::recording;}
    juce::String projectName()const{
        if(!view_||view_->folder.empty())return "New session";
        return fileFor(view_->folder).getFileName()+(view_->dirty?" · Unsaved":" · Saved");
    }
    juce::String time(Frame f)const{
        const auto ms=static_cast<std::int64_t>(std::llround(double(std::max<Frame>(0,f))*1000/rate()));
        return juce::String::formatted("%02lld:%02lld:%02lld.%03lld",
            static_cast<long long>(ms/3600000),static_cast<long long>((ms/60000)%60),
            static_cast<long long>((ms/1000)%60),static_cast<long long>(ms%1000));
    }
    juce::String captureText()const{
        if(capture_.phase==CapturePhase::error)return "Take retained · storage / capture error";
        if(capture_.phase==CapturePhase::recording)return "REC  "+time(static_cast<Frame>(capture_.seconds*rate()));
        if(capture_.phase==CapturePhase::paused)return "Paused · "+time(static_cast<Frame>(capture_.seconds*rate()));
        if(capture_.phase==CapturePhase::finalizing)return "Saving take…";
        if(capture_.desired==CaptureIntent::record||service_.captureRequested())return "Waiting for MAIN PCM";
        return juce::String::fromUTF8("Ready \xc2\xb7 24 bit");
    }
    juce::String previewText()const{
        switch(previewState_.phase){
        case PreviewTransport::Phase::playing:return "Playing · MAIN";
        case PreviewTransport::Phase::waitingMon:return "Waiting for MAIN output";
        case PreviewTransport::Phase::buffering:return "Buffering…";
        case PreviewTransport::Phase::error:return "Preview source unavailable";
        default:return juce::String::fromUTF8("Stopped \xc2\xb7 MAIN");
        }
    }
    int xAt(Frame f)const{
        const double x=double(f-viewStart_)/std::max<Frame>(1,visibleFrames_);
        return plot_.getX()+static_cast<int>(std::llround(std::clamp(x,-2.0,3.0)*plot_.getWidth()));
    }
    Frame frameAt(int x)const{
        return std::clamp<Frame>(viewStart_+static_cast<Frame>(std::llround(double(x-plot_.getX())*visibleFrames_/std::max(1,plot_.getWidth()))),0,length());
    }
    Frame snapFrame(Frame f)const{
        if(!snap_||!view_)return f;
        Frame best=f;int dist=7;
        for(const auto& c:view_->timeline.clips)for(const auto edge:{c.start,c.end()}){
            const int d=std::abs(xAt(edge)-xAt(f));if(d<dist){dist=d;best=edge;}
        }
        return best;
    }
    void paintTimeline(juce::Graphics& g){
        recess(g,timeline_);g.setColour(color(0xff20292d));g.fillRect(rail_);
        label(g,"01  MAIN MIX",rail_.reduced(7,0).withHeight(23),10);
        label(g,"STEREO L/R",rail_.reduced(7,0).withTrimmedTop(22).withHeight(18),9,0xff9aa9aa);
        if(rail_.getHeight()>=105)label(g,"PLAY "+juce::String(monitorGain_.getValue(),1)+" dB",gainLabel_,9,0xffb8c8c7);
        if(plot_.isEmpty())return;
        juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(timeline_);
        g.setColour(color(0xff151e22));g.fillRect(plot_);
        const int top=plot_.getY()+20,h=std::max(1,(plot_.getBottom()-top)/2);
        for(int lane=0;lane<2;++lane){
            const int y=top+lane*h,mid=y+h/2;
            g.setColour(color(0xff33454a));g.drawHorizontalLine(mid,float(plot_.getX()),float(plot_.getRight()));
            label(g,lane?"R":"L",rail_.withY(y).withHeight(h).withTrimmedLeft(rail_.getWidth()-26),10,0xffb6c1c1,juce::Justification::centredLeft);
            label(g,"+1",rail_.withY(y).withHeight(13).withTrimmedLeft(rail_.getWidth()-26),9);
            label(g,"0",rail_.withY(mid-6).withHeight(13).withTrimmedLeft(rail_.getWidth()-26),9);
            label(g,"-1",rail_.withY(y+h-13).withHeight(13).withTrimmedLeft(rail_.getWidth()-26),9);
        }
        const bool liveEmpty=!length()&&capture_.liveWave&&capture_.rate>0&&
            (capture_.desired!=CaptureIntent::stopped||capture_.phase==CapturePhase::finalizing);
        const double liveSeconds=liveEmpty?double(capture_.liveWave->frames)/capture_.rate:0.;
        const auto rulerFrames=length()?visibleFrames_:static_cast<Frame>(std::max(10.,std::ceil(liveSeconds/10.)*10.)*rate());
        const int divisions=std::clamp(plot_.getWidth()/100,2,8);
        for(int i=0;i<=divisions;++i){
            const int x=plot_.getX()+plot_.getWidth()*i/divisions;
            const auto at=viewStart_+rulerFrames*i/divisions;
            g.setColour(color(0xff2a383e));g.drawVerticalLine(x,float(ruler_.getY()),float(plot_.getBottom()));
            if(i<divisions)label(g,time(at),{x+3,ruler_.getY(),std::max(30,plot_.getWidth()/divisions-4),ruler_.getHeight()},10,0xffa9b7b8);
        }
        if(view_)for(const auto& c:view_->timeline.clips){
            const auto pixels=clipPixels(c,{viewStart_,viewStart_+visibleFrames_},plot_.getWidth());
            if(!pixels)continue;
            const auto rr=RectI(plot_.getX()+pixels->x,plot_.getY(),pixels->width,plot_.getHeight());
            g.setColour(color(0xff1d3439));g.fillRect(rr);
            g.setColour(color(0xff345c60));g.fillRect(rr.withHeight(19));
            g.setColour(color(0xff639592));g.drawRect(rr,1);
            label(g,"Take "+juce::String(static_cast<juce::int64>(c.id)),rr.withHeight(19).reduced(5,0),10,0xffb8d6d2);
        }
        const auto w=view_?view_->wave:nullptr;const auto vr=visibleRange();
        if(w&&w->revision==view_->timeline.revision&&w->range.begin==vr.begin&&w->range.end==vr.end&&!w->bins.empty()){
            const Frame binWidth=1+(w->range.length()-1)/static_cast<Frame>(w->bins.size());
            g.setColour(color(0xff77bcb8));
            for(std::size_t i=0;i<w->bins.size();++i){
                const auto& b=w->bins[i];if(!b.present)continue;
                const int x=xAt(w->range.begin+static_cast<Frame>(i)*binWidth);
                const int xe=xAt(std::min(w->range.end,w->range.begin+static_cast<Frame>(i+1)*binWidth));
                if(x>=plot_.getRight())break;
                for(int lane=0;lane<2;++lane){
                    const float mid=float(top+lane*h+h/2);
                    const float scale=std::max(1.f,float(h)*.47f);
                    const float lo=std::clamp(lane?b.minR:b.minL,-1.f,1.f),hi=std::clamp(lane?b.maxR:b.maxL,-1.f,1.f);
                    g.fillRect(float(x),mid-hi*scale,float(std::max(1,xe-x)),std::max(1.f,(hi-lo)*scale));
                }
            }
        }else if(liveEmpty){
            const auto& live=*capture_.liveWave;
            const double pixelsPerFrame=double(plot_.getWidth())*rate()/(double(rulerFrames)*capture_.rate);
            const int right=std::min(plot_.getRight(),plot_.getX()+static_cast<int>(std::ceil(live.frames*pixelsPerFrame)));
            auto region=plot_.withWidth(std::max(1,right-plot_.getX()));
            g.setColour(color(0xff332a2d));g.fillRect(region);
            g.setColour(color(0xff754749));g.fillRect(region.withHeight(19));
            label(g,"Recording take",region.withHeight(19).reduced(5,0),10,0xffe9b4af);
            g.setColour(color(0xffdf9992));
            for(std::size_t i=0;i<live.bins.size();++i){const auto& b=live.bins[i];if(!b.present)continue;
                const Frame at=static_cast<Frame>(i)*live.framesPerBin;
                const float x=float(plot_.getX()+at*pixelsPerFrame),xe=float(plot_.getX()+std::min(live.frames,at+live.framesPerBin)*pixelsPerFrame);
                for(int lane=0;lane<2;++lane){const float mid=float(top+lane*h+h/2),scale=float(h)*.47f;
                    const float lo=std::clamp(lane?b.minR:b.minL,-1.f,1.f),hi=std::clamp(lane?b.maxR:b.maxL,-1.f,1.f);
                    g.fillRect(x,mid-hi*scale,std::max(1.f,xe-x),std::max(1.f,(hi-lo)*scale));}
            }
        }else if(length())label(g,"Preparing waveform from PCM...",plot_,11,0xffa0b4b5,juce::Justification::centred);
        else label(g,"Record MAIN L/R or import an audio file",plot_,13,0xffa6b9ba,juce::Justification::centred);
        // Zero lines and actual selection remain visible over clip fill.
        g.setColour(color(0xff608080).withAlpha(.55f));
        for(int lane=0;lane<2;++lane)g.drawHorizontalLine(top+lane*h+h/2,float(plot_.getX()),float(plot_.getRight()));
        if(selection_.valid()){
            auto selected=RectI(xAt(selection_.begin),plot_.getY(),std::max(1,xAt(selection_.end)-xAt(selection_.begin)),plot_.getHeight()).getIntersection(plot_);
            g.setColour(color(0x406e693b));g.fillRect(selected);g.setColour(color(0xffc9a45e));g.drawRect(selected,1);
        }
        if(!liveEmpty&&cursor_>=viewStart_&&cursor_<=viewStart_+visibleFrames_){g.setColour(color(0xffe3c17f));g.drawVerticalLine(xAt(cursor_),float(plot_.getY()),float(plot_.getBottom()));}
        g.setColour(color(0xff10191c));g.fillRect(overview_);
        if(capture_.liveWave&&!capture_.liveWave->bins.empty()&&
           (capture_.desired!=CaptureIntent::stopped||capture_.phase==CapturePhase::finalizing)){
            const auto& bins=capture_.liveWave->bins;
            const float mid=float(overview_.getCentreY()),scale=float(overview_.getHeight())*.46f;
            const float dx=float(overview_.getWidth())/float(bins.size());
            g.setColour(color(0xff77bcb8));
            for(std::size_t i=0;i<bins.size();++i){
                const auto& b=bins[i];if(!b.present)continue;
                const float lo=std::clamp(std::min(b.minL,b.minR),-1.f,1.f),hi=std::clamp(std::max(b.maxL,b.maxR),-1.f,1.f);
                g.fillRect(float(overview_.getX())+float(i)*dx,mid-hi*scale,std::max(1.f,dx),std::max(1.f,(hi-lo)*scale));
            }
            return;
        }
        if(length()&&view_){
            const auto ox=[&](Frame f){return overview_.getX()+int(double(f)*overview_.getWidth()/length());};
            if(const auto& full=view_->overview;full&&!full->bins.empty()){
                const Frame step=1+(length()-1)/static_cast<Frame>(full->bins.size());
                const float mid=float(overview_.getCentreY()),scale=float(overview_.getHeight())*.46f;
                g.setColour(color(0xff77bcb8));
                for(std::size_t i=0;i<full->bins.size();++i){
                    const auto& b=full->bins[i];if(!b.present)continue;
                    const Frame at=static_cast<Frame>(i)*step;
                    const float lo=std::clamp(std::min(b.minL,b.minR),-1.f,1.f),hi=std::clamp(std::max(b.maxL,b.maxR),-1.f,1.f);
                    const int x=ox(at),xe=ox(std::min(length(),at+step));
                    g.fillRect(float(x),mid-hi*scale,float(std::max(1,xe-x)),std::max(1.f,(hi-lo)*scale));
                }
            }else label(g,"Preparing overview...",overview_,9,0xff9faeb0);
            g.setColour(color(0xffa0c8c3));g.drawRect(ox(viewStart_),overview_.getY(),std::max(1,ox(std::min(length(),viewStart_+visibleFrames_))-ox(viewStart_)),overview_.getHeight(),1);
        }
    }
    void requestWave(bool force){
        const auto range=visibleRange();if(!range.valid()||plot_.getWidth()<=0)return;
        const auto columns=static_cast<unsigned>(std::clamp(plot_.getWidth(),1,2048));
        if(!force&&requestedRange_.begin==range.begin&&requestedRange_.end==range.end&&requestedColumns_==columns)return;
        requestedRange_=range;requestedColumns_=columns;
        EditorCommand c;c.op=EditorOp::viewport;c.range=range;c.columns=columns;c.id=++serial_;service_.submit(std::move(c));
    }
    void fit(){viewStart_=0;visibleFrames_=std::max<Frame>(1,length());requestWave(true);repaint(timeline_);}
    void zoom(double factor){
        if(!length())return;
        const Frame minimum=std::min<Frame>(length(),std::max<Frame>(1,rate()/100));
        const auto next=std::clamp<Frame>(static_cast<Frame>(std::llround(double(visibleFrames_)*factor)),minimum,length());
        viewStart_=std::clamp<Frame>(cursor_-next/2,0,std::max<Frame>(0,length()-next));visibleFrames_=next;
        requestWave(true);repaint(timeline_);
    }
    void overviewAt(int x){
        if(!length())return;
        const auto at=static_cast<Frame>(double(x-overview_.getX())*length()/std::max(1,overview_.getWidth()));
        viewStart_=std::clamp<Frame>(at-visibleFrames_/2,0,std::max<Frame>(0,length()-visibleFrames_));
        requestWave(true);repaint(timeline_);
    }
    void syncFields(){
        exportAll_->setEnabled(length()>0);exportRange_->setEnabled(selection_.valid());repaint(selectionLength_);
        if(!start_.hasKeyboardFocus(true))start_.setText(time(selection_.valid()?selection_.begin:cursor_),false);
        if(!end_.hasKeyboardFocus(true))end_.setText(time(selection_.valid()?selection_.end:cursor_),false);
    }
    std::optional<Frame> parseTime(const juce::String& s)const{
        juce::StringArray tokens;tokens.addTokens(s,":","");
        if(tokens.size()!=3)return {};
        const auto secs=tokens[0].getDoubleValue()*3600+tokens[1].getDoubleValue()*60+tokens[2].getDoubleValue();
        if(!std::isfinite(secs)||secs<0||secs>double(maxFrame)/rate())return {};
        return std::clamp<Frame>(static_cast<Frame>(std::llround(secs*rate())),0,length());
    }
    void readSelection(){
        const auto a=parseTime(start_.getText()),b=parseTime(end_.getText());
        if(a&&b){selection_={std::min(*a,*b),std::max(*a,*b)};cursor_=selection_.begin;syncFields();repaint(plot_);repaint(cursorDisplay_);}
    }
    Range selectedOrAll()const{return selection_.valid()?selection_:Range{0,length()};}
    void submit(EditorCommand c){c.id=++serial_;service_.submit(std::move(c));}
    void command(EditorOp op,double value=1){
        EditorCommand c;c.op=op;c.range=selection_;c.at=cursor_;c.ripple=ripple_;c.value=value;
        if(op==EditorOp::normalize&&!c.range.valid())c.range={0,length()};
        submit(c);
    }
    void trimSelection(){
        if(!selection_.valid()||!view_)return;
        for(const auto& clip:view_->timeline.clips)if(clip.start<=selection_.begin&&selection_.end<=clip.end()){
            EditorCommand c;c.op=EditorOp::trim;c.clip=clip.id;c.range=selection_;submit(c);break;
        }
    }
    void play(){
        const auto end=length();
        if(!end)return;
        // Read transport now: the last paint tick can still show Playing after EOF.
        if(preview_.status().phase==PreviewTransport::Phase::playing){pausePreview();return;}
        const auto range=recordPlayRange(end,cursor_,selection_,rate());
        EditorCommand c;c.op=EditorOp::play;c.range=range;c.loop=loop_;c.id=++serial_;
        if(service_.submit(std::move(c))){
            cursor_=range.begin;ensureCursorVisible();repaint(plot_);repaint(cursorDisplay_);
        }
    }
    void pausePreview(){cursor_=preview_.status().cursor;service_.stopPreview();repaint(plot_);repaint(cursorDisplay_);}
    void choose(EditorOp op,bool selectionOnly=false){
        if(chooser_)return;
        const bool exportAudio=op==EditorOp::exportAudio;
        const bool openProject=op==EditorOp::open;
        const auto range=selectionOnly?selection_:Range{0,length()};
        if(exportAudio&&!range.valid())return;
        auto start=juce::File::getSpecialLocation(juce::File::userMusicDirectory);
        if(exportAudio)start=start.getChildFile("ArSonMix-Edited.wav");
        chooser_=std::make_unique<juce::FileChooser>(exportAudio?"Export WAV24":openProject?"Open project folder":"Import audio",
            start,exportAudio?"*.wav":openProject?"":"*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg");
        int flags=exportAudio?(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles):
            juce::FileBrowserComponent::openMode|(openProject?juce::FileBrowserComponent::canSelectDirectories:juce::FileBrowserComponent::canSelectFiles);
        chooser_->launchAsync(flags,[safe=juce::Component::SafePointer<Workspace>(this),op,range](const juce::FileChooser& f){
            if(!safe)return;const auto result=f.getResult();
            if(result!=juce::File{}){
                EditorCommand c;c.op=op;c.path=pathFor(result);c.range=range;
                if(op==EditorOp::exportAudio&&result.getFileExtension().isEmpty())c.path+=".wav";
                safe->submit(c);
            }
            juce::MessageManager::callAsync([safe]{if(safe)safe->chooser_.reset();});
        });
    }
    void place(Placement p){if(onPlacement)onPlacement(p);}
    void layoutMenu(){
        juce::PopupMenu m;m.addItem(1,"Full editor");m.addItem(2,"Dock left");m.addItem(3,"Dock right");m.addItem(4,"Float");m.addItem(5,"Hide editor");m.addSeparator();m.addItem(6,"Import Audio");
        m.showMenuAsync(juce::PopupMenu::Options(),[safe=juce::Component::SafePointer<Workspace>(this)](int n){
            if(!safe)return;switch(n){case 1:safe->place(Placement::full);break;case 2:safe->place(Placement::dockLeft);break;case 3:safe->place(Placement::dockRight);break;case 4:safe->place(Placement::floating);break;case 5:safe->place(Placement::hidden);break;case 6:safe->choose(EditorOp::importAudio);break;default:break;}
        });
    }
    void gainMenu(){
        juce::PopupMenu m;for(int i=0;i<6;++i){constexpr int db[]{-12,-6,-3,3,6,12};m.addItem(i+1,juce::String(db[i])+" dB");}
        m.showMenuAsync(juce::PopupMenu::Options(),[safe=juce::Component::SafePointer<Workspace>(this)](int n){
            constexpr int db[]{-12,-6,-3,3,6,12};if(safe&&n>=1&&n<=6)safe->command(EditorOp::gain,std::pow(10.,db[n-1]/20.));
        });
    }
    void editMenu(){
        juce::PopupMenu m;m.addItem(1,"Cut");m.addItem(2,"Copy");m.addItem(3,"Paste");m.addItem(4,"Delete");m.addItem(5,"Join");m.addItem(6,"Split");m.addItem(7,"Normalize");
        m.showMenuAsync(juce::PopupMenu::Options(),[safe=juce::Component::SafePointer<Workspace>(this)](int n){
            constexpr EditorOp ops[]{EditorOp::cut,EditorOp::copy,EditorOp::paste,EditorOp::erase,EditorOp::join,EditorOp::split,EditorOp::normalize};
            if(safe&&n>=1&&n<=7)safe->command(ops[n-1],n==7?.891250938:1.);
        });
    }
    EditorService& service_;RecorderService& recorder_;PreviewTransport& preview_;
    juce::Image grain_;
    std::vector<Control> header_,captureKeys_,audition_,nav_,edits_,footerKeys_,railKeys_;
    RailGainLook railLook_;juce::Slider monitorGain_;Key* mute_{};bool monitorMuted_{};RectI gainLabel_;
    Key *rec_{},*play_{},*snapKey_{},*loopKey_{},*rippleKey_{},*undo_{},*redo_{},*exportAll_{},*exportRange_{};
    juce::TextEditor start_,end_;std::unique_ptr<juce::FileChooser> chooser_;
    juce::TooltipWindow tooltips_{this,450};
    RectI title_,titleText_,transport_,toolbar_,footer_,timeline_,rail_,ruler_,plot_,overview_,
        captureLabel_,captureStatus_,auditionLabel_,auditionStatus_,cursorLabel_,cursorDisplay_,navLabel_,formatStatus_,fieldLabel_,footerText_,selectionLength_;
    RectI meterLabel_,meterBounds_;
    armix::ui::meter::PortraitLedPainter meterPainter_;
    armix::ui::meter::LaneState meterL_,meterR_;
    std::shared_ptr<const EditorView> view_;RecorderSnapshot capture_;PreviewTransport::Status previewState_;
    Range selection_{},dragClipRange_{},requestedRange_{};Frame cursor_{},anchor_{},viewStart_{},visibleFrames_{1};
    Id dragClip_{};unsigned requestedColumns_{};std::uint64_t serial_{};
    Placement desiredPlacement_{Placement::hidden},effectivePlacement_{Placement::hidden};
    Gesture gesture_{Gesture::none};bool snap_{true},ripple_{true},loop_{};
};
class FloatingWindow final:public juce::DocumentWindow{
public:
    explicit FloatingWindow(Workspace& view):juce::DocumentWindow("ArSonMix Record",color(0xff30373b),allButtons,true){
        setLookAndFeel(&caption_);
        setUsingNativeTitleBar(false);
        setTitleBarButtonsRequired(allButtons,false);
        setTitleBarHeight(36);
        setResizable(true,false);setResizeLimits(760,420,8192,8192);
        setContentNonOwned(&view,false);centreWithSize(1456,720);
    }
    ~FloatingWindow()override{setLookAndFeel(nullptr);}
    void closeButtonPressed()override{if(onHide)onHide();}
    std::function<void()> onHide;
private:
    armix::ui::FloatingCaptionLookAndFeel caption_;
};
} // namespace armix::editor::ui
