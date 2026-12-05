// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Presentation only. Geometry follows flagship-v2/layout.json; no DSP state.
namespace armix::ui {
inline bool sonkuFlagshipV2Enabled() {
    static const bool enabled=juce::SystemStats::getEnvironmentVariable("ARSONMIX_SONKU_FLAGSHIP_V2","1")=="1";
    return enabled;
}
struct SonKuFlagshipV2Geometry {
    static constexpr int width=900,height=537;
    static constexpr int shadowPadding(int faceHeight) noexcept {return (faceHeight*24+131)/132;}
    // DISTANCE master 24:118 / 28:3: row width 280, rail [2,33,276,9],
    // active [3,36.5,274,2], PAN [center-9,23,18,40] (V2.3 optical centering).
    static constexpr int faderRowX=590,faderRowWidth=280;
    static constexpr int thumbWidth=18,thumbHeight=40,thumbRadius=thumbWidth/2;
    static constexpr int thumbTop=23,railLeft=2,railTop=33,railWidth=276,railHeight=9;
    static constexpr int activeLeft=3,activeWidth=274,activeHeight=2;
    static constexpr float activeTop=36.5f;
    static constexpr int transportFaceHeight=40,roomFaceHeight=35;
    static constexpr int headerIconButtonSize=26;
    static constexpr float panelCornerRadius=7.f;
    static constexpr int faderY(int row) noexcept {return 212+60*row;}
    static juce::Rectangle<int> faderBounds(int rowY) noexcept {
        // JUCE's horizontal layout insets by thumbRadius on both sides.
        // Pad the component instead of shortening the design travel.
        return {faderRowX+activeLeft-thumbRadius,rowY+thumbTop,activeWidth+thumbWidth,thumbHeight};
    }
    static constexpr int rotaryX(int index) noexcept {return 85+135*index;}
};
class SonKuFlagshipV2Skin final {
public:
    SonKuFlagshipV2Skin() : thumb_(sonkuArtwork("sonku_v12_pan_slider_png")) {
        // Exact Figma 28:3 PAN source, shared with V12; original V2 slider.png is design-only.
        const auto source=sonkuArtwork("rotary_png");
        if(source.isValid()){
            // Prefilter once at 2x logical resolution; never rotate/resample the large source per gesture.
            rotary_=source.rescaled(132,132,juce::Graphics::highResamplingQuality);
        }
        inter_=headerTypeface();semiBold_=semiBoldTypeface();italic_=italicTypeface();
        wells_[0]=makeWell(82,24);wells_[1]=makeWell(70,20);wells_[2]=makeWell(104,24);
        constexpr const char* names[2][5]={
            {"transport_idle_png","transport_hover_png","transport_pressed_png","transport_selected_png","transport_disabled_png"},
            {"compact_idle_png","compact_hover_png","compact_pressed_png","compact_selected_png","compact_disabled_png"}};
        for(int row=0;row<2;++row)for(int state=0;state<5;++state)
            keys_[row][state]=sonkuArtwork(names[row][state]);
    }
    bool ready() const noexcept {
        if(!rotary_.isValid()||!thumb_.isValid()||thumb_.getWidth()!=18||thumb_.getHeight()!=40)return false;
        if(!inter_||!semiBold_||!italic_||!inter_->getName().startsWithIgnoreCase("Inter")||
            !semiBold_->getName().startsWithIgnoreCase("Inter")||!italic_->getName().startsWithIgnoreCase("Inter"))return false;
        for(const auto& well:wells_)if(!well.isValid())return false;
        for(int row=0;row<2;++row)for(const auto& image:keys_[row])
            if(!image.isValid()||image.getWidth()!=(row==0?752:354)||image.getHeight()!=156)return false;
        return true;
    }
    static int keyRow(const juce::Button& button) {
        const auto id=button.getComponentID();
        if(id=="sonku.motion"||id=="sonku.direction")return 0;
        if(id=="sonku.room")return 1;
        return -1;
    }
    static int faceHeight(const juce::Button& b) {return keyRow(b)==0?SonKuFlagshipV2Geometry::transportFaceHeight:SonKuFlagshipV2Geometry::roomFaceHeight;}
    void drawKey(juce::Graphics& g,juce::Button& b,bool hover,bool down) const {
        const int row=keyRow(b);
        const int state=!b.isEnabled()?4:down?2:b.getToggleState()?3:hover?1:0;
        const auto& image=keys_[row][state];
        if(!image.isValid())return;
        const int h=faceHeight(b),w=b.getWidth(),sw=image.getWidth();
        const int total=h+SonKuFlagshipV2Geometry::shadowPadding(h);
        // Preserve photographic endcaps; stretch only the central metal band.
        // All five assets share the same face origin and transparent shadow pad.
        constexpr int sourceEnd=64;
        const int end=juce::jmin(w/3,juce::roundToInt(sourceEnd*h/132.f));
        if(end>0&&w>2*end){
            g.drawImage(image,0,0,end,total,0,0,sourceEnd,156);
            g.drawImage(image,end,0,w-2*end,total,sourceEnd,0,sw-2*sourceEnd,156);
            g.drawImage(image,w-end,0,end,total,sw-sourceEnd,0,sourceEnd,156);
        }
        if(b.hasKeyboardFocus(false)){
            g.setColour(sonkuColour(0xeac58f));g.drawRoundedRectangle(2.f,2.f,float(w)-4.f,float(h)-4.f,3.f,1.f);
        }
    }
    void drawKeyText(juce::Graphics& g,juce::TextButton& b) const {
        const int h=faceHeight(b);
        const bool selected=b.getToggleState();
        const auto caption=b.getButtonText();
        const auto font=semiBoldFont(keyRow(b)==0?11.f:9.f);
        g.setFont(font);
        // Center the LED and caption as ONE group, never pin the LED to the left edge.
        const int textW=juce::jlimit(1,juce::jmax(1,b.getWidth()-20),juce::roundToInt(juce::GlyphArrangement::getStringWidth(font,caption))+2);
        const int groupW=textW+10;
        const float left=(b.getWidth()-groupW)*.5f,cy=h*.5f;
        auto bounds=juce::Rectangle<int>(juce::roundToInt(left)+10,0,textW,h);
        const bool lit=selected&&b.isEnabled();
        g.setColour(sonkuColour(!b.isEnabled()?0x85898b:selected?0xf4d6a0:0xe6e3dd));
        g.drawFittedText(caption,bounds,juce::Justification::centred,1);
        g.setColour(sonkuColour(0x141918));g.fillEllipse(left,cy-2.5f,5.f,5.f);
        if(lit){g.setColour(sonkuColour(0xffbd60).withAlpha(.22f));g.fillEllipse(left-.8f,cy-3.3f,6.6f,6.6f);}
        g.setColour(sonkuColour(lit?0xffdaa0:0x414541));g.fillEllipse(left+.9f,cy-1.6f,3.2f,3.2f);
    }
    static juce::Font headerFont(float height) {
        const auto f=headerTypeface();
        return f?juce::Font(juce::FontOptions(f).withHeight(height)):juce::Font(juce::FontOptions(height));
    }
    static juce::Font semiBoldFont(float height) {
        return juce::Font(juce::FontOptions(semiBoldTypeface()).withHeight(height));
    }
    static juce::Font italicFont(float height) {
        return juce::Font(juce::FontOptions(italicTypeface()).withHeight(height));
    }
    static bool headerButton(const juce::Button& b) {
        const auto id=b.getComponentID();return id=="sonku.size"||id=="sonku.power"||id=="sonku.close";
    }
    static void drawHeaderSurface(juce::Graphics& g,juce::Rectangle<float> r,bool enabled,bool selected,bool hover,bool down,bool focus,bool danger=false) {
        r=r.reduced(1.5f);
        const bool lit=enabled&&(selected||hover||down||focus);
        const auto accent=sonkuColour(danger?0xf28f8c:0x76ddea);
        if(lit){g.setColour(accent.withAlpha(.13f));g.drawRoundedRectangle(r.expanded(.6f),5.5f,2.f);}
        const auto top=sonkuColour(!enabled?0x252c30:down?0x14252d:lit?(danger?0x482f35:0x23434b):0x293640);
        const auto bottom=sonkuColour(!enabled?0x1d2428:down?0x102028:lit?(danger?0x30232a:0x162f38):0x19232b);
        g.setGradientFill(juce::ColourGradient(top,0,r.getY(),bottom,0,r.getBottom(),false));g.fillRoundedRectangle(r,5.f);
        g.setColour(lit?accent:sonkuColour(enabled?0x50616b:0x39454a));g.drawRoundedRectangle(r,5.f,1.f);
        if(focus){g.setColour(accent.withAlpha(.75f));g.drawRoundedRectangle(r.reduced(2.f),3.f,.7f);}
    }
    // Semantic palette follows the canonical WebView mixer-contextual-buttons.css.
    // Power state is projected only from accepted host readback (never from mouse state).
    enum class PowerVisualState {off,on,rackOff,unknown};
    struct HeaderInk {juce::Colour top,bottom,border,ink;};
    static HeaderInk iconPalette(bool close,PowerVisualState state,bool enabled,bool hover,bool down) {
        const auto palette=[](unsigned top,unsigned bottom,unsigned border,unsigned ink){
            return HeaderInk{sonkuColour(top),sonkuColour(bottom),sonkuColour(border),sonkuColour(ink)};
        };
        if(close){
            if(enabled&&down)return palette(0xef3e50,0xc52d40,0xee8b93,0xffffff);
            if(enabled&&hover)return palette(0x633840,0x48292f,0xb27078,0xffffff);
            if(!enabled)return palette(0x3a4751,0x2b3941,0x4b5d66,0x8498a4);
            return palette(0x3e5866,0x293e4b,0x607d8c,0xe0edf2);
        }
        auto p=state==PowerVisualState::on?palette(0x335c51,0x204539,0x428969,0x76f0b9):
            state==PowerVisualState::off?palette(0x533b42,0x3a3039,0x83525a,0xe99b9f):
            state==PowerVisualState::rackOff?palette(0x544737,0x41382d,0x846948,0xf0c483):
            palette(0x3a4751,0x2b3941,0x4b5d66,0x8498a4);
        if(enabled&&(down||hover)){
            // Distinct momentary feedback within the currently accepted state hue.
            // Do not preview the opposite ON/OFF state before acknowledgement.
            p.top=down?p.top.darker(.20f):p.top.brighter(.17f);
            p.bottom=down?p.bottom.darker(.23f):p.bottom.brighter(.17f);
            p.border=p.border.brighter(down?.35f:.20f);
            p.ink=p.ink.interpolatedWith(juce::Colours::white,down?.34f:.18f);
        }
        return p;
    }
    static void drawHeaderButton(juce::Graphics& g,juce::Button& b,bool hover,bool down) {
        const auto id=b.getComponentID();const bool power=id=="sonku.power",close=id=="sonku.close";
        const bool selected=b.getToggleState(),enabled=b.isEnabled();
        const auto r=b.getLocalBounds().toFloat();
        if(!power&&!close){drawHeaderSurface(g,r,enabled,selected,hover,down,b.hasKeyboardFocus(false));return;}
        const auto state=static_cast<PowerVisualState>(static_cast<int>(b.getProperties().getWithDefault("sonkuPowerVisualState",3)));
        const auto p=iconPalette(close,state,enabled,hover,down);
        const auto face=r.reduced(.8f);
        g.setGradientFill(juce::ColourGradient(p.top,0.f,face.getY(),p.bottom,0.f,face.getBottom(),false));
        g.fillRoundedRectangle(face,4.f);
        g.setColour(p.border);g.drawRoundedRectangle(face,4.f,1.f);
        if(enabled&&down){g.setColour(juce::Colours::black.withAlpha(.20f));g.drawRoundedRectangle(face.reduced(1.1f),3.f,1.f);}
        if(b.hasKeyboardFocus(false)){g.setColour(sonkuColour(0x9cdbe7));g.drawRoundedRectangle(face.reduced(2.f),2.f,.9f);}
        const auto cx=r.getCentreX(),cy=r.getCentreY();
        g.setColour(p.ink);
        // Owner's optical viewports: power 20px, close 18px, identical 1.7px rounded strokes.
        juce::Path icon;
        if(power){
            icon.addCentredArc(cx,cy+.625f,6.875f,6.875f,0.f,.63f,juce::MathConstants<float>::twoPi-.63f,true);
            icon.startNewSubPath(cx,cy-9.375f);icon.lineTo(cx,cy-1.25f);
        }else{
            icon.startNewSubPath(cx-6.1875f,cy-6.1875f);icon.lineTo(cx+6.1875f,cy+6.1875f);
            icon.startNewSubPath(cx+6.1875f,cy-6.1875f);icon.lineTo(cx-6.1875f,cy+6.1875f);
        }
        g.strokePath(icon,juce::PathStrokeType(1.7f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    static void drawHeaderButtonText(juce::Graphics& g,juce::TextButton& b) {
        if(b.getComponentID()!="sonku.size")return;
        g.setFont(headerFont(9.f));
        g.setColour(sonkuColour(!b.isEnabled()?0x71828a:b.getToggleState()?0xb9f6ff:0xc5d2d9));
        g.drawFittedText(b.getButtonText(),b.getLocalBounds().reduced(2),juce::Justification::centred,1);
    }
    static void drawHeaderCombo(juce::Graphics& g,int w,int h,bool pressed,juce::ComboBox& b) {
        const bool open=b.isPopupActive(),hover=b.isMouseOver(true);
        drawHeaderSurface(g,{0.f,0.f,float(w),float(h)},b.isEnabled(),open,hover,pressed,b.hasKeyboardFocus(true));
        const float cx=float(w)-13.f,cy=float(h)*.5f;
        juce::Path arrow;arrow.startNewSubPath(cx-4,cy+(open?2.f:-2.f));arrow.lineTo(cx,cy+(open?-2.f:2.f));arrow.lineTo(cx+4,cy+(open?2.f:-2.f));
        g.setColour(sonkuColour(b.isEnabled()?0x9cdee8:0x687778));g.strokePath(arrow,juce::PathStrokeType(1.4f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    void drawRotary(juce::Graphics& g,int x,int y,int w,int h,float pos,float start,float end,juce::Slider& s) const {
        const float cx=x+w*.5f,cy=y+h*.5f;
        const float radius=juce::jmin(float(w),float(h))*.435f;
        const auto angle=start+juce::jlimit(0.f,1.f,pos)*(end-start);
        const auto stroke=[](float thickness){return juce::PathStrokeType(thickness,juce::PathStrokeType::curved,juce::PathStrokeType::rounded);};
        juce::Path track;track.addCentredArc(cx,cy,radius,radius,0.f,start,end,true);
        // Recessed channel and rim: soft outer edge, dark core, then luminous active sector.
        g.setColour(sonkuColour(0x535a59));g.strokePath(track,stroke(6.f));
        g.setColour(sonkuColour(0x090f11));g.strokePath(track,stroke(4.8f));
        const float origin=s.getName()=="HEAD YAW"?(start+end)*.5f:start;
        if(std::abs(angle-origin)>.001f){
            juce::Path arc;arc.addCentredArc(cx,cy,radius,radius,0.f,juce::jmin(origin,angle),juce::jmax(origin,angle),true);
            if(s.isEnabled()){
                // Bounded layered strokes, no realtime blur, shadow allocation or animation timer.
                g.setColour(sonkuColour(0x63d5ee).withAlpha(.18f));g.strokePath(arc,stroke(7.f));
                g.setColour(sonkuColour(0x54bfda).withAlpha(.46f));g.strokePath(arc,stroke(5.f));
                g.setColour(sonkuColour(0x9fe9f1));g.strokePath(arc,stroke(3.2f));
                g.setColour(sonkuColour(0xe0fbff).withAlpha(.72f));g.strokePath(arc,stroke(1.1f));
            }else{g.setColour(sonkuColour(0x4b6569));g.strokePath(arc,stroke(3.2f));}
        }
        const float diameter=juce::jmin(66.f,radius*1.80f);
        // Keep cap inside the arc with explicit gap. Source alpha remains intact.
        const juce::Graphics::ScopedSaveState restore(g);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.setOpacity(s.isEnabled()?1.f:.45f);
        g.drawImage(rotary_,{cx-diameter*.5f,cy-diameter*.5f,diameter,diameter},juce::RectanglePlacement::stretchToFit);
        const float px=cx+std::sin(angle)*diameter*.335f,py=cy-std::cos(angle)*diameter*.335f;
        g.setColour(sonkuColour(0xe4d2ae).withAlpha(.85f));g.fillEllipse(px-2.3f,py-2.3f,4.6f,4.6f);
        g.setColour(sonkuColour(0x2c2520));g.fillEllipse(px-1.7f,py-1.7f,3.4f,3.4f);
    }
    void drawFader(juce::Graphics& g,int x,int y,int w,int h,float pos,juce::Slider& slider) const {
        using G=SonKuFlagshipV2Geometry;
        // The photographic PAN includes bottom shadow: its optical contact
        // line sits ABOVE the image midpoint. Match owner DISTANCE, not bbox centre.
        const float railY=y+float(G::railTop-G::thumbTop);
        const float activeY=y+float(G::activeTop-G::thumbTop);
        const auto track=juce::Rectangle<float>(float(x-1),railY,float(w+2),float(G::railHeight));
        // Machined slot: shadowed upper wall, black cavity, lit lower metal lip.
        // The luminous guide stays INSIDE the opening, never replacing it.
        juce::ColourGradient bevel(sonkuColour(0x151a1b),0.f,track.getY(),
            sonkuColour(0xa2aaa7),0.f,track.getBottom(),false);
        bevel.addColour(.5,sonkuColour(0x363f40));
        g.setGradientFill(bevel);g.fillRoundedRectangle(track,3.f);
        const auto cavity=track.reduced(1.f);
        juce::ColourGradient hole(sonkuColour(0x030506),0.f,cavity.getY(),
            sonkuColour(0x151a1b),0.f,cavity.getBottom(),false);
        hole.addColour(.55,sonkuColour(0x090c0e));
        g.setGradientFill(hole);g.fillRoundedRectangle(cavity,2.f);
        // Owner's updated mockup: keep the inactive slot genuinely black.
        // Only the value-bearing segment emits light; preserve bipolar zero semantics.
        const float p=juce::jlimit(float(x),float(x+w),pos);
        // Preserve native bipolar zero reference rather than changing DSP semantics
        // to the static mockup's left-to-value sample.
        const float origin=slider.getMinimum()<0&&slider.getMaximum()>0?slider.getPositionOfValue(0):float(x);
        g.setColour(sonkuColour(0xa5e8f4).withAlpha(slider.isEnabled()?1.f:.25f));
        g.fillRoundedRectangle(juce::Rectangle<float>(juce::jmin(p,origin),activeY,std::abs(p-origin),float(G::activeHeight)),1.f);
        const juce::Graphics::ScopedSaveState restore(g);
        g.setOpacity(slider.isEnabled()?1.f:.45f);
        g.drawImage(thumb_,{p-G::thumbRadius,y+float(h-G::thumbHeight)*.5f,float(G::thumbWidth),float(G::thumbHeight)},juce::RectanglePlacement::stretchToFit);
    }
    void drawDisplay(juce::Graphics& g,juce::Label& label) const {
        const int w=label.getWidth(),h=label.getHeight();
        const auto& well=w>=100?wells_[2]:w>=80?wells_[0]:wells_[1];
        g.drawImage(well,label.getLocalBounds().toFloat(),juce::RectanglePlacement::stretchToFit);
        const bool active=label.isEnabled()&&label.getText()!="--";
        // Figma Inter Semi Bold, single crisp glyph pass; no simulated LCD halo.
        g.setFont(label.getFont());
        const auto text=label.getText();
        const auto bounds=label.getLocalBounds().reduced(4,2);
        g.setColour(sonkuColour(active?0xffe0a0:0x78817d));
        g.drawFittedText(text,bounds,juce::Justification::centred,1);
    }
private:
    static juce::Typeface::Ptr headerTypeface(){
        static const auto typeface=[]{
            return juce::Typeface::createSystemTypefaceFor(ARMixReverbInter::InterRegular_ttf,
                static_cast<std::size_t>(ARMixReverbInter::InterRegular_ttfSize));
        }();
        return typeface;
    }
    static juce::Typeface::Ptr embeddedTypeface(const char* name){
        int bytes=0;const auto* data=BinaryData::getNamedResource(name,bytes);
        return data&&bytes>0?juce::Typeface::createSystemTypefaceFor(data,static_cast<size_t>(bytes)):juce::Typeface::Ptr{};
    }
    static juce::Typeface::Ptr semiBoldTypeface(){
        static const auto typeface=embeddedTypeface("InterSemiBold_otf");
        return typeface;
    }
    static juce::Typeface::Ptr italicTypeface(){
        static const auto typeface=embeddedTypeface("InterItalic_otf");
        return typeface;
    }
    static juce::Image makeWell(int w,int h){
        juce::Image image(juce::Image::ARGB,w*2,h*2,true);
        juce::Graphics g(image);g.addTransform(juce::AffineTransform::scale(2.f));
        const juce::Rectangle<float> outer(.5f,.5f,float(w)-1.f,float(h)-1.f);
        g.setGradientFill(juce::ColourGradient(sonkuColour(0x101413),0,0,sonkuColour(0x78807b),0,float(h),false));
        g.fillRoundedRectangle(outer,4.f);
        const auto inner=outer.reduced(1.6f);
        g.setGradientFill(juce::ColourGradient(sonkuColour(0x030807),0,inner.getY(),sonkuColour(0x131d1a),0,inner.getBottom(),false));
        g.fillRoundedRectangle(inner,2.8f);
        g.setColour(sonkuColour(0x060a09));g.drawRoundedRectangle(inner,2.8f,.7f);
        g.setColour(sonkuColour(0x7d8780).withAlpha(.25f));g.drawHorizontalLine(h-2,4.f,float(w)-4.f);
        return image;
    }
    std::array<std::array<juce::Image,5>,2> keys_;
    std::array<juce::Image,3> wells_;
    juce::Image rotary_,thumb_;
    juce::Typeface::Ptr inter_,semiBold_,italic_;
};
} // namespace armix::ui
