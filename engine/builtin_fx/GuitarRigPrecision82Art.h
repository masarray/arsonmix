// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "GuitarRigForge65Art.h"
#include "GuitarRigOpticalMeter.h"
#include <memory>
namespace armix::builtin_fx::forge82 {
using forge65::Rect;
inline constexpr float canvasW=1672.f,canvasH=805.f;
inline Rect nav(unsigned i){return {38.f+293.f*i,109,286,48};}
inline Rect bank(unsigned i){return {1048.f+122.f*i,23,58,48};}
inline Rect chain(unsigned i){constexpr float x[]={269,638,1020,1373};return {x[i]-135,573,270,140};}
inline Rect modulePower(unsigned i){constexpr float x[]={368,737,1119,1472};return {x[i],678,52,23};}
inline Rect chainArt(unsigned i){switch(i){case 0:return {233,577,72,96};case 1:return {602,577,72,96};case 2:return {917,602,206,45};default:return {1283,597,180,77};}}
inline Rect pedal(unsigned i,bool overview){return overview?(i==0?Rect{80,205,221,294.6667f}:Rect{365,205,221,294.6667f}):(i==0?Rect{285,192,249,332}:Rect{743,192,249,332});}
inline Rect ampKnob(unsigned i){return {417.f+275.f*i,414,88,88};}
inline Rect tone(unsigned i){return {184.f+178.f*i,742,172,34};}
inline Rect libraryRow(unsigned i){return {1234,239.f+68.f*i,384,60};}
inline Rect presetRow(unsigned i){return {595,82.f+35.f*i,330,32};}
struct PrecisionArt {
    juce::Image signature,amp,ampWordmark,ampCaption,fit,chassis,header,stage,knob,meter,preset,keyOff,keyOn,rigOff,rigOn,navOff,navOn,menu,row,jack,close,closeHover,closePressed,ledOn,ledOff,power;
    bool ready() const noexcept {
        return signature.isValid()&&amp.isValid()&&ampWordmark.isValid()&&ampCaption.isValid()&&fit.isValid()&&chassis.isValid()&&header.isValid()&&stage.isValid()&&knob.isValid()&&meter.isValid()&&preset.isValid()&&keyOff.isValid()&&keyOn.isValid()&&rigOff.isValid()&&rigOn.isValid()&&navOff.isValid()&&navOn.isValid()&&menu.isValid()&&row.isValid()&&jack.isValid()&&close.isValid()&&closeHover.isValid()&&closePressed.isValid()&&ledOn.isValid()&&ledOff.isValid()&&power.isValid();
    }
    static const PrecisionArt& shared(){
        static const PrecisionArt a=[]{
            PrecisionArt p;
#if defined(ARMIX_GFX_EMBED_PNG_SKINS)
#define FORGE82_LOAD(member,name) p.member=juce::ImageFileFormat::loadFrom(BinaryData::gfxv82##name##_png,static_cast<std::size_t>(BinaryData::gfxv82##name##_pngSize))
            FORGE82_LOAD(signature,headersignature);FORGE82_LOAD(amp,amp);FORGE82_LOAD(ampWordmark,ampwordmark);FORGE82_LOAD(ampCaption,ampcaption);FORGE82_LOAD(fit,fit);FORGE82_LOAD(chassis,chassis);
            FORGE82_LOAD(header,header);FORGE82_LOAD(stage,stage);FORGE82_LOAD(knob,knob);FORGE82_LOAD(meter,meter);
            FORGE82_LOAD(preset,preset);FORGE82_LOAD(keyOff,keyoff);FORGE82_LOAD(keyOn,keyon);FORGE82_LOAD(rigOff,rigoff);FORGE82_LOAD(rigOn,rigon);
            FORGE82_LOAD(navOff,navoff);FORGE82_LOAD(navOn,navon);FORGE82_LOAD(menu,menu);FORGE82_LOAD(row,row);FORGE82_LOAD(jack,jack);
            FORGE82_LOAD(close,close);FORGE82_LOAD(closeHover,closehover);FORGE82_LOAD(closePressed,closepressed);
            FORGE82_LOAD(ledOn,ledon);FORGE82_LOAD(ledOff,ledoff);FORGE82_LOAD(power,power);
#undef FORGE82_LOAD
#endif
            return p;
        }();
        return a;
    }
};
inline void text(juce::Graphics& g,const juce::String& s,Rect b,float size,juce::Colour c,juce::Justification align=juce::Justification::centred){
    if(!g.clipRegionIntersects(b.getSmallestIntegerContainer()))return;
    g.setColour(c);g.setFont(juce::Font(juce::FontOptions(size)));g.drawFittedText(s,b.getSmallestIntegerContainer(),align,1);
}
inline void panel(juce::Graphics& g,Rect b,juce::Colour c=juce::Colour(0xff131819)){
    if(!g.clipRegionIntersects(b.getSmallestIntegerContainer()))return;
    g.setColour(c);g.fillRoundedRectangle(b,9.f);g.setColour(juce::Colour(0xff565b5d));g.drawRoundedRectangle(b,9.f,.8f);
}
inline void cap(juce::Graphics& g,const juce::Image& image,Rect b,float v){
    forge65::image(g,image,b);
    const float t=(-135.f+270.f*juce::jlimit(0.f,1.f,v))*forge65::pi/180.f;
    const float sx=std::sin(t),sy=-std::cos(t),d=juce::jmin(b.getWidth(),b.getHeight());
    // Pointer stays on the brushed cap, not on the amber bezel or outside it.
    const float inner=d*float(AnalogNeedle::knobPointerInner),outer=d*float(AnalogNeedle::knobPointerOuter);
    const juce::Graphics::ScopedSaveState saved(g);
    juce::Path face;face.addEllipse(b.withSizeKeepingCentre(d*.68f,d*.68f));g.reduceClipRegion(face);
    g.setColour(juce::Colour(0xff272622));
    g.drawLine(b.getCentreX()+sx*inner,b.getCentreY()+sy*inner,b.getCentreX()+sx*outer,b.getCentreY()+sy*outer,juce::jmax(1.2f,d*.027f));
    g.setColour(juce::Colour(0xffffe4ba));
    g.drawLine(b.getCentreX()+sx*inner,b.getCentreY()+sy*inner,b.getCentreX()+sx*outer,b.getCentreY()+sy*outer,juce::jmax(.8f,d*.014f));
}
// Exact Lucide 24x24 chevron/power and shared caption geometry. Decode
// these tiny SVGs once on UI use, never on the audio callback or every paint.
inline void hardwareIcon(juce::Graphics& g,Rect b,unsigned index){
    static const auto icons=[]{
        std::array<std::unique_ptr<juce::Drawable>,5> out{};
        const char* svg[]={
            R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="#e2e4e2" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="m6 9 6 6 6-6"/></svg>)SVG",
            R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="#edc58b" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="m6 9 6 6 6-6"/></svg>)SVG",
            R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24"><path fill="#e2e4e2" d="M3,21V3H21V21H3Zm2-2H19V5H5V19Zm0,0V5V19Z"/></svg>)SVG",
            R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24"><path fill="#e2e4e2" d="M6.4,19L5,17.6L10.6,12L5,6.4L6.4,5L12,10.6L17.6,5L19,6.4L13.4,12L19,17.6L17.6,19L12,13.4L6.4,19Z"/></svg>)SVG",
            R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="#edc58b" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M12 2v10"/><path d="M18.36 6.64a9 9 0 1 1-12.73 0"/></svg>)SVG"};
        for(unsigned i=0;i<out.size();++i)if(auto xml=juce::XmlDocument::parse(svg[i]))out[i]=juce::Drawable::createFromSVG(*xml);
        return out;
    }();
    if(index<icons.size()&&icons[index]&&g.clipRegionIntersects(b.getSmallestIntegerContainer()))
        icons[index]->drawWithin(g,b,juce::RectanglePlacement::centred,1.f);
}
inline void analogPeak(juce::Graphics& g,const juce::Image& image,Rect b,const AnalogNeedle& needle){
    forge65::image(g,image,b);
    if(!g.clipRegionIntersects(b.getSmallestIntegerContainer()))return;
    juce::Graphics::ScopedSaveState saved(g);
    g.addTransform(juce::AffineTransform::scale(b.getWidth()/278.f,b.getHeight()/104.f).translated(b.getX(),b.getY()));
    const auto pt=[](float db,float radius){const auto a=(-147.f+(db+60.f)*114.f/60.f)*forge65::pi/180.f;return juce::Point<float>{139.f+radius*std::cos(a),91.f+radius*std::sin(a)};};
    const auto gold=juce::Colour(0xffdfcaa4);
    juce::Path arc;for(int i=0;i<=20;++i){const auto p=pt(-60.f+3.f*i,65);if(i==0)arc.startNewSubPath(p);else arc.lineTo(p);}
    g.setColour(gold.withAlpha(.8f));g.strokePath(arc,juce::PathStrokeType(.8f));
    for(int db=-60;db<=0;db+=3){const bool major=db%12==0;g.setColour(db>=-3?juce::Colour(0xffedaa76):gold);g.drawLine(juce::Line<float>(pt(float(db),65),pt(float(db),major?55.f:61.f)),major?1.1f:.65f);if(major){const auto p=pt(float(db),79);text(g,juce::String(db),{p.x-12,p.y-5,24,11},9,gold);}}
    text(g,"OUT PEAK",{84,60,110,12},10,gold);text(g,"dBFS",{114,74,50,10},8,gold.withAlpha(.8f));
    const auto p=pt(needle.db(),57);
    g.setColour(juce::Colour(0xaa000000));g.drawLine(140,92,p.x+1,p.y+1,2.7f);
    g.setColour(juce::Colour(0xfff3d4a2));g.drawLine(139,91,p.x,p.y,1.25f);
    g.setColour(juce::Colour(0xffa59b84));g.fillEllipse(136,88,6,6);
}
} // namespace armix::builtin_fx::forge82
