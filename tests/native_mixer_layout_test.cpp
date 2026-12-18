// SPDX-License-Identifier: AGPL-3.0-only
#include "MixerLayoutModel.h"
#include "MixerRibbonGeometry.h"
#include <iostream>
#include <cstdlib>
#include <limits>
using namespace armix::native_mixer;
void check(bool v,const char* msg){if(!v){std::cerr<<msg<<"\n";std::exit(1);}}
int main(){
    static_assert(mixerRibbonControlHeight == 28);
    // The optical cluster leaves identical margins whether the glyph leads
    // or trails, without shrinking the actual ribbon hit target.
    for(const float width:{49.f,61.f,98.f}){
        for(const bool trailing:{false,true}){
            const auto group=mixerRibbonInlineLayout(width,30.f,14.f,5.f,trailing);
            const float left=trailing?group.captionX:group.iconX;
            const float right=trailing?group.iconX+14.f:group.captionX+group.captionWidth;
            check(left>=9.f&&right<=width-9.f&&left==width-right,"centred ribbon glyph/caption cluster");
        }
    }
    static_assert(panCapWidth == 18.f && panCapHeight == 40.f,
                  "Use the original PAN image at its unscaled dimensions");
    static_assert(panCapBodyCentreY == 13.5f &&
                  panCapOffsetY - panCapHeight * .5f + panCapBodyCentreY == -3.f,
                  "The PAN body, not its cast-shadow canvas, is centred on the track");
    for(int width=100;width<=240;++width){
        const auto columns=levelFaderColumns(width);
        const auto meter=meterScaleLegend(columns),fader=faderScaleLegend(columns,width);
        check(meter.labelX>meter.tickX+meter.accentTick&&
              meter.labelRight<=columns.meterX+columns.meterWidth-2&&
              meter.labelRight-meter.labelX>=10,"meter numerals clear ticks/edge");
        check(fader.labelX>fader.tickX+fader.accentTick&&
              fader.labelRight<=width-2&&
              fader.labelRight-fader.labelX>=10,"fader numerals clear pocket/ticks/edge");
    }
    bool panLatched=false;
    check(dragPan(.08f,false,false,panLatched)==.08f&&!panLatched,"outside PAN capture radius");
    check(dragPan(.065f,false,false,panLatched)==0&&panLatched,"PAN captures centre inside 7%");
    check(dragPan(-.115f,false,false,panLatched)==0&&panLatched,"PAN holds across 12% release radius");
    check(dragPan(-.125f,false,false,panLatched)==-.125f&&!panLatched,"PAN releases outside 12%");
    check(dragPan(.1f,false,true,panLatched)==0&&panLatched,"PAN release snaps inside 12%");
    check(dragPan(.04f,true,true,panLatched)==.04f&&!panLatched,"Alt bypass preserves fine PAN");
    static_assert(!mixerRibbonUsesFigmaDesktop(628)&&!mixerRibbonUsesFigmaDesktop(1049)&&
                  mixerRibbonUsesFigmaDesktop(1050)&&mixerRibbonUsesFigmaDesktop(1920));
    const auto desktop=mixerRibbonSlots(1920);
    check(desktop[1].x==49&&desktop[1].width==107&&desktop[7].width==89&&desktop[9].width==112,
          "Windows WebView ribbon dropdown and action spacing");
    for(int w=555;w<=1920;++w){
        const auto slots=mixerRibbonSlots(w);
        int last=0;
        for(std::size_t i=0;i<12;++i){
            const auto j=w<1050&&i>=10?21-i:i;
            const auto c=slots[j];
            check(c.x>=last&&c.x+c.width<=mixerRibbonContentWidth(w),"Ribbon commands fit accessible scrolling content");
            check(c.width>=28,"No compressed or missing compact hit targets");
            last=c.x+c.width;
        }
        check(slots[9].width>=93&&slots[10].width>=49&&slots[11].width>=65,"Plugins, MIDI and SoundPad stay direct");
    }
    check(mixerRibbonContentWidth(768)==839&&mixerRibbonContentWidth(1920)==1920,"Only overflow scrolls");
    const auto compact=mixerRibbonSlots(628);
    check(compact[8].x==530&&compact[8].width==75&&compact[9].x==610&&
          mixerRibbonButtonHeight(3)==28&&mixerRibbonButtonY(3)==5,
          "Beta.2 compact Add Audio order and uniform ribbon height");
    const auto compactWithStop=mixerRibbonSlots(815);
    check(compactWithStop[11].x+compactWithStop[11].width<=815-40&&
          compactWithStop[10].x>=compactWithStop[11].x+compactWithStop[11].width,
          "815px exposes SoundPad beside Plugins without overlapping STOP; MIDI remains scrollable");
    // Exact qualification oracle, both GAIN and FX (same rack geometry).
    for(auto view:{ProcessingView::effects,ProcessingView::gain}){
        check(solveLayout(804,{false,false,false,view}).heights==std::array<float,8>{25,23,23,27,37,40,585,44},"000 geometry");
        check(solveLayout(804,{true,true,false,view}).heights==std::array<float,8>{25,108,230,27,37,40,293,44},"110 geometry");
        check(solveLayout(804,{true,true,true,view}).heights==std::array<float,8>{25,108,164,112,37,40,288,44},"111 geometry");
    }
    // Odd heights must not create a 1-pixel overflow (and an almost
    // full-height scroll thumb) while preserving the approved even references.
    for(int h=hostedStripMinimumHeight();h<1600;++h)
        for(int mask=0;mask<8;++mask)
            check(solveLayout(h,{bool(mask&4),bool(mask&2),bool(mask&1)}).extent()==h,
                  "every fold fits the exact available height, including odd heights");
    for(int body=390;body<=1500;++body){
        for(float request:{.5f,.95f,1.f,1.25f,1.5f,2.f}){
            const auto scale=hostedMixerFitScale(request,body,42);
            const auto logicalHeight=int(std::floor(body/scale));
            const auto logicalRibbon=int(std::ceil(42./double(scale)));
            check(scale>0&&scale<=request&&logicalHeight-logicalRibbon>=hostedStripMinimumHeight(),
                  "fader and nameplate fit with fixed ribbon at all zoom levels");
        }
    }
    const auto framedField=solveLayout(920,{true,true,false});
    check(framedField.heights==std::array<float,8>{25,108,288,27,37,40,351,44},
          "Windows 1453x1032 WebView body, including native window frame inset");
    check(framedField.extent()==920&&framedField.top(Row::footer)==876,"full-height nameplate");
    // Measured from the assembled Beta.2 renderer at 1920 and 628px wide
    // with the same 1032px height, WIRE open, for both FX RACK and GAIN.
    for(auto view:{ProcessingView::effects,ProcessingView::gain}){
        const auto body=solveLayout(936,{true,true,true,view});
        check(body.heights==std::array<float,8>{25,108,211,112,37,40,359,44},
              "Beta.2 1032px rail balance and full nameplate");
        check(body.extent()==936&&body.top(Row::wire)==344&&body.top(Row::pan)==456&&
              body.top(Row::keys)==493&&body.top(Row::fader)==533&&body.top(Row::footer)==892,
              "Beta.2 aligned WIRE, PAN, MUTE/SOLO/PFL, fader and footer");
    }
    for(int width:{156,157}){
        const auto c=levelFaderColumns(width);
        const auto ruler=faderScaleLegend(c,width);
        check(c.meterX==3&&c.meterWidth==68&&c.faderX==80&&c.faderWidth==32&&
              ruler.labelRight==143,"Windows eight-channel WebView aligns meter, fader pocket and ruler");
    }
    const auto glass=levelFaderColumns(171);
    check(glass.meterX==7&&glass.meterWidth==70&&glass.faderX==90&&glass.faderWidth==32&&
          glass.labelX==127&&glass.labelWidth==26,"Frame 06 measured meter / pocket / ruler");
    for(int h=240;h<=1600;h+=17)for(int mask=0;mask<8;++mask){
        auto l=solveLayout(h,{bool(mask&4),bool(mask&2),bool(mask&1)});
        check(l.height(Row::fader)>=130&&l.extent()>=610,"minimum geometry");
        for(float n:l.heights)check(n>0,"nonpositive row");
    }
    const auto normal=levelFaderColumns(149);
    check(normal.meterX==9&&normal.meterWidth==70&&normal.wellWidth==38&&normal.faderX==85&&
          normal.faderWidth==32&&normal.labelX==127&&normal.labelWidth==21,"level/fader group moves right five pixels");
    for(int w=100;w<=512;++w){
        const auto cols=levelFaderColumns(w);
        check(cols.meterX>=3&&cols.wellWidth>=25&&cols.meterWidth>=cols.wellWidth+21&&
              cols.meterX+cols.meterWidth+3<=cols.faderX,"meter and fader fit without overlap");
        check(cols.faderWidth>=27&&cols.labelX>cols.faderX+cols.faderWidth&&
              cols.labelWidth>=12&&cols.labelX+cols.labelWidth<w,"gain cap and scale fit without clipping");
    }
    auto a=solveLayout(804,{true,true,false}),b=solveLayout(804,{false,false,false});
    FoldMotion motion(a);motion.retarget(b,100);
    check(motion.at(100).heights==a.heights&&motion.active(100),"motion start");
    auto midway=motion.at(190);
    motion.retarget(a,190);
    check(motion.at(190).heights==midway.heights,"reversal discontinuity");
    check(motion.at(370).heights==a.heights&&!motion.active(370),"reversal endpoint");
    motion.retarget(b,400,false);
    check(motion.at(400).heights==b.heights&&!motion.active(400),"immediate geometry");
    for(bool send:{false,true})for(int i=-600;i<=(send?60:100);++i){
        float db=float(i)/10;
        check(std::abs(faderFromPercent(faderPercent(db,send),send)-db)<0.001f,"taper roundtrip");
    }
    check(faderPercent(0)==77&&faderPercent(-60)==0&&faderPercent(10)==100,"source taper knots");
    bool latch=false;check(dragFader(50,190,false,false,latch)==0&&latch,"unity capture");
    check(dragFader(54,190,false,false,latch)==0&&latch,"unity release hysteresis");
    check(dragFader(58,190,false,false,latch)!=0&&!latch,"unity release");
    check(dragFader(50,190,false,true,latch)!=0&&!latch,"alt bypass");
    check(meterSteps(-60,15)==0&&meterSteps(0,15)==15&&meterSteps(-30,15)==8,"meter mapping");
    check(meterSteps(std::numeric_limits<float>::quiet_NaN(),15)==0,"nonfinite meter");
    std::cout<<"PASS: 7 exact geometry fixtures; 8 folds x 81 heights; reversible motion; 1362 taper roundtrips; detent; meter bounds\n";
}
