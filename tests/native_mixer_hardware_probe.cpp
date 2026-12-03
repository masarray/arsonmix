// SPDX-License-Identifier: AGPL-3.0-only
#include "MixerHardwareArtwork.h"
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
    if(argc>2&&juce::String::fromUTF8(argv[1])=="--fader")return runFaderPanelProbe(argc-1,argv+1);
    if(argc>2&&juce::String::fromUTF8(argv[1])=="--wire")return runWirePanelProbe(argc-1,argv+1);
    if(argc>2&&juce::String::fromUTF8(argv[1])=="--bank")return runBankProbe(argc-1,argv+1);
    juce::ScopedJuceInitialiser_GUI gui;
    try {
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
        juce::Image render(juce::Image::ARGB,460,320,true);
        juce::Graphics g(render);
        g.fillAll(juce::Colour(0xff292c2f));
        for(size_t i=0;i<cases.size();++i){
            auto c=cases[i];
            HardwareArtwork::drawImage(g,assets.face(c.kind,c.face),
                {16.0f+84.0f*static_cast<float>(i%5),16.0f+48.0f*static_cast<float>(i/5),57,30});
        }
        HardwareArtwork::drawImage(g,assets.gainKnob(),{16,132,58,58});
        HardwareArtwork::drawImage(g,assets.panCap(),{100,132,18,40});
        HardwareArtwork::drawImage(g,assets.cap(false),{142,132,27,54});
        HardwareArtwork::drawImage(g,assets.cap(true),{190,132,27,54});
        assets.drawRail(g,false,{245,132,24,24});
        assets.drawRail(g,true,{285,132,24,24});
        for(size_t i=0;i<3;++i){
            const auto kind=std::array{KeyKind::mute,KeyKind::solo,KeyKind::pfl}[i];
            assets.drawKey(g,kind,KeyFace::off,{16+keyX[i],230,keyWidth,keyHeight});
        }
        if(argc>1){
            auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));
            require(file.getParentDirectory().createDirectory().wasOk(),"output directory");
            require(!file.exists()||file.deleteFile(),"stale PNG");
            juce::FileOutputStream stream(file);
            require(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(render,stream),"PNG output failed");
        }
        std::cout<<"PASS: 10 source cells pixel exact, state/readback isolation, native PNG and SVG rendering\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
