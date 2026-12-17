// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/GraphicEq31Processor.h"
#include "../src/ArSonFixedFxFace.h"
#include "../src/EmbeddedInterLookAndFeel.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <numbers>
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <chrono>
 #include <future>
#endif

namespace armix::builtin_fx {
struct GraphicEq31RasterProbe {
    static auto& toggle(GraphicEq31Editor& editor) {return editor.drawerToggle_;}
    static auto& level(GraphicEq31Editor& editor) {return editor.level_;}
    static void refresh(GraphicEq31Editor& editor) {editor.timerCallback();}
    static auto levels(const GraphicEq31Editor& editor) {return editor.spectrumDb_;}
    static auto peaks(const GraphicEq31Editor& editor) {return editor.spectrumPeak_;}
    static void freezeFixtureFrame(GraphicEq31Editor& editor) {editor.stopTimer();}
};
}
#if defined(_WIN32)
namespace {
juce::Image captureNativeClient(HWND window){
    RECT r{};
    if(!GetClientRect(window,&r)||r.right<=0||r.bottom<=0||r.right>8192||r.bottom>8192)return {};
    const int w=r.right,h=r.bottom;
    const auto dc=CreateCompatibleDC(nullptr);
    if(!dc)return {};
    BITMAPINFO description{};
    description.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    description.bmiHeader.biWidth=w;
    description.bmiHeader.biHeight=-h; // scanlines are top-down
    description.bmiHeader.biPlanes=1;
    description.bmiHeader.biBitCount=32;
    description.bmiHeader.biCompression=BI_RGB;
    void* bitmapBytes=nullptr;
    const auto bitmap=CreateDIBSection(dc,&description,DIB_RGB_COLORS,&bitmapBytes,nullptr,0);
    juce::Image result;
    if(bitmap&&bitmapBytes){
        const auto old=SelectObject(dc,bitmap);
        if(old&&old!=HGDI_ERROR){
            std::memset(bitmapBytes,0,std::size_t(w)*std::size_t(h)*4);
            // Win32/DWM client capture from the visible HWND, not JUCE's
            // software createComponentSnapshot or a scaled copy of a PNG.
            if(PrintWindow(window,dc,0x0001u|0x0002u)){
                GdiFlush();
                result=juce::Image(juce::Image::RGB,w,h,false);
                juce::Image::BitmapData dest(result,juce::Image::BitmapData::writeOnly);
                const auto* source=static_cast<const unsigned char*>(bitmapBytes);
                for(int y=0;y<h;++y)for(int x=0;x<w;++x){
                    const auto* bgra=source+4*(std::size_t(y)*std::size_t(w)+std::size_t(x));
                    dest.setPixelColour(x,y,juce::Colour::fromRGB(bgra[2],bgra[1],bgra[0]));
                }
            }
            SelectObject(dc,old);
        }
    }
    if(bitmap)DeleteObject(bitmap);
    DeleteDC(dc);
    return result;
}
}
#endif

