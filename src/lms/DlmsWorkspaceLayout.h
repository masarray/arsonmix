// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

// Message-thread presentation helpers only. No PCM, device ownership or
// accepted session state. The host owns parameter intents and ACK/readback.
namespace armix::lms::ui {
struct Rect {
    int x{}, y{}, w{}, h{};
    constexpr bool operator==(const Rect&) const = default;
};
struct Geometry {
    Rect graph{}, inspector{}, main{}, bank{}, splitter{};
    int contentWidth{}, firstOutput{}, visibleOutputs{}, stripWidth{}, stripPitch{};
    bool inspectorOverlay{}, focused{}, compact{}, fits{};
};
inline constexpr int stripWidth=105, stripPitch=108, minWidth=1024, minHeight=704;
inline constexpr int graphTop=175, footer=26, bankHeader=36, minBank=316;
inline constexpr int maxOutputs=32;
// Preserve V7.1 artwork proportions at full width; distribute whole readable strips
// across the actual mixer pane, not the outer desktop or browser width.
constexpr void fitBank(Geometry& g,int w,int count,int first) noexcept {
    count=std::clamp(count,0,maxOutputs);
    const int capacity=std::clamp((w-16+3)/stripPitch,1,count+1);
    g.stripWidth=std::clamp((w-16-3*(capacity-1))/capacity,105,208);
    g.stripPitch=g.stripWidth+3;g.main.w=g.stripWidth;
    g.bank.x=g.main.x+g.stripPitch;g.bank.w=w-8-g.bank.x;
    const int full=std::max(1,(g.bank.w+3)/g.stripPitch);
    g.visibleOutputs=std::min(count,full);g.firstOutput=std::clamp(first,0,std::max(0,count-full));
    g.bank.w=g.visibleOutputs?g.visibleOutputs*g.stripPitch-3:0;
    g.contentWidth=count?count*g.stripPitch-3:0;
}
// V7.1 strip anatomy, derived from docked Figma OUT 01 (610:16560).
// Short banks compact only the fixed control region; LED cells retain V51 pitch.
struct StripAnatomy {int identity,sourceY,sourceH,rackY,rackPitch,rackH,keysY,keysH,lcdY,lcdH,meterY,portH;};
constexpr StripAnatomy stripAnatomy(int h) noexcept {
    return h>=350?StripAnatomy{25,29,24,56,18,17,130,19,153,17,172,49}
                 :StripAnatomy{22,25,20,48,16,15,114,18,135,18,155,49};
}
constexpr int meterRows(int bankHeight) noexcept {
    const auto a=stripAnatomy(bankHeight);
    return std::clamp((bankHeight-a.meterY-a.portH-4)/14,5,24);
}
// Original ARI 36x77 RGBA thumb, uniformly scaled only if the compact
// lane cannot fit its natural size. The detent at source row 38 is the
// gain anchor; render and relative drag use the same travel.
struct AriFaderGeometry {int width,height,top,bottom,travel;};
constexpr AriFaderGeometry ariFaderGeometry(int laneWidth,int laneHeight) noexcept {
    const int maxW=std::clamp(laneWidth-58,18,36);
    const int maxH=std::max(1,std::min(77,laneHeight-26));
    const int w=std::max(1,std::min(maxW,maxH*36/77));
    const int h=(w*77+18)/36;
    const int top=(h*38+38)/77+3,bottom=h-(h*38+38)/77+3;
    return {w,h,top,bottom,std::max(1,laneHeight-top-bottom)};
}
// Preserve unity gain and the lower endpoint before optional scale labels.
constexpr bool ariFaderTick(int travel,int db) noexcept {
    if(db==0||db==-60)return true;
    if(db==6)return travel>=132;
    if(travel>=66)return db==-12||db==-24||db==-36||db==-48;
    return travel>=36&&db==-24;
}
// Ten controls including the dedicated return-to-Mixer key; no shared ribbon.
constexpr Rect dlmsChainKey(int width,int n) noexcept {
    const int count=width<600?5:10;
    const int start=12,gap=4;
    const int w=std::max(1,std::min(126,(width-2*start-(count-1)*gap)/count));
    return {start+(n%count)*(w+gap),6+(n/count)*30,w,26};
}
// splitOffset is a transient pixel adjustment from the reference Tune split.
// All densities retain the channel FX rack.
constexpr Geometry layout(int w,int h,int count,int first,bool focus=false,int splitOffset=0) noexcept {
    Geometry g;
    if(w<minWidth||h<minHeight)return g;
    g.fits=true;g.focused=focus;g.inspectorOverlay=w<1400;
    g.compact=w<1700||h<960;
    const int iw=g.inspectorOverlay?0:(w>=1700?365:300);
    const int graphW=w-36-(iw?iw+9:0);
    // 768p screens have less than 768 logical pixels after the taskbar.
    // Recover header space without shrinking the fixed output controls.
    const int top=h<768?148:graphTop;
    const int maxGraph=h-top-footer-bankHeader-(focus?0:minBank)-21;
    const int preferred=std::min(h>=960?378+(h-1020):h>=880?282+(h-900):h-574,std::max(150,(h-76)*42/100));
    const int base=std::clamp(preferred,150,maxGraph);
    const int gh=focus?h-262:std::clamp(base+std::clamp(splitOffset,-4096,4096),150,maxGraph);
    g.graph={18,top,graphW,gh};
    if(iw)g.inspector={18+graphW+9,top,iw,gh};
    count=std::clamp(count,0,maxOutputs);
    if(!focus){
        const int y=top+gh+51, bh=h-footer-6-y;
        g.main={8,y,stripWidth,bh};g.bank={219,y,w-227,bh};
        g.compact=g.compact||bh<384;
        g.splitter={8,top+gh+7,w-16,4};
        fitBank(g,w,count,first);
    }
    return g;
}
inline constexpr int shellHeight=76;
constexpr Geometry embeddedLayout(int w,int h,int count,int first,bool focus=false,int splitOffset=0) noexcept {
    if(w<288||h<576)return {};
    if(w<1024){
        Geometry g;g.fits=true;g.compact=true;g.inspectorOverlay=true;g.focused=focus;
        // Figma 716/544 dock frames share a bank top of 494 at 936px body height.
        // Use the actual dock pane, never the outer desktop width.
        const int top=w<600?(h<650?110:128):(w>=760&&h<650?80:98);
        const int minimumBank=w<760&&h<650?282:minBank;
        const int maxGraph=h-top-footer-51-6-minimumBank;
        const int preferred=(w<600?315:345)+(h-936)*45/100;
        const int gh=focus?h-top-footer-12:std::clamp(preferred+std::clamp(splitOffset,-4096,4096),90,maxGraph);
        g.graph={18,top,w-36,gh};
        if(!focus){const int y=top+gh+51;g.main={8,y,stripWidth,h-footer-6-y};g.bank={219,y,w-227,g.main.h};g.splitter={8,top+gh+7,w-16,4};fitBank(g,w,count,first);}
        return g;
    }
    if(h+shellHeight<minHeight){
        Geometry g;g.fits=true;g.compact=true;g.inspectorOverlay=true;g.focused=focus;
        const int top=80, maxGraph=h-top-footer-51-6-minBank;
        const int gh=focus?h-top-footer-12:std::clamp(150+std::clamp(splitOffset,-4096,4096),90,maxGraph);
        g.graph={18,top,w-36,gh};
        if(!focus){
            const int y=top+gh+51;g.main={8,y,stripWidth,h-footer-6-y};g.bank={219,y,w-227,g.main.h};g.splitter={8,top+gh+7,w-16,4};
            fitBank(g,w,count,first);
        }return g;
    }
    auto g=layout(std::max(w,minWidth),h+shellHeight,count,first,focus,splitOffset);
    if(w<minWidth&&g.fits){g.graph.w=w-36;if(!focus){fitBank(g,w,count,first);g.splitter.w=w-16;}}
    if(!g.fits)return g;
    auto shift=[](Rect& r){if(r.h>0)r.y-=shellHeight;};
    shift(g.graph);shift(g.inspector);shift(g.main);shift(g.bank);shift(g.splitter);
    return g;
}
// Contextual editors replace the graph area in the approved dock layout.
// Keep the output header and full channel controls visible when height permits;
// on short work areas retain the existing overlay instead of crushing faders.
constexpr Geometry reserveContextualBank(Geometry g,int editorBottom,int minimumHeight=minBank) noexcept {
    if(!g.fits||g.focused||g.bank.h<=0)return g;
    const int y=editorBottom+39; // 4px gap + 35px bank header
    if(y<=g.bank.y||g.bank.y+g.bank.h-y<minimumHeight)return g;
    const int delta=y-g.bank.y;
    g.bank.y+=delta;g.bank.h-=delta;
    g.main.y+=delta;g.main.h-=delta;
    g.splitter.y=editorBottom+1;
    return g;
}
constexpr int pageBank(const Geometry& g,int direction) noexcept {
    return g.firstOutput+(direction<0?-g.visibleOutputs:g.visibleOutputs);
}
// Delay presentation: an acoustic path difference, not measured cabinet spacing.
inline constexpr double speedOfSoundMetresPerMs=.343;
inline double delayDisplayRange(double delayMs) noexcept {
    if(!std::isfinite(delayMs))return 5.;
    for(double range:{5.,10.,20.,50.,100.,200.,500.})
        if(delayMs<=range*.8||range==500.)return range;
    return 500.;
}
inline double delayDragValue(double base,int delta,int travel,double range,bool fine=false) noexcept {
    if(!std::isfinite(base)||!std::isfinite(range)||range<=0.)return 0.;
    range=std::min(500.,range);
    const double requested=base+double(delta)*range/(std::max(1,travel)*(fine?10.:1.));
    return std::clamp(std::round(std::clamp(requested,0.,range)*100.)/100.,0.,range);
}
struct DelayAlignmentGeometry {
    Rect reference{},delayed{};
    int start{},end{},current{},travel{},dimensionY{},rulerY{};
    double range{};
    bool fits{};
};
inline DelayAlignmentGeometry delayAlignment(Rect panel,double ms,double range) noexcept {
    DelayAlignmentGeometry g;
    if(panel.w<200||panel.h<124||!std::isfinite(ms)||!std::isfinite(range)||range<=0.)return g;
    g.range=std::min(500.,range);
    const int height=std::clamp(panel.h-83,40,83),width=(height*3+2)/4;
    g.start=panel.x+12+width;g.end=panel.x+panel.w-12-width;
    g.travel=g.end-g.start;if(g.travel<=0)return g;
    g.current=g.start+int(std::round(std::clamp(ms/g.range,0.,1.)*g.travel));
    const int speakerY=panel.y+34;
    g.reference={g.start-width,speakerY,width,height};
    g.delayed={g.current,speakerY,width,height};
    g.dimensionY=panel.y+panel.h-29;g.rulerY=panel.y+panel.h-16;
    g.fits=true;return g;
}
// Generic editable stereo 4-way seed; never selects or arms physical pins.
inline constexpr std::array<double,3> defaultSplits{80.,250.,2400.};
inline constexpr double minimumHz=20., spacing=1.01;
inline double maximumHz(double rate) noexcept {
    return std::isfinite(rate)&&rate>=8000.&&rate<=384000.?std::min(20000.,rate*.45):0.;
}
inline bool validSplits(const std::array<double,3>& s,double rate) noexcept {
    double previous=minimumHz;
    const auto max=maximumHz(rate);
    for(double hz:s){if(!std::isfinite(hz)||hz<=previous*spacing||hz>=max)return false;previous=hz;}
    return true;
}
// Drag/keyboard clamp the requested shared boundary, not the adjacent filter.
// An exact typed value may instead be rejected by the host if outside bounds.
inline std::array<double,3> moveSplit(std::array<double,3> s,std::size_t i,double hz,double rate) noexcept {
    if(i>=s.size()||!validSplits(s,rate)||!std::isfinite(hz))return s;
    const double lo=std::nextafter((i?s[i-1]:minimumHz)*spacing,std::numeric_limits<double>::infinity());
    const double hi=std::nextafter(i+1<s.size()?s[i+1]/spacing:maximumHz(rate),0.);
    const auto previous=s[i];
    if(lo<=hi)s[i]=std::clamp(hz,lo,hi);
    // Floating-point roundoff near a boundary must not produce invalid intent.
    if(!validSplits(s,rate))s[i]=previous;
    return s;
}
inline double hzAt(double fraction,double rate) noexcept {
    const double max=maximumHz(rate);
    if(max<=minimumHz||!std::isfinite(fraction))return 0.;
    return minimumHz*std::pow(max/minimumHz,std::clamp(fraction,0.,1.));
}
inline double fractionAt(double hz,double rate) noexcept {
    const double max=maximumHz(rate);
    if(max<=minimumHz||!std::isfinite(hz)||hz<=0.)return 0.;
    return std::clamp(std::log(hz/minimumHz)/std::log(max/minimumHz),0.,1.);
}
inline std::array<double,3> keyboardSplit(std::array<double,3> s,std::size_t i,int direction,bool fine,double rate) noexcept {
    if(i>=s.size()||direction==0)return s;
    return moveSplit(s,i,s[i]*std::exp2((direction<0?-1.:1.)*(fine?1./120.:1./12.)),rate);
}
} // namespace armix::lms::ui
