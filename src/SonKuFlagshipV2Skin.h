// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Presentation only. Geometry follows flagship-v2/layout.json; no DSP state.
namespace armix::ui {
inline bool sonkuFlagshipV2Enabled() {
    static const bool enabled=juce::SystemStats::getEnvironmentVariable("ARSONMIX_SONKU_FLAGSHIP_V2","0")=="1";
    return enabled;
}
struct SonKuFlagshipV2Geometry {
    static constexpr int width=900,height=537;
    static constexpr int shadowPadding(int faceHeight) noexcept {return (faceHeight*24+131)/132;}
    static constexpr int faderY(int row) noexcept {return 212+60*row;}
    static constexpr int rotaryX(int index) noexcept {return 85+135*index;}
};
class SonKuFlagshipV2Skin final {
public:
    SonKuFlagshipV2Skin() : rotary_(sonkuArtwork("rotary_png")),thumb_(sonkuArtwork("slider_png")) {
        constexpr const char* names[2][5]={
            {"transport_idle_png","transport_hover_png","transport_pressed_png","transport_selected_png","transport_disabled_png"},
            {"compact_idle_png","compact_hover_png","compact_pressed_png","compact_selected_png","compact_disabled_png"}};
        for(int row=0;row<2;++row)for(int state=0;state<5;++state)
            keys_[row][state]=sonkuArtwork(names[row][state]);
    }
    bool ready() const noexcept {
        if(!rotary_.isValid()||!thumb_.isValid())return false;
        for(int row=0;row<2;++row)for(const auto& image:keys_[row])
            if(!image.isValid()||image.getWidth()!=(row==0?752:354)||image.getHeight()!=156)return false;
        return true;
    }
    static int keyRow(const juce::Button& button) {
        const auto id=button.getComponentID();
        if(id=="sonku.motion"||id=="sonku.direction")return 0;
        if(id=="sonku.room"||id=="sonku.size")return 1;
        return -1;
    }
    static int faceHeight(const juce::Button& b) {return b.getComponentID()=="sonku.size"?30:keyRow(b)==0?35:31;}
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
        g.setFont(juce::FontOptions(keyRow(b)==0?11.f:10.f,juce::Font::bold));
        auto bounds=juce::Rectangle<int>(10,0,juce::jmax(1,b.getWidth()-15),h);
        g.setColour(sonkuColour(!b.isEnabled()?0x85898b:selected?0xeac58f:0xe6e3dd));
        g.drawFittedText(b.getButtonText(),bounds,juce::Justification::centred,1);
        g.setColour(sonkuColour(selected&&b.isEnabled()?0xeac58f:0x292c2b));
        g.fillEllipse(5.f,h*.5f-1.6f,3.2f,3.2f);
    }
    void drawRotary(juce::Graphics& g,int x,int y,int w,int h,float pos,float start,float end,juce::Slider& s) const {
        const float cx=x+w*.5f,cy=y+h*.5f;
        const float radius=juce::jmin(float(w),float(h))*.47f;
        const auto angle=start+juce::jlimit(0.f,1.f,pos)*(end-start);
        const auto stroke=juce::PathStrokeType(2.f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded);
        juce::Path track;track.addCentredArc(cx,cy,radius,radius,0.f,start,end,true);
        g.setColour(sonkuColour(0x101719));g.strokePath(track,stroke);
        const float origin=s.getName()=="HEAD YAW"?(start+end)*.5f:start;
        if(std::abs(angle-origin)>.001f){
            juce::Path arc;arc.addCentredArc(cx,cy,radius,radius,0.f,juce::jmin(origin,angle),juce::jmax(origin,angle),true);
            g.setColour(sonkuColour(s.isEnabled()?0x93d4d7:0x526467));g.strokePath(arc,stroke);
        }
        const float diameter=juce::jmin(66.f,radius*1.76f);
        g.setOpacity(s.isEnabled()?1.f:.45f);
        g.drawImage(rotary_,{cx-diameter*.5f,cy-diameter*.5f,diameter,diameter},juce::RectanglePlacement::centred);
        const float si=std::sin(angle),co=std::cos(angle);
        g.setColour(sonkuColour(0x382b20));
        g.drawLine(cx+si*diameter*.24f,cy-co*diameter*.24f,cx+si*diameter*.42f,cy-co*diameter*.42f,2.f);
        g.setOpacity(1.f);
    }
    void drawFader(juce::Graphics& g,int x,int y,int w,int h,float pos,juce::Slider& slider) const {
        const float cy=y+h*.5f;
        const auto track=juce::Rectangle<float>(float(x),cy-2.5f,float(w),5.f);
        g.setColour(sonkuColour(0x101719));g.fillRoundedRectangle(track,2.f);
        const float p=juce::jlimit(float(x),float(x+w),pos);
        const float origin=slider.getMinimum()<0&&slider.getMaximum()>0?slider.getPositionOfValue(0):float(x);
        g.setColour(sonkuColour(slider.isEnabled()?0x93d4d7:0x526467));
        g.fillRoundedRectangle(juce::Rectangle<float>(juce::jmin(p,origin),cy-1.f,std::abs(p-origin),2.f),1.f);
        g.setOpacity(slider.isEnabled()?1.f:.45f);
        g.drawImage(thumb_,{p-6.5f,cy-15.f,13.f,30.f},juce::RectanglePlacement::centred);
        g.setOpacity(1.f);
    }
private:
    std::array<std::array<juce::Image,5>,2> keys_;
    juce::Image rotary_,thumb_;
};
} // namespace armix::ui
