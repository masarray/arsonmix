// SPDX-License-Identifier: AGPL-3.0-only
#include "MixerHardwareArtwork.h"
#include "../src/EmbeddedInterLookAndFeel.h"
#include "NativePanelLook.h"
#include "MixerRibbonGeometry.h"
#include "NativeMatrixPlacement.h"
#include <iostream>
#include <cmath>
#include <cstdlib>
using namespace armix::native_mixer;
static void require(bool condition,const char* message) {
    if(!condition){std::cerr<<message<<"\n";std::exit(1);}
}
int runFaderPanelProbe(int argc,char** argv);
int runWirePanelProbe(int argc,char** argv);
int runBankProbe(int argc,char** argv);
int main(int argc,char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    armix::ui::EmbeddedInterLookAndFeel typography;
    typography.install();
    require(armix::ui::EmbeddedInterLookAndFeel::font(10.f).getTypefacePtr()->getName().containsIgnoreCase("Inter"),
            "native raster fixture uses packaged Inter, not the host system face");
    if(argc>2&&juce::String::fromUTF8(argv[1])=="--fader")return runFaderPanelProbe(argc-1,argv+1);
    if(argc>2&&juce::String::fromUTF8(argv[1])=="--wire")return runWirePanelProbe(argc-1,argv+1);
    if(argc>2&&juce::String::fromUTF8(argv[1])=="--bank")return runBankProbe(argc-1,argv+1);
    try {
        const juce::Rectangle<int> desktop(8,46,1560,840);
        const auto centred=matrixPlacement(desktop);
        require(centred.getCentre()==desktop.getCentre(),"Matrix opens centred by default");
        require(matrixPlacement(desktop,{80,42})==centred.translated(80,42),"Matrix follows titlebar drag");
        const auto offscreen=matrixPlacement(desktop,{-10000,10000});
        require(offscreen.getX()==desktop.getX()&&offscreen.getBottom()==desktop.getBottom(),
                "Matrix keeps its header and Close inside the mixer");
        const juce::Rectangle<int> compact(8,46,690,400);
        require(matrixPlacement(compact,{80,42})==compact,"Matrix reflows to the available pane");
        NativeSvgMenuLook clickMenu(NativeSvgMenuLook::Face::contextSingle);
        NativeSvgMenuLook rackMenu(NativeSvgMenuLook::Face::contextRack);
        int menuWidth=0,menuHeight=0;
        clickMenu.getIdealPopupMenuItemSize("MIDI Learn...",false,48,menuWidth,menuHeight);
        require(menuWidth+2*clickMenu.getPopupMenuBorderSize()==148&&menuHeight==29,
                "Single-action menu keeps 148 x 37 logical shell without row double scaling");
        rackMenu.getIdealPopupMenuItemSize("Add FX...",false,48,menuWidth,menuHeight);
        require(menuWidth+2*rackMenu.getPopupMenuBorderSize()==184&&menuHeight==29,
                "Rack context menu uses same row with a wider base");
        rackMenu.getIdealPopupMenuItemSize("Move to the assigned lead vocal processing group rack",false,48,menuWidth,menuHeight);
        require(menuWidth+2*rackMenu.getPopupMenuBorderSize()>184&&menuHeight==29,
                "Long context captions expand horizontally rather than adding a second scale");
        // Exercise the painter used by both native context-menu peers. A
        // composited peer must leave corners clear; the opaque fallback must
        // paint them graphite, never expose JUCE's default white background.
        const bool canComposite=juce::Desktop::canUseSemiTransparentWindows();
        for(auto* menuLook:{&clickMenu,&rackMenu}){
            const auto peerColour=menuLook->findColour(juce::PopupMenu::backgroundColourId);
            require(peerColour.isOpaque()!=canComposite,"Context popup peer opacity follows desktop capability");
            juce::Image face(juce::Image::ARGB,184,37,true);
            juce::Graphics faceGraphics(face);
            menuLook->drawPopupMenuBackground(faceGraphics,184,37);
            const auto graphite=juce::Colour(0xff171f24);
            require(face.getPixelAt(0,0)==(canComposite?juce::Colours::transparentBlack:graphite),
                    "Context menu corner is transparent or graphite, never white");
            require(face.getPixelAt(92,18)==graphite,"Context menu body stays opaque graphite");
            const juce::Rectangle<int> rowBounds(4,4,176,29);
            auto paintRow=[&](bool active,bool highlighted){
                menuLook->drawPopupMenuItem(faceGraphics,rowBounds,false,active,highlighted,false,false,
                    {},{},nullptr,nullptr);
            };
            paintRow(false,true);
            require(face.getPixelAt(92,18)==graphite,"Disabled context item does not light up");
            paintRow(true,true);
            const auto highlighted=face.getPixelAt(92,18);
            require(highlighted==juce::Colour(0xff27434f)||highlighted==juce::Colour(0xff203943),
                    "Active context item uses the shared hover or press face");
        }
        HardwareArtwork assets;
        const auto keys=juce::ImageFileFormat::loadFrom(NativeMixerArtworkBinary::keys_png,NativeMixerArtworkBinary::keys_pngSize);
        const auto pfl=juce::ImageFileFormat::loadFrom(NativeMixerArtworkBinary::pfl_png,NativeMixerArtworkBinary::pfl_pngSize);
        struct Case{KeyKind kind;KeyFace face;int col,row;bool pfl;};
        const std::array<Case,10> cases{{
            {KeyKind::tap,KeyFace::pre,0,0,false},{KeyKind::tap,KeyFace::idle,1,0,false},
            {KeyKind::tap,KeyFace::post,2,0,false},{KeyKind::tap,KeyFace::mixed,3,0,false},
            {KeyKind::mute,KeyFace::off,0,1,false},{KeyKind::mute,KeyFace::on,1,1,false},
            {KeyKind::solo,KeyFace::off,0,2,false},{KeyKind::solo,KeyFace::on,1,2,false},
            {KeyKind::pfl,KeyFace::off,0,0,true},{KeyKind::pfl,KeyFace::on,1,0,true}
        }};
        for(const auto& c:cases){
            const auto& image=assets.face(c.kind,c.face);
            const auto& atlas=c.pfl?pfl:keys;
            require(image.getWidth()==57&&image.getHeight()==30,"wrong cell dimensions");
            for(int y=0;y<30;++y)for(int x=0;x<57;++x)
                require(image.getPixelAt(x,y)==atlas.getPixelAt(c.col*57+x,c.row*30+y),"source cell pixel mismatch");
        }
        require(!cell(KeyKind::mute,KeyFace::post)&&!cell(KeyKind::tap,KeyFace::on),"invalid state allowed");
        auto b=keyFaceBounds({0,0,keyWidth,keyHeight});
        require(std::abs(b.w-keyWidth)<0.0001f&&std::abs(b.h-keyWidth*30/57)<0.0001f,"measured key scale drift");
        HardwareKey mute(assets,KeyKind::mute,"Mute");
        int intents=0;
        mute.onClick=[&]{++intents;};
        mute.setBounds(0,0,44,29);
        require(mute.acceptedFace()==KeyFace::off,"unexpected initial face");
        // Accepted projection changes face without emitting a command.
        require(mute.setAcceptedFace(KeyFace::on)&&mute.getToggleState()&&intents==0,"readback emitted intent");
        require(!mute.setAcceptedFace(KeyFace::mixed)&&mute.acceptedFace()==KeyFace::on,"invalid readback changed face");
        mute.setIntentAvailable(false);
        require(!mute.isEnabled()&&mute.acceptedFace()==KeyFace::on,"availability changed accepted state");
        mute.setIntentAvailable(true);
        // Repeated readback never mutates immutable artwork or emits command.
        for(int i=0;i<1000;++i)require(mute.setAcceptedFace(i%2?KeyFace::on:KeyFace::off),"readback rejected");
        require(intents==0,"feedback loop");
        juce::Image render(juce::Image::ARGB,460,405,true);
        juce::Graphics g(render);
        g.fillAll(juce::Colour(0xff292c2f));
        for(size_t i=0;i<cases.size();++i){
            auto c=cases[i];
            HardwareArtwork::drawImage(g,assets.face(c.kind,c.face),
                {16.0f+84.0f*static_cast<float>(i%5),16.0f+48.0f*static_cast<float>(i/5),57,30});
        }
        HardwareArtwork::drawImage(g,assets.gainKnob(),{16,132,58,58});
        require(assets.panCap().getWidth()==panCapWidth&&assets.panCap().getHeight()==panCapHeight,
                "PAN cap preserves original 1:1 source pixel dimensions");
        const auto opticalBodyY=panCapOffsetY-panCapHeight*.5f+panCapBodyCentreY;
        require(std::abs(opticalBodyY-(-3.f))<.001f,
                "PAN optical body centre is 3 px above the track, excluding cast shadow");
        HardwareArtwork::drawImage(g,assets.panCap(),{100,132,panCapWidth,panCapHeight});
        HardwareArtwork::drawImage(g,assets.cap(false),{142,132,27,54});
        HardwareArtwork::drawImage(g,assets.cap(true),{190,132,27,54});
        assets.drawRail(g,false,{245,132,24,24});
        assets.drawRail(g,true,{285,132,24,24});
        for(size_t i=0;i<3;++i){
            const auto kind=std::array{KeyKind::mute,KeyKind::solo,KeyKind::pfl}[i];
            assets.drawKey(g,kind,KeyFace::off,{16+keyX[i],230,keyWidth,keyHeight});
        }
        // Compare production JUCE raster states on the same black glass.
        // Use a deterministic software image; no screenshot or display/DPI claim.
        NativePanelLook chrome;
        juce::TextButton ribbonKey("I/O");
        ribbonKey.setSize(60,26);
        panelRibbonGlass(ribbonKey);
        const auto paintRibbon=[&](bool enabled,bool selected,bool over,bool down,bool focus=false){
            juce::Image surface(juce::Image::ARGB,60,26,true,juce::SoftwareImageType{});
            {
                juce::Graphics painter(surface);
                armix::ribbon_glass::drawBand(painter,surface.getBounds());
                ribbonKey.setEnabled(enabled);
                ribbonKey.setToggleState(selected,juce::dontSendNotification);
                if(focus) armix::ribbon_glass::drawKey(painter,surface.getBounds().toFloat().reduced(2.f),enabled,selected,over,down,true);
                else chrome.drawButtonBackground(painter,ribbonKey,juce::Colours::grey,over,down);
            }
            return surface;
        };
        const auto idle=paintRibbon(true,false,false,false),hover=paintRibbon(true,false,true,false);
        const auto pressed=paintRibbon(true,false,true,true),selected=paintRibbon(true,true,false,false);
        const auto focus=paintRibbon(true,false,false,false,true),disabled=paintRibbon(false,false,false,false);
        const auto disabledPressed=paintRibbon(false,false,true,true,true);
        const auto brighter=[](const juce::Image& a,const juce::Image& b,int x,int y){return a.getPixelAt(x,y).getBlue()>b.getPixelAt(x,y).getBlue();};
        require(idle.getPixelAt(30,13).getBlue()<38,"idle glass is not transparent/dark");
        require(brighter(hover,idle,30,13)&&brighter(pressed,hover,30,13),"hover and internally lit press must be distinct");
        require(brighter(selected,idle,30,21),"persistent selected rail missing");
        require(brighter(focus,hover,30,13)&&brighter(pressed,focus,30,13),
                "focus is a clear steady light, distinct from hover and press");
        require(focus.getPixelAt(30,1)==idle.getPixelAt(30,1)&&
                focus.getPixelAt(1,13)==idle.getPixelAt(1,13)&&
                focus.getPixelAt(30,24)==idle.getPixelAt(30,24),
                "focus must not paint an outline outside the optical face");
        for(int y=0;y<26;++y)for(int x=0;x<60;++x)
            require(disabled.getPixelAt(x,y)==disabledPressed.getPixelAt(x,y),"disabled key responded to pointer");
        const std::array ribbonStates{idle,hover,selected,pressed,focus,disabled};
        for(std::size_t i=0;i<ribbonStates.size();++i)
            g.drawImageAt(ribbonStates[i],16+static_cast<int>(i)*69,276);
        juce::TextButton softKey("Scan VST3");
        softKey.setSize(120,28);panelSilicone(softKey);panelPrimary(softKey);
        const auto paintSoft=[&](bool enabled,bool active,bool over,bool down){
            juce::Image pixels(juce::Image::ARGB,120,28,true,juce::SoftwareImageType{});
            juce::Graphics painter(pixels);
            softKey.setEnabled(enabled);softKey.setToggleState(active,juce::dontSendNotification);
            chrome.drawButtonBackground(painter,softKey,juce::Colours::grey,over,down);
            return pixels;
        };
        const auto softIdle=paintSoft(true,false,false,false);
        const auto softHover=paintSoft(true,false,true,false);
        const auto softDown=paintSoft(true,false,true,true);
        const auto softOn=paintSoft(true,true,false,false);
        const auto softDisabled=paintSoft(false,true,false,false);
        const auto softDisabledDown=paintSoft(false,true,true,true);
        const auto center=[](const auto& img){return img.getPixelAt(60,14);};
        const auto turquoise=[&](const auto& img){const auto c=center(img);return int(c.getGreen())-int(c.getRed());};
        require(std::abs(turquoise(softIdle))<9&&std::abs(turquoise(softHover))<9
                &&center(softHover).getRed()>center(softIdle).getRed(), "idle and hover must not emit LED colour");
        require(turquoise(softDown)>turquoise(softOn)&&turquoise(softOn)>35
                &&center(paintSoft(true,false,false,false))==center(softIdle),"momentary press/latching readback distinction");
        require(NativePanelLook::siliconePaint(true,false,false,true).travel==2.f
                && NativePanelLook::siliconePaint(true,false,false,false).travel==1.f,"rubber face travel");
        for(int y=0;y<28;++y)for(int x=0;x<120;++x)
            require(softDisabled.getPixelAt(x,y)==softDisabledDown.getPixelAt(x,y),"disabled silicone emits light");
        const auto softStates=std::array{softIdle,softHover,softDown,softOn,softDisabled};
        for(std::size_t i=0;i<softStates.size();++i){
            auto labeled=softStates[i].createCopy();
            juce::Graphics painter(labeled);
            softKey.setEnabled(i!=4);softKey.setToggleState(i==3,juce::dontSendNotification);
            chrome.drawButtonText(painter,softKey,i==1,i==2);
            g.drawImageAt(labeled,16+static_cast<int>(i%3)*140,324+static_cast<int>(i/3)*37);
        }
        if(argc>1){
            auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));
            require(file.getParentDirectory().createDirectory().wasOk(),"output directory");
            require(!file.exists()||file.deleteFile(),"stale PNG");
            juce::FileOutputStream stream(file);
            require(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(render,stream),"PNG output failed");
        }
        std::cout<<"PASS: 10 source cells pixel exact, state/readback isolation, native PNG and SVG rendering; glass key state raster\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
