// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeFaderPanel.h"
#include <chrono>
#include <iostream>
#include <cstdlib>
using namespace armix::native_mixer;
static void check(bool b,const char* msg){if(!b){std::cerr<<msg<<"\n";std::exit(1);}}
int runFaderPanelProbe(int argc,char** argv){
    std::cerr<<"FADER_PROBE: init GUI\n";
    juce::ScopedJuceInitialiser_GUI gui;
    std::cerr<<"FADER_PROBE: artwork\n";
    HardwareArtwork art;
    std::cerr<<"FADER_PROBE: components\n";
    juce::Image finish(juce::Image::RGB,100,224,true);
    juce::Graphics surface(finish);
    art.drawFaderMetal(surface,{0,7,100,37},true);
    art.drawFaderMetal(surface,{0,53,100,37},true);
    art.drawFaderMetal(surface,{0,181,100,37},true); // Same phase, one 128px tile later.
    bool visibleGrain=false,differentPhase=false;
    for(int i=10;i<85;++i){
        const auto pixel=finish.getPixelAt(i,67);
        check(pixel==finish.getPixelAt(i,195),"brushed plate keeps a shared 128px tile phase");
        visibleGrain=visibleGrain||pixel!=finish.getPixelAt(9,67);
        differentPhase=differentPhase||pixel!=finish.getPixelAt(i,21);
    }
    check(visibleGrain&&differentPhase,"brushed plate grain visible and does not reset per row");
    // Actual raster: dark contact wall, lit opposing lip and unchanged
    // surrounding chassis. Depth must not be achieved by darkening the deck.
    juce::Image recess(juce::Image::RGB,72,120,true);
    juce::Graphics recessPainter(recess);
    art.drawFaderMetal(recessPainter,recess.getBounds());
    const auto outside=recess.getPixelAt(10,60);
    art.drawFaderPocket(recessPainter,{20,10,32,100});
    check(recess.getPixelAt(10,60)==outside,"pocket effect stays inside the machined well");
    check(recess.getPixelAt(21,60).getRed()+8<recess.getPixelAt(26,60).getRed()&&
          recess.getPixelAt(34,11).getRed()+8<recess.getPixelAt(34,20).getRed(),
          "fader pocket has a directional inner contact shadow");
    check(recess.getPixelAt(50,60).getRed()>recess.getPixelAt(21,60).getRed()+8,
          "opposing lip reflects light rather than using a uniform black outline");
    NativeFaderPanel ch(art),main(art);
    ch.setBounds(0,0,149,293);main.setBounds(0,0,149,293);
    FaderProjection s;s.channel=1;s.db=0;s.available=true;
    ch.setAccepted(s);s.channel=2;s.main=true;s.stereo=true;main.setAccepted(s);
    std::cerr<<"FADER_PROBE: projection and keyboard\n";
    check(ch.travel()==juce::Rectangle<float>(85,70,32,190),"reference fader travel");
    int commands=0;FaderIntent last{};
    ch.onIntent=[&](FaderIntent i){++commands;last=i;};
    check(ch.keyPressed(juce::KeyPress(juce::KeyPress::upKey)),"keyboard intent");
    check(commands==1&&last.channel==1&&last.edge==0&&last.final&&std::abs(last.db-0.1f)<.0001f,"keyboard intent payload");
    FaderProjection unavailable;unavailable.channel=1;
    ch.setAccepted(unavailable);check(!ch.keyPressed(juce::KeyPress(juce::KeyPress::upKey))&&commands==1,"unavailable command");
    s.channel=1;s.main=false;s.stereo=false;s.db=0;ch.setAccepted(s);
    {
        NativeFaderPanel feel(art);feel.setSize(149,293);
        FaderProjection accepted;
        accepted.channel=43;accepted.db=-20;accepted.available=accepted.authorized=accepted.readable=true;
        accepted.meterEpoch=5;accepted.meterWorkspace=10;accepted.roster=9;
        feel.setAccepted(accepted);
        auto source=juce::Desktop::getInstance().getMainMouseSource();
        const auto now=juce::Time::getCurrentTime();
        const auto start=juce::Point<float>(101,200),target=juce::Point<float>(101,113);
        const auto event=[&](juce::Point<float> p,bool pressed,int clicks=1){
            return juce::MouseEvent(source,p,juce::ModifierKeys(pressed?juce::ModifierKeys::leftButtonModifier:0),
                0,0,0,0,0,&feel,&feel,now,start,now,clicks,clicks==1&&p!=start);
        };
        int finals=0;float requested=-60;
        feel.onIntent=[&](FaderIntent i){
            if(i.final){++finals;requested=i.db;accepted.inFlight=true;feel.setAccepted(accepted);}
        };
        feel.mouseDown(event(start,true));feel.mouseDrag(event(target,true));
        const auto draft=feel.displayedDb();
        auto busy=accepted;busy.available=false;feel.setAccepted(busy);
        check(draft!=accepted.db&&feel.displayedDb()==draft,"transient busy/readback cannot erase the active drag");
        feel.mouseUp(event(target,false));
        check(finals==1&&feel.displayedDb()==requested&&requested!=accepted.db,"pointer release keeps final draft while exact command is pending");
        feel.setAccepted(accepted);
        check(feel.displayedDb()==requested,"stale accepted position cannot flash back while pending");
        accepted.inFlight=false;feel.setAccepted(accepted);
        check(feel.displayedDb()==-20,"rejected command returns to accepted value");
        feel.mouseDown(event(start,true));feel.mouseDrag(event(target,true));feel.mouseUp(event(target,false));
        accepted.inFlight=false;accepted.db=requested;feel.setAccepted(accepted);
        check(finals==2&&feel.displayedDb()==requested,"accepted final settles at engine value");
        feel.mouseDown(event(start,true));feel.mouseDrag(event(target,true));feel.mouseUp(event(target,false));
        ++accepted.meterWorkspace;accepted.db=-9;feel.setAccepted(accepted);
        check(finals==3&&feel.displayedDb()==-9,"workspace change never inherits the previous drag");
        accepted.inFlight=false;feel.setAccepted(accepted);
        feel.mouseDown(event(start,true,2));feel.mouseUp(event(start,false,2));
        check(finals==3,"second fader press does not emit a competing jump");
        feel.mouseDoubleClick(event(start,true,2));
        check(finals==4&&requested==0.f&&feel.displayedDb()==0.f,"double-click sends one unity request through the ACK path");

    }
    // Exercise actual JUCE pixels at one logical pixel per raster pixel.
    // The shifted 10px lane begins at x24; 2px each side leave six live pixels.
    constexpr int x=27,bottom=274,pitch=14;
    auto raster=[&] {
        juce::Image result(juce::Image::RGB,149,293,true);
        juce::Graphics painter(result);ch.paint(painter);return result;
    };
    const auto off=raster();
    // Check the full deck, not just its narrower cap/slot pocket.
    check(off.getPixelAt(147,1).getRed()+14<off.getPixelAt(147,9).getRed()&&
          off.getPixelAt(0,80).getRed()+10<off.getPixelAt(8,80).getRed()&&
          off.getPixelAt(148,80).getRed()>off.getPixelAt(145,80).getRed()+5&&
          off.getPixelAt(74,292).getRed()>off.getPixelAt(74,288).getRed()+6,
          "whole fader deck has a dark upper/left seat and a softly lit opposing lip");
    auto* clearClip=dynamic_cast<juce::Button*>(ch.findChildWithID("mixer.fader.clip-reset"));
    check(clearClip&&!clearClip->getToggleState(),"visible accessible CLIP reset starts idle");
    check(off.getPixelAt(x,54).getRed()>off.getPixelAt(x,54).getGreen(),
          "the original dark-red lamp sits above the mono LED lane");
    s.clip=true;ch.setAccepted(s,950);
    const auto clipOn=raster();
    check(clearClip->getToggleState()&&clipOn.getPixelAt(x,54).getRed()>200,"accepted clipping lights the lamp");
    s.clip=false;ch.setAccepted(s,951);
    check(clearClip->getToggleState(),"full-scale warning stays latched independently from the moving LEDs");
    s.clip=true;ch.setAccepted(s,952);
    clearClip->onClick();
    check(!clearClip->getToggleState()&&raster().getPixelAt(x,54)==off.getPixelAt(x,54),
          "local reset clears only the warning");
    ch.setAccepted(s,953);
    check(!clearClip->getToggleState(),"same high run does not relight after reset");
    s.clip=false;ch.setAccepted(s,954);
    s.clip=true;ch.setAccepted(s,955);
    check(clearClip->getToggleState(),"a new full-scale event relights the warning");
    ++s.meterEpoch;s.clip=false;ch.setAccepted(s,956);
    check(!clearClip->getToggleState()&&commands==1,"device epoch clears clip, no audio command emitted");
    const int unityY=int(std::round(ch.travel().getY()+ch.travel().getHeight()*(1-faderPercent(0.f)/100)));
    check(off.getPixelAt(123,unityY)==juce::Colour(0xffa6c0cc),"drawn unity tick shares the exact fader taper row");
    const int slotX=juce::roundToInt(ch.travel().getCentreX());
    const int lastSlot=juce::roundToInt(ch.travel().getBottom())-5;
    const auto nearCap=off.getPixelAt(slotX,unityY+30);
    const auto lit=off.getPixelAt(slotX,unityY+58);
    const auto foot=off.getPixelAt(slotX,lastSlot);
    check(lit.getGreen()>nearCap.getGreen()+18&&lit.getGreen()>foot.getGreen()+18,
          "cast shadow darkens under the cap and the cyan slot rolls off at its foot");
    check(off.getPixelAt(slotX+2,unityY+58).getGreen()<lit.getGreen(),
          "slot light retains its dark side wall");

    s.meterLeft=-44;ch.setAccepted(s,1000);
    const auto low=raster();
    check(low.getPixelAt(49,bottom-1)==juce::Colour(0xffa5c0cc)&&
          low.getPixelAt(x,bottom-1)!=off.getPixelAt(x,bottom-1)&&
          low.getPixelAt(x,bottom)==off.getPixelAt(x,bottom),"LED floor shares the last -60 dBFS tick pixel");
    s.meterLeft=-8;ch.setAccepted(s,1020);
    const auto high=raster();
    for(int column=26;column<32;++column)
        check(low.getPixelAt(column,bottom-5)!=off.getPixelAt(column,bottom-5),"six-pixel portrait aperture");
    check(low.getPixelAt(25,bottom-5)==off.getPixelAt(25,bottom-5)&&
          low.getPixelAt(32,bottom-5)==off.getPixelAt(32,bottom-5),"two dark optical rails per lane");
    for(int row=1;row<=12;++row)
        check(low.getPixelAt(x,bottom-row)!=off.getPixelAt(x,bottom-row),"twelve-pixel portrait cell");
    for(int row:{13,14})
        check(low.getPixelAt(x,bottom-row)==juce::Colour(0xff02070b)&&
              high.getPixelAt(x,bottom-row)==low.getPixelAt(x,bottom-row),"stationary dark two-pixel separator");
    check(low.getPixelAt(x,bottom-5)==high.getPixelAt(x,bottom-5)&&
          high.getPixelAt(x,bottom-5).getGreen()>high.getPixelAt(x,bottom-5).getRed(),
          "fixed-height gradient does not move with level");
    const int peakY=bottom-13*pitch-5;
    check(high.getPixelAt(x,peakY).getRed()>high.getPixelAt(x,peakY).getGreen(),"amber upper held cell");
    s.meterLeft=-60;ch.setAccepted(s,1030);
    const auto falling=raster();
    check(falling.getPixelAt(x,bottom-5)==off.getPixelAt(x,bottom-5)&&
          falling.getPixelAt(x,peakY)==high.getPixelAt(x,peakY),"held LED independently survives zero live level");
    ch.setAccepted(s,1991);
    const auto released=raster();
    check(released.getPixelAt(x,peakY)==off.getPixelAt(x,peakY)&&
          released.getPixelAt(x,peakY+pitch)!=off.getPixelAt(x,peakY+pitch),"held LED releases by a whole row");
    ++s.meterEpoch;ch.setAccepted(s,2000);
    check(raster().getPixelAt(x,peakY+pitch)==off.getPixelAt(x,peakY+pitch),"device epoch clears stale held peaks");

    s.meterLeft=-30;ch.setAccepted(s,2020);
    s.channel=2;s.main=true;s.stereo=true;s.meterLeft=-3;s.meterRight=-25;
    main.setAccepted(s,2020);
    const auto renderMain=[&]{
        juce::Image result(juce::Image::RGB,149,293,true);
        juce::Graphics painter(result);main.paint(painter);return result;
    }();
    // Partial paints must preserve the exact pixels of the complete raster.
    // This exercises meter, lamp, text and fader-only dirty rectangles.
    const auto verifyClipped=[&](NativeFaderPanel& panel,const juce::Image& full){
        for(const auto dirty:std::array<juce::Rectangle<int>,4>{{
            {0,0,149,40},{5,43,47,20},{5,75,47,195},{70,45,79,240}}}){
            juce::Image clipped(juce::Image::RGB,149,293,true);
            juce::Graphics painter(clipped);
            painter.reduceClipRegion(dirty);
            panel.paint(painter);
            for(int py=dirty.getY();py<dirty.getBottom();++py)
                for(int px=dirty.getX();px<dirty.getRight();++px)
                    check(clipped.getPixelAt(px,py)==full.getPixelAt(px,py),
                          "dirty-region fader raster equals full raster");
        }
    };
    verifyClipped(ch,raster());verifyClipped(main,renderMain);
    const int upper=bottom-12*pitch-4;
    check(renderMain.getPixelAt(21,upper)!=renderMain.getPixelAt(34,upper),"independent stereo/MAIN live lanes");
    s.channel=1;s.main=false;s.stereo=false;
    std::cerr<<"FADER_PROBE: first native render\n";
    juce::Image frame(juce::Image::RGB,300,293,true);
    juce::Graphics g(frame);
    {juce::Graphics::ScopedSaveState saved(g);g.reduceClipRegion(0,0,149,293);ch.paint(g);}
    std::cerr<<"FADER_PROBE: MAIN native render\n";
    {juce::Graphics::ScopedSaveState saved(g);g.setOrigin(151,0);g.reduceClipRegion(0,0,149,293);main.paint(g);}
    std::cerr<<"FADER_PROBE: PNG output\n";
    if(argc>1){
        auto f=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));
        check(!f.exists()||f.deleteFile(),"stale render");
        juce::FileOutputStream stream(f);check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(frame,stream),"write rendered panels");
    }
    // Exercise real JUCE paint, reuse cache, and change telemetry only.
    std::cerr<<"FADER_PROBE: repeated telemetry and paint\n";
    const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<1000;++i){s.meterLeft=-60+float(i%61);ch.setAccepted(s);ch.paint(g);}
    const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::cerr<<"FADER_PROBE: teardown\n";
    check(commands==1,"readback emitted command");
    std::cout<<"PASS: actual JUCE fader panel, V51 six-by-twelve LED face and independent hold, original grain, two cap roles, keyboard/availability/readback; 1000 offscreen paints "<<ms<<" ms (not product frame or RAM benchmark)\n";
    return 0;
}
