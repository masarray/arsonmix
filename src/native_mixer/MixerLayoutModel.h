// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace armix::native_mixer {
// Layout is presentation state, never a second mixer/session authority.
// Constants from approved operator composer + qualification capture 46980523898.
enum class Row : std::size_t { identity, route, effects, wire, pan, keys, fader, footer, count };
enum class ProcessingView { effects, gain, sends };
struct FoldState {
    bool route=true, effects=true, wire=false;
    ProcessingView view=ProcessingView::effects;
    bool operator==(const FoldState&) const = default;
};
struct Layout {
    std::array<float, static_cast<std::size_t>(Row::count)> heights{};
    float height(Row row) const noexcept { return heights[static_cast<std::size_t>(row)]; }
    float top(Row row) const noexcept {
        float y=0;
        for(std::size_t i=0;i<static_cast<std::size_t>(row);++i) y+=heights[i];
        return y;
    }
    float extent() const noexcept {return top(Row::count);}
};
inline constexpr Layout solveLayout(int availableHeight, FoldState s, bool shortViewport=false) noexcept {
    // Same balanced split allocator as scripts/compose_operator_ux.py.
    // Preserve authored minimums; the hosted mixer fits this body beneath unscaled chrome.
    const int identity=25, route=s.route?108:23, send=s.wire?(shortViewport?102:112):27;
    // The shipped WebView keeps a 44px identity footer across window
    // sizes. The older 32px Figma compact-footer study is not the GUI oracle.
    constexpr int footer=44;
    const int pan=37,keys=40,reserve=164;
    const int minExpanded=s.effects?std::max(s.wire?680:610,2*(identity+route+send+reserve)):610;
    const int total=std::max(availableHeight,minExpanded);
    const int upperHalf=(total+1)/2;
    const int lowerHalf=total-upperHalf;
    const int fxBase=std::max(reserve,upperHalf-identity-route-send);
    const int boost=std::min(12,fxBase-reserve);
    const int fx=s.effects?fxBase-boost:23;
    const int fader=s.effects?std::max(130,lowerHalf-pan-keys-footer+boost)
        :std::max(130,total-identity-route-fx-send-pan-keys-footer);
    return {{float(identity),float(route),float(fx),float(send),float(pan),float(keys),float(fader),float(footer)}};
}
// Keep one fit scale for every fold state so revealing WIRE or FX never
// moves a fader by re-zooming the whole bank. Full-height WIRE is the largest.
inline constexpr int hostedStripMinimumHeight() noexcept {
    const auto layout=solveLayout(0,{true,true,true});
    float extent=0;
    for(auto height:layout.heights)extent+=height;
    return static_cast<int>(extent);
}
inline constexpr float hostedMixerFitScale(float preferredScale,int bodyHeight,int fixedRibbonHeight) noexcept {
    const auto available=bodyHeight-fixedRibbonHeight;
    if(available<=0)return preferredScale; // no usable mixer body in an intermediate empty layout
    // Leave two logical pixels for floor(body) + ceil(ribbon) at fractional zoom.
    return std::min(preferredScale,float(available)/float(hostedStripMinimumHeight()+2));
}
inline Layout interpolate(Layout a,Layout b,float progress) noexcept {
    const float t=std::clamp(progress,0.0f,1.0f);
    const float ease=t*t*(3.0f-2.0f*t);
    for(std::size_t i=0;i<a.heights.size();++i) a.heights[i]+=(b.heights[i]-a.heights[i])*ease;
    return a;
}
// Time-driven, retargetable animation. No timer or allocation in this model.
// One owner samples per frame; reversal starts at the currently visible geometry.
class FoldMotion {
public:
    explicit FoldMotion(Layout initial) noexcept : from(initial),to(initial) {}
    Layout at(double now) const noexcept {
        return interpolate(from,to,float(std::clamp((now-start)/duration,0.0,1.0)));
    }
    bool active(double now) const noexcept {return moving && now<start+duration;}
    void retarget(Layout target,double now,bool animate=true) noexcept {
        const auto current=at(now);
        from=animate?current:target;to=target;start=now;
        moving=animate&&from.heights!=to.heights;
    }
    static constexpr double duration=180.0; // provisional native transition; visual qualification pending
private:
    Layout from,to;
    double start=0;
    bool moving=false;
};
// Horizontal layout of the level/fader instrument group. At normal bank
// widths the meter, fader and ruler move together. On very narrow panels the
// optical cells keep their size while the well/rulers reclaim free margins.
struct LevelFaderColumns {
    int meterX,meterWidth,wellWidth,faderX,faderWidth,labelX,labelWidth;
};
inline constexpr LevelFaderColumns levelFaderColumns(int width) noexcept {
    const int w=std::max(width,100);
    const int shift=std::clamp(w-142,0,5);
    const int faderWidth=std::clamp(w-73,27,32);
    const int rightGutter=std::clamp(w-105,13,32)+5-shift;
    const int faderX=w-rightGutter-faderWidth;
    const int meterX=4+shift;
    const int meterWidth=std::min(70,faderX-meterX-3);
    const int wellWidth=std::min(38,meterWidth-21);
    const int labelX=w-rightGutter+(rightGutter>=24?10:4);
    const LevelFaderColumns compact{meterX,meterWidth,wellWidth,faderX,faderWidth,labelX,w-labelX-1};
    // Windows WebView at 1453x1032 (eight channels + MAIN): the
    // meter begins 3px and the fader well 80px from the strip edge.
    // Interpolate to the existing small/large references, rather than
    // proportional scaling of the LED apertures or the 27px cap.
    if(w<=149)return compact;
    const LevelFaderColumns field{3,68,38,80,32,121,22};
    const int centre=std::max(0,(w-171)/2);
    const LevelFaderColumns full{7+centre,70,38,90+centre,32,127+centre,26};
    const auto mix=[](LevelFaderColumns a,LevelFaderColumns b,int p,int n){
        const auto blend=[p,n](int from,int to){return (from*(n-p)+to*p+n/2)/n;};
        return LevelFaderColumns{blend(a.meterX,b.meterX),blend(a.meterWidth,b.meterWidth),
            blend(a.wellWidth,b.wellWidth),blend(a.faderX,b.faderX),
            blend(a.faderWidth,b.faderWidth),blend(a.labelX,b.labelX),blend(a.labelWidth,b.labelWidth)};
    };
    if(w<156)return mix({9,70,38,85,32,127,21},field,w-149,7);
    if(w<=157)return field;
    return w>=171?full:mix(field,full,w-157,14);
}
// The numeral band starts after the longest tick, not at the panel edge.
struct ScaleLegend { int tickX,labelX,labelRight,majorTick,accentTick; };
inline constexpr ScaleLegend meterScaleLegend(LevelFaderColumns c) noexcept {
    const int tick=c.meterX+c.wellWidth+2, label=tick+7, nominalRight=c.meterX+c.meterWidth;
    const int inset=std::clamp(nominalRight-label-14,2,9);
    return {tick,label,nominalRight-inset,4,5};
}
inline constexpr ScaleLegend faderScaleLegend(LevelFaderColumns c,int width) noexcept {
    const bool narrow=width-c.faderX-c.faderWidth<24;
    const int major=narrow?3:4, accent=narrow?4:6;
    const int tick=c.faderX+c.faderWidth+(narrow?1:2), label=tick+accent+(narrow?1:2);
    const int inset=std::clamp(width-label-14,2,8);
    return {tick,label,std::min(width-inset,c.labelX+c.labelWidth),major,accent};
}
// Approved mixer taper (NOT audio gain computation).
inline constexpr std::array<float,9> faderDb{-60,-48,-36,-24,-12,-6,0,6,10};
inline constexpr std::array<float,9> faderPct{0,15,27,39,54,65,77,92,100};
inline float faderPercent(float db,bool send=false) noexcept {
    if(!std::isfinite(db)) db=-60;
    db=std::clamp(db,-60.0f,send?6.0f:10.0f);
    if(send)return (db+60)*100/66;
    for(std::size_t i=1;i<faderDb.size();++i)
        if(db<=faderDb[i])return faderPct[i-1]+(db-faderDb[i-1])*(faderPct[i]-faderPct[i-1])/(faderDb[i]-faderDb[i-1]);
    return 100;
}
inline float faderFromPercent(float p,bool send=false) noexcept {
    if(!std::isfinite(p)) p=0;
    p=std::clamp(p,0.0f,100.0f);
    if(send)return -60+66*p/100;
    for(std::size_t i=1;i<faderPct.size();++i)
        if(p<=faderPct[i])return faderDb[i-1]+(p-faderPct[i-1])*(faderDb[i]-faderDb[i-1])/(faderPct[i]-faderPct[i-1]);
    return 10;
}
inline float dragFader(float y,float travel,bool send,bool bypass,bool& latched) noexcept {
    if(!(travel>0)||!std::isfinite(y)){latched=false;return -60;}
    const float unity=travel*(1-faderPercent(0,send)/100);
    if(!bypass&&std::abs(y-unity)<=(latched?12.0f:7.0f)){latched=true;return 0;}
    latched=false;
    return std::round(faderFromPercent(100*(1-y/travel),send)*10)/10;
}
// Assembled WebView pointer detent. Values use normalized PAN, not pixels.
inline float dragPan(float value,bool bypass,bool final,bool& latched) noexcept {
    if(!std::isfinite(value))value=0.f;
    value=std::clamp(value,-1.f,1.f);
    const float radius=(final||latched)?.12f:.07f;
    latched=!bypass&&std::abs(value)<=radius;
    return latched?0.f:value;
}
inline int meterSteps(float db,int rows) noexcept {
    if(!std::isfinite(db)||rows<=0)return 0;
    return int(std::round(std::clamp((db+60)/60,0.0f,1.0f)*float(rows)));
}
}