int main(int argc,char** argv){
    int nativeScale=0;
#if defined(_WIN32)
    if(argc==4&&std::strcmp(argv[2],"--windows-peer")==0){
        if(std::strcmp(argv[3],"100")==0)nativeScale=100;
        else if(std::strcmp(argv[3],"150")==0)nativeScale=150;
        else return 2;
        (void)SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }
#endif
    if(argc!=2&&nativeScale==0)return 2;
    using namespace armix::builtin_fx;
    using Probe=GraphicEq31RasterProbe;
    juce::ScopedJuceInitialiser_GUI initialise;
#if defined(_WIN32)
    if(nativeScale!=0){
        const auto systemDpi=std::max(96u,GetDpiForSystem());
        juce::Desktop::getInstance().setGlobalScaleFactor(float(nativeScale)*.96f/float(systemDpi));
    }
#endif
    armix::ui::EmbeddedInterLookAndFeel typography;
    typography.install();
    GraphicEq31Processor processor,control;
    const std::array<float,GraphicEq31Core::bandCount> flat{};
    const bool flatPreset=processor.setBandsFromPreset(flat,0.f)&&control.setBandsFromPreset(flat,0.f);
    processor.prepareToPlay(48000,128);control.prepareToPlay(48000,128);
    GraphicEq31Editor editor(processor);
    armix::ui::FixedFxFace host(editor);
    constexpr int authoredW=1430,closedH=280,openH=436;
    constexpr int x1000=743,y0=294,base=402,pitch=9;
    int fail=0;
    const auto check=[&](bool ok,const char* what){
        if(!ok){std::cerr<<"FAIL: "<<what<<'\n';++fail;}
    };
    check(flatPreset&&processor.isReady()&&control.isReady(),"production processors prepared with explicit flat preset");
    const auto output=juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
    const auto capture=[&](const char* name){
        const auto image=host.createComponentSnapshot(host.getLocalBounds(),true,1.f);
        auto stream=output.getChildFile(name).createOutputStream();
        if(stream){stream->setPosition(0);stream->truncate();}
        check(stream&&juce::PNGImageFormat{}.writeImageToStream(image,*stream),"write exact JUCE raster");
        return image;
    };
    const auto captureWindows=[&](const char* state){
#if defined(_WIN32)
        if(nativeScale==0)return juce::Image{};
        auto* peer=host.getPeer();
        if(peer==nullptr){check(false,"Windows native peer exists for actual capture");return juce::Image{};}
        const auto engines=peer->getAvailableRenderingEngines();
        const int d2d=engines.indexOf("Direct2D");
        if(d2d<0){check(false,"Direct2D renderer available");return juce::Image{};}
        peer->setCurrentRenderingEngine(d2d);
        check(peer->getCurrentRenderingEngine()==d2d,"actual peer uses Direct2D");
        // Freeze the deterministic fixture, not the production UI. This
        // prevents its valid held frame aging while awaiting Windows capture.
        Probe::freezeFixtureFrame(editor);
        host.repaint();
        peer->performAnyPendingRepaintsNow();
        // Let the peer present to DWM; keep dispatching while the independent
        // PrintWindow caller requests the real client frame.
        auto* messages=juce::MessageManager::getInstance();
        messages->runDispatchLoopUntil(250);
        const auto handle=reinterpret_cast<HWND>(peer->getNativeHandle());
        check(host.applyHostCorner(host,GraphicEq31Editor::chassisCornerRadius)
              &&armix::ui::win32::hardwareWindowRegionMatches(handle,authoredW,8),
              "Direct2D HWND uses the exact 8px authored chassis radius");
        auto readback=std::async(std::launch::async,[handle]{return captureNativeClient(handle);});
        while(readback.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready)
            if(!messages->runDispatchLoopUntil(10))break;
        auto image=readback.get();
        const auto dpi=GetDpiForWindow(handle);
        const float wanted=float(nativeScale)*.01f;
        check(image.isValid(),"PrintWindow returned real Direct2D peer client pixels");
        if(!image.isValid())return juce::Image{};
        const float physicalX=float(image.getWidth())/float(host.getWidth());
        const float physicalY=float(image.getHeight())/float(host.getHeight());
        check(std::abs(physicalX-wanted)<.015f&&std::abs(physicalY-wanted)<.015f,
              "measured physical pixels per authored unit match requested render density");
        const auto path=output.getChildFile(juce::String("geq31-win-")+juce::String(nativeScale)+"-"+juce::String(state)+".png");
        auto stream=path.createOutputStream();
        if(stream){stream->setPosition(0);stream->truncate();}
        check(stream&&juce::PNGImageFormat{}.writeImageToStream(image,*stream),"write actual native client raster");
        const auto receipt=juce::String("source=")+juce::SystemStats::getEnvironmentVariable("GITHUB_SHA","local")+
            "\nrenderer="+engines[d2d]+"\ncapture=PrintWindow(PW_CLIENTONLY | PW_RENDERFULLCONTENT)"+
            "\nmonitorDpi="+juce::String(dpi)+
            "\nappScale="+juce::String(juce::Desktop::getInstance().getGlobalScaleFactor(),4)+
            "\nphysicalScaleX="+juce::String(physicalX,4)+"\nphysicalScaleY="+juce::String(physicalY,4)+"\n";
        check(path.withFileExtension(".txt").replaceWithText(receipt),"write native renderer and scale receipt");
        return image;
#else
        juce::ignoreUnused(state);
        return juce::Image{};
#endif
    };
    const auto pixelAtNative=[](const juce::Image& frame,int x,int y){
        const auto xx=juce::jlimit(0,frame.getWidth()-1,int((double(x)+.5)*frame.getWidth()/1430.));
        const auto yy=juce::jlimit(0,frame.getHeight()-1,int((double(y)+.5)*frame.getHeight()/436.));
        return frame.getPixelAt(xx,yy);
    };
    const auto colourNear=[](juce::Colour c,juce::Colour target,int tolerance){
        return std::abs(int(c.getRed())-int(target.getRed()))<=tolerance&&
            std::abs(int(c.getGreen())-int(target.getGreen()))<=tolerance&&
            std::abs(int(c.getBlue())-int(target.getBlue()))<=tolerance;
    };
    const auto blue=[](juce::Colour p){return p.getBlue()>180&&p.getGreen()>110&&p.getRed()<130;};
    const auto knobPixels=[&](const juce::Image& img){
        int count=0;
        const auto r=Probe::level(editor).getBounds();
        for(int y=r.getY();y<r.getBottom();++y)
            for(int x=r.getX();x<r.getRight();++x)
                if(blue(img.getPixelAt(x,y)))++count;
        return count;
    };
    int scale=100;
    editor.bindHostFaceSize(scale,[&](int request){scale=request;host.apply(scale);return scale;});
    editor.bindHostDrawerSize([&](int h){host.setAuthoredHeight(h);host.apply(scale);});
    bool slotBypassed=false;
    editor.bindHostPower([&](bool bypassed){slotBypassed=bypassed;return true;},
        [&]{return GraphicEq31Editor::HostBypassState{true,slotBypassed,false,false};});
    host.addToDesktop(0);
    host.setVisible(true);
    check(editor.isShowing(),"Native peer and editor are showing");
    check(Probe::toggle(editor).getBounds()==juce::Rectangle<int>(1064,10,100,24),"aligned live header toggle");
    auto closed=capture("geq31-closed.png");
    check(closed.getWidth()==authoredW&&closed.getHeight()==closedH,"collapsed chassis exactly 1430x280");
    const auto capPos=Probe::level(editor).getBounds().getCentre();
    check(knobPixels(closed)>120,"cyan output arc visibly lit at 0 dB");
    Probe::level(editor).setValue(6.0,juce::dontSendNotification);
    auto maxKnob=capture("geq31-output-max.png");
    check(knobPixels(maxKnob)>knobPixels(closed),"pointer and arc move with control");
    for(int dy=-8;dy<=8;++dy)for(int dx=-8;dx<=8;++dx)
        check(closed.getPixelAt(capPos.x+dx,capPos.y+dy)==maxKnob.getPixelAt(capPos.x+dx,capPos.y+dy),
            "metal cap centre stays fixed when pointer moves");
    Probe::level(editor).setValue(0.0,juce::dontSendNotification);
    const auto channelBytes=128*sizeof(float);
    const std::array<double,6> audition{63.,100.,315.,1600.,6300.,12500.};
    std::uint64_t frame=0;
    juce::AudioBuffer<float> pcm(2,128),untapped(2,128);
    juce::MidiBuffer midi;
    int fastBlocks=0,fullBlocks=0;
    const auto produce=[&](double amplitude,bool fullDemo,bool tryFlat){
        for(int block=0;block<64;++block){
            for(int i=0;i<128;++i){
                const double time=double(frame++)/48000.;
                auto s=amplitude*std::sin(2.*std::numbers::pi*1000.*time);
                if(fullDemo)for(const auto hz:audition)
                    s+=.071*std::sin(2.*std::numbers::pi*hz*time);
                pcm.setSample(0,i,float(s));pcm.setSample(1,i,-float(s));
                untapped.setSample(0,i,float(s));untapped.setSample(1,i,-float(s));
            }
            // The host tries the exact-unity shortcut, then always renders
            // the ordinary callback for any denied block. Exercise that same
            // admission on both processors; never starve telemetry on denial.
            const bool fast=tryFlat&&processor.tryExactIdle(pcm.getReadPointer(0),pcm.getReadPointer(1),128);
            const bool referenceFast=tryFlat&&control.tryExactIdle(untapped.getReadPointer(0),untapped.getReadPointer(1),128);
            check(fast==referenceFast,"spectrum tap does not change exact-idle admission");
            if(fast)++fastBlocks;
            else {++fullBlocks;processor.processBlock(pcm,midi);}
            if(!referenceFast)control.processBlock(untapped,midi);
            for(int side=0;side<2;++side)
                check(std::memcmp(pcm.getReadPointer(side),untapped.getReadPointer(side),channelBytes)==0,
                      "spectrum tap must leave audio bit-identical");
        }
        Probe::refresh(editor);
    };
    check(!(processor.spectrumTap().epoch()&1u),"closed drawer leaves PCM tap off");
    Probe::toggle(editor).onClick();
    check(host.getHeight()==openH&&host.getWidth()==authoredW,"click opens exact 1430x436 chassis");
    check(processor.spectrumTap().epoch()&1u,"open native editor enables PCM tap");
    // The 4,096-frame low-rate window needs ~40,960 source frames at 48 kHz.
    // Drain each bounded 8,192-frame group so the rendered 100 Hz cell is
    // based on real low-band PCM, never on a warm-up placeholder.
    for(int warmup=0;warmup<6;++warmup)produce(.25,true,true);
    auto lit=capture("geq31-open-spectrum.png");
    const auto nativeLit=captureWindows("live");
    check(lit.getWidth()==authoredW&&lit.getHeight()==openH,"expanded raster dimensions");
    const auto faceColour=lit.getPixelAt(1074,29);
    check(faceColour.getRed()<86&&faceColour.getGreen()<132&&faceColour.getBlue()<150&&
          faceColour.getBlue()>faceColour.getRed(),"Spectrum active button uses dark teal, not a pale overlay");
    unsigned metalBrightness=0;
    for(int y=-8;y<=8;++y)for(int x=-8;x<=8;++x)
        metalBrightness+=closed.getPixelAt(capPos.x+x,capPos.y+y).getRed();
    check(metalBrightness<17u*17u*65u,"original cap stays dark; shadow ink does not attenuate the PNG");
    check(colourNear(lit.getPixelAt(105,293),juce::Colour(0xff020303),3),"LCD substrate near black");
    check(colourNear(lit.getPixelAt(x1000,330),juce::Colours::black,2),"black frame remains opaque over computed LEDs");
    const auto step=[](float db){return juce::jlimit(0,12,juce::roundToInt((db+72.f)/6.f));};
    const auto measured1000=Probe::levels(editor)[17];
    const auto highStep=step(measured1000);
    std::cout<<"GEQ31 admitted fast blocks="<<fastBlocks<<" full blocks="<<fullBlocks
             <<" | accepted output="<<processor.acceptedLevelDb()
             <<" dB | actual 1kHz="<<measured1000<<" dBFS\n";
    check(highStep==10&&std::abs(measured1000+12.0412f)<.25f,
          "actual antiphase stereo 1 kHz lands on 1 kHz band at -12 dBFS");
    const auto sampleBand=[&](int band){
        const auto led=step(Probe::levels(editor)[std::size_t(band)]);
        const int sx=63+40*band,sy=base-led*pitch+4;
        return lit.getPixelAt(sx,sy);
    };
    const auto warm=sampleBand(7),mint=sampleBand(12),cyan=sampleBand(19),lavender=sampleBand(25);
    check(warm.getRed()>190&&warm.getGreen()>145&&warm.getBlue()<140,"vivid yellow band rendered");
    check(mint.getGreen()>185&&mint.getRed()<155,"vivid mint band rendered");
    check(cyan.getGreen()>140&&cyan.getBlue()>190,"vivid cyan band rendered");
    check(lavender.getBlue()>185&&lavender.getRed()>110,"vivid lavender band rendered");
    if(nativeLit.isValid()){
        const auto luma=[](juce::Colour c){
            return .2126*double(c.getRed())+.7152*double(c.getGreen())+.0722*double(c.getBlue());
        };
        const auto checkBrushedChassis=[&](const juce::Image& native,const juce::Image& software){
            const auto actual=[&](int x,int y){return luma(pixelAtNative(native,x,y));};
            const auto oracle=[&](int x,int y){return luma(software.getPixelAt(x,y));};
            double sum=0.,referenceSum=0.,grain=0.;
            int grains=0,plateSamples=0;
            const auto silver=pixelAtNative(native,520,30); // unobstructed metal above the fader bank
            const int lo=std::min({silver.getRed(),silver.getGreen(),silver.getBlue()});
            const int hi=std::max({silver.getRed(),silver.getGreen(),silver.getBlue()});
            check(lo>=140&&hi<=240&&hi-lo<=20,"Direct2D chassis is neutral brushed silver, not dark or washed out");
            for(int x=474;x<=626;x+=8){
                double column=0.;
                for(int y=35;y<=42;++y)column+=actual(x,y);
                column/=8.;
                for(int y=35;y<=42;++y){
                    const auto sample=actual(x,y);
                    sum+=sample;referenceSum+=oracle(x,y);++plateSamples;
                    // Within one unobstructed short column, remove the mean
                    // to isolate the fine grain rather than the chassis tone.
                    grain+=std::abs(sample-column);++grains;
                }
            }
            const double mean=sum/double(plateSamples),reference=referenceSum/double(plateSamples);
            const double grainRoughness=grain/double(grains);
            check(mean>=150.&&mean<=235.&&std::abs(mean-reference)<=22.,
                "Direct2D actual plate brightness agrees with the authored silver");
            check(grainRoughness>=.40&&grainRoughness<=14.,
                "Direct2D shows fine brushed texture, not flat paint or a harsh stripe");
            // The left/right metal margins cross the old 280px face boundary
            // without touching the LCD (starts at y286) or the fader SVG.
            const auto edgeRow=[&](const auto& image,int y){
                double value=0.;
                for(int x=7;x<=17;x+=2)value+=image(x,y)+image(1430-1-x,y);
                return value/12.;
            };
            double minRow=255.,maxRow=0.,worstDarkening=0.;
            for(int y=276;y<=283;++y){
                const auto row=edgeRow(actual,y);
                minRow=std::min(minRow,row);maxRow=std::max(maxRow,row);
                worstDarkening=std::max(worstDarkening,edgeRow(oracle,y)-row);
            }
            // The original brushed asset itself dips below 140 on some
            // rows. Flag added darkening against the same material row,
            // while still rejecting abrupt contrast across either renderer.
            check(worstDarkening<=8.&&maxRow-minRow<=22.,
                "Direct2D has no added dark seam at the drawer boundary");
            std::cout<<"Direct2D chassis silver sample="<<int(silver.getRed())<<','<<int(silver.getGreen())<<','
                     <<int(silver.getBlue())<<" mean="<<mean<<" software="<<reference
                     <<" grain="<<grainRoughness<<" seamWindow="<<minRow<<".."<<maxRow<<'\n';
        };
        checkBrushedChassis(nativeLit,lit);
        const auto countInk=[&](juce::Rectangle<int> box,const auto& match){
            int pixels=0;
            for(int y=box.getY();y<box.getBottom();++y)
                for(int x=box.getX();x<box.getRight();++x)
                    if(match(pixelAtNative(nativeLit,x,y)))++pixels;
            return pixels;
        };
        const int greenPower=countInk({1359,13,20,20},[](juce::Colour c){
            return c.getGreen()>120&&int(c.getGreen())>int(c.getRed())+35&&
                   int(c.getGreen())>int(c.getBlue())+8;
        });
        const int tealClose=countInk({1387,13,20,20},[](juce::Colour c){
            return c.getRed()<95&&c.getBlue()>45&&c.getBlue()<155&&
                   int(c.getBlue())>int(c.getRed())+14&&int(c.getGreen())>int(c.getRed())+7;
        });
        const int cyanKnob=countInk(Probe::level(editor).getBounds(),blue);
        check(greenPower>=8,"Direct2D active FX Power has visible green light");
        check(tealClose>=50,"Direct2D Close has a visible dark-teal hardware face");
        check(cyanKnob>=90,"Direct2D output knob has a bright cyan arc");
        std::cout<<"Direct2D ink: greenPower="<<greenPower<<" tealClose="<<tealClose<<" cyanKnob="<<cyanKnob<<'\n';
        const auto active=pixelAtNative(nativeLit,1074,29);
        check(active.getBlue()>active.getRed()&&active.getRed()<100,"Direct2D active Spectrum button retains dark teal");
        check(colourNear(pixelAtNative(nativeLit,105,293),juce::Colour(0xff020303),7),"Direct2D LCD remains near black");
        const auto winWarm=pixelAtNative(nativeLit,63+40*7,base-step(Probe::levels(editor)[7])*pitch+4);
        const auto winCyan=pixelAtNative(nativeLit,63+40*19,base-step(Probe::levels(editor)[19])*pitch+4);
        check(winWarm.getRed()>165&&winWarm.getGreen()>125&&winWarm.getBlue()<170,"Direct2D warm LED is saturated");
        check(winCyan.getGreen()>125&&winCyan.getBlue()>170,"Direct2D cyan LED is bright");
    }
    const auto glow=lit.getPixelAt(x1000-10,base-highStep*pitch+4);
    check(glow.getBlue()>28&&glow.getBlue()<110,"one-pixel shoulder visible without washing out black");
    for(int i=0;i<5;++i)produce(.0625,false,false);
    auto held=capture("geq31-peak-hold.png");
    const auto nativeHeld=captureWindows("held");
    const auto liveStep=step(Probe::levels(editor)[17]),holdStep=step(Probe::peaks(editor)[17]);
    check(liveStep==8&&holdStep==10,"peak remains above decayed live level");
    int litHeld=0;
    const auto start=base-holdStep*pitch;
    for(int y=start+2;y<start+pitch;++y)
        if(blue(held.getPixelAt(x1000,y)))++litHeld;
    check(start>=y0&&litHeld==7,"held LED occupies all seven pixels of one cell");
    check(colourNear(held.getPixelAt(x1000,start+1),juce::Colours::black,2),"held LED does not cross frame separator");
    check(colourNear(held.getPixelAt(x1000,start+pitch+4),juce::Colour(0xff101618),6),"gap above live bar retains unlit track");
    if(nativeHeld.isValid()){
        check(blue(pixelAtNative(nativeHeld,x1000,start+4)),"Direct2D holds a bright full-cell peak");
        check(colourNear(pixelAtNative(nativeHeld,x1000,start+1),juce::Colours::black,18),"Direct2D peak stays inside its dark grid boundary");
    }
    processor.setBandFromUi(17,-6.0f);control.setBandFromUi(17,-6.0f);
    produce(.1,false,false);
    check(fullBlocks>0&&processor.getLatencySamples()==0&&control.getLatencySamples()==0,
          "ordinary callback exercised; reported path latency is zero samples");
    for(const auto size:{50,75}){
        scale=size;host.apply(scale);
        check(host.getHeight()==openH*scale/100&&editor.getHeight()==openH,"S/M keeps same authored expanded geometry");
    }
    scale=100;host.apply(scale);
    Probe::toggle(editor).onClick();
    check(host.getHeight()==closedH&&!(processor.spectrumTap().epoch()&1u),"closing returns to 280px and disables audio tap");
    const auto reclosed=capture("geq31-reclosed.png");
    check(closed.getPixelAt(450,5)==reclosed.getPixelAt(450,5),"chassis remains unchanged after round trip");
    host.setVisible(false);
    host.removeFromDesktop();
    if(fail==0)std::cout<<"GEQ31 JUCE raster, four spectrum colours, full peak cell, fixed cap, S/M/L, real PCM and zero added audio delay PASS\n";
    return fail?1:0;
}
