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
// Owner-approved V7.6 FINAL: full lower bank; MAIN is a conditional upper monitor.
// Prefer comfortable hardware lanes in a browser dock, page the remaining outputs.
constexpr void fitBank(Geometry& g,int w,int count,int first) noexcept {
    count=std::clamp(count,0,maxOutputs);
    const int target=w>=1500?208:w>=1024?190:178;
    const int capacity=std::clamp((w-16+3)/(target+3),1,std::max(1,count));
    g.visibleOutputs=std::min(count,capacity);
    g.stripWidth=std::clamp((w-16-3*(capacity-1))/capacity,139,260);
    g.stripPitch=g.stripWidth+3;g.bank.x=8;
    g.firstOutput=std::clamp(first,0,std::max(0,count-g.visibleOutputs));
    g.bank.w=g.visibleOutputs?g.visibleOutputs*g.stripPitch-3:0;
    g.contentWidth=count?count*g.stripPitch-3:0;
}
// V7.6: shared strip geometry drives painting and hit-testing. All lanes
// occupy the complete usable body height; a remainder < one LED pitch is intentional.
struct StripAnatomy {int identity,sourceY,sourceH,lcdY,lcdH,meterY;};
constexpr StripAnatomy stripAnatomy(int) noexcept {return {25,29,28,59,21,84};}
constexpr int meterRows(int bankHeight) noexcept {
    return std::clamp((bankHeight-stripAnatomy(bankHeight).meterY-6)/14,1,256);
}
constexpr int mainMeterRows(int graphHeight) noexcept {return std::clamp((graphHeight-39)/14,1,256);}
struct StripLanes {Rect meter,fader,rack,gain,clip;};
constexpr StripLanes stripLanes(int w,int h) noexcept {
    const auto a=stripAnatomy(h);
    const int mw=36,remaining=std::max(85,w-10-mw-8);
    const int rw=std::max(43,remaining*46/100),fw=remaining-rw;
    const int mh=meterRows(h)*14,fx=5+mw+4,rx=fx+fw+4;
    const int clipX=w-5-32;
    return {{5,a.meterY,mw,mh},{fx,a.meterY,fw,mh},{rx,a.meterY,rw,mh},
            {5,a.lcdY,std::max(1,clipX-9),a.lcdH},{clipX,a.lcdY,32,a.lcdH}};
}
constexpr Rect stripRackKey(const StripLanes& l,int n) noexcept {
    if(n<0||n>=5)return {};
    const int y0=l.rack.y+l.rack.h*n/5,y1=l.rack.y+l.rack.h*(n+1)/5;
    const int h=std::max(1,std::min(44,l.rack.h/5-6));
    return {l.rack.x,y0+(y1-y0-h)/2,l.rack.w,h};
}
// Retain original ARI artwork, not its display dimensions.
// Limit cap to 30% of lane height and 24x51 logical pixels.
// Source detent at row 38 is the shared paint, label and drag anchor.
struct AriFaderGeometry {int width,height,top,bottom,travel;};
constexpr AriFaderGeometry ariFaderGeometry(int laneWidth,int laneHeight) noexcept {
    const int maxW=std::clamp(laneWidth-58,1,24);
    const int maxH=std::max(1,std::min(51,laneHeight*3/10));
    const int w=std::max(1,std::min(maxW,maxH*36/77));
    const int h=(w*77+18)/36;
    const int top=(h*38+38)/77+3,bottom=h-(h*38+38)/77+3;
    return {w,h,top,bottom,std::max(1,laneHeight-top-bottom)};
}
// Separate mechanical travel and engraved scale. Reserve shadow clearance even
// at minimum width; keep all pointer/drag geometry derived from the same lane.
constexpr Rect stripFaderTrack(const StripLanes& l) noexcept {
    return {l.fader.x,l.fader.y,l.fader.w-25,l.fader.h};
}
constexpr Rect stripGainScale(const StripLanes& l) noexcept {
    return {l.fader.x+l.fader.w-25,l.fader.y,25,l.fader.h};
}
constexpr AriFaderGeometry stripCapGeometry(const StripLanes& l) noexcept {
    const auto track=stripFaderTrack(l);
    return ariFaderGeometry(58+std::max(1,track.w-8),track.h);
}
// Preserve unity gain and the lower endpoint before optional scale labels.
constexpr bool ariFaderTick(int travel,int db) noexcept {
    if(db==0||db==-60)return true;
    if(db==6)return travel>=132;
    if(travel>=66)return db==-12||db==-24||db==-36||db==-48;
    return travel>=36&&db==-24;
}
// Stable semantic command IDs: hidden module keys are empty, contextual or More.
inline constexpr int dlmsCommandHeight=30;
constexpr int dlmsHeaderHeight(int) noexcept {return 40;}
constexpr Rect dlmsChainKey(int width,int n) noexcept {
    const int index=n==3?0:n==1?1:n==2?2:n==0?3:-1;
    if(index<0)return {};
    const int available=std::min(width-24,420),w=(available-12)/4;
    return {12+index*(w+4),width<1024?7:8,w,dlmsCommandHeight};
}
// Title commands are aligned to the response LCD, not the window edge.
// Use the approved 80/84 desktop keys and 105/100 dock keys when the
// bank owns Focus. The three-key narrow/focused state retains equal slots.
constexpr Rect dlmsTitleKey(const Geometry& g,int width,bool bankFocus,int n) noexcept {
    if(n<0||n>2||!g.fits)return {};
    const int y=g.graph.y-31;
    if(bankFocus){
        const int right=g.graph.x+g.graph.w-(width<1024?3:5);
        const int linkW=width<1024?105:80,filterW=width<1024?100:84,gap=width<1024?12:8;
        if(!g.inspectorOverlay)return n==1?Rect{right-linkW,y,linkW,dlmsCommandHeight}:Rect{};
        if(n==2)return {right-filterW,y,filterW,dlmsCommandHeight};
        if(n==1)return {right-filterW-gap-linkW,y,linkW,dlmsCommandHeight};
        return {};
    }
    const int w=std::clamp((width-110)/3,52,width<1024?90:130);
    return n==1?Rect{width-12-w,y,w,dlmsCommandHeight}:n==2?Rect{width-17-2*w,y,w,dlmsCommandHeight}:Rect{};
}
inline constexpr int shellHeight=76;
constexpr Geometry embeddedLayout(int w,int h,int count,int first,bool focus=false,int splitOffset=0,bool hostedRibbon=false) noexcept {
    Geometry g;if(w<288||h<576)return g;
    g.fits=true;g.focused=focus;g.compact=w<1500||h<850;
    const int top=(hostedRibbon?0:dlmsHeaderHeight(w))+36;
    const int bottom=h-footer-6;
    const int available=bottom-top-51;
    const int maxGraph=available-282;
    // The title belongs to the upper half; reserve minimum readable bank.
    const int preferred=(available-36)/2;
    const int gh=focus?bottom-top-5:std::clamp(preferred+std::clamp(splitOffset,-4096,4096),90,maxGraph);
    const int bh=focus?0:available-gh;
    const int mw=!focus&&gh>=120?(w>=1500?140:w>=768?86:0):0;
    g.inspectorOverlay=false;
    const int iw=w>=1700?330:w>=1320?285:w>=768?210:w>=496?154:112;
    const int gx=18+(mw?mw+8:0);
    g.graph={gx,top,w-gx-18-(iw?iw+9:0),gh};
    if(iw)g.inspector={gx+g.graph.w+9,top,iw,gh};
    if(mw)g.main={8,top,mw,gh};
    if(!focus){
        g.bank={8,top+gh+51,w-16,bh};
        g.splitter={8,top+gh+7,w-16,4};fitBank(g,w,count,first);
    }
    return g;
}
constexpr Geometry layout(int w,int h,int count,int first,bool focus=false,int splitOffset=0) noexcept {
    if(w<minWidth||h<minHeight)return {};
    auto g=embeddedLayout(w,h-shellHeight,count,first,focus,splitOffset);
    auto shift=[](Rect& r){if(r.h>0)r.y+=shellHeight;};
    shift(g.graph);shift(g.inspector);shift(g.main);shift(g.bank);shift(g.splitter);return g;
}
// Use the crossover region itself. On short work areas prioritize the active
// editor while preserving a usable, pageable output bank.
constexpr Geometry contextEditorLayout(Geometry g,int minimumEditorHeight) noexcept {
    if(!g.fits||g.focused||g.bank.h<=0)return g;
    constexpr int minimumContextBank=184;
    const int delta=std::clamp(minimumEditorHeight-(g.graph.h+43),0,std::max(0,g.bank.h-minimumContextBank));
    g.graph.h+=delta;g.inspector.h+=delta;
    if(g.main.w>0)g.main.h+=delta;
    g.splitter.y+=delta;g.bank.y+=delta;g.bank.h-=delta;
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
    if(panel.w<200||panel.h<100||!std::isfinite(ms)||!std::isfinite(range)||range<=0.)return g;
    g.range=std::min(500.,range);
    const int height=std::clamp(panel.h-68,26,83),width=(height*3+2)/4;
    g.start=panel.x+12+width;g.end=panel.x+panel.w-12-width;
    g.travel=g.end-g.start;if(g.travel<=0)return g;
    g.current=g.start+int(std::round(std::clamp(ms/g.range,0.,1.)*g.travel));
    g.dimensionY=panel.y+panel.h-29;g.rulerY=panel.y+panel.h-16;
    // Keep the ruler fixed, with the cabinets just above the dimension label.
    // Preserve room for the reference/drag captions at the minimum panel size.
    const int speakerY=std::max(panel.y+34,g.dimensionY-17-height);
    g.reference={g.start-width,speakerY,width,height};
    g.delayed={g.current,speakerY,width,height};
    g.fits=true;return g;
}
// Preserve an already owned pin. Otherwise a device-only click may bind
// a unique free pin; ambiguous crossover destinations need a named choice.
template<typename Ports>
constexpr int uniqueDlmsPort(const Ports& ports,int existingOrdinal=-1) noexcept {
    int only=-1,count=0;
    for(const auto& port:ports){
        if(port.occupied||port.physical<0||port.ordinal<0)continue;
        if(port.ordinal==existingOrdinal)return port.physical;
        only=port.physical;++count;
    }
    return count==1?only:-1;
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
