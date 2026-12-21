// SPDX-License-Identifier: AGPL-3.0-only
// Reproduce the Win32 RPC/MIDL header order from the integrated mixer.
#include <juce_audio_processors/juce_audio_processors.h>
#pragma push_macro("small")
#undef small
#define small char
#include "../DynamicEqProcessor.h"
#pragma pop_macro("small")
#include "../../../src/NativeOwnedFloatingWindow.h"
#include <cstdio>
#include <cstring>
using namespace armix::builtin_fx;
using namespace armix::builtin_fx::dynamic_eq;
namespace armix::builtin_fx::dynamic_eq {
struct EditorQualification {
    static bool capture(Editor& e,const char* name,float scale=1.f){
        const auto dir=juce::File::getCurrentWorkingDirectory().getChildFile("dynamic-eq-evidence");
        if(!dir.createDirectory().wasOk())return false;
        const auto path=dir.getChildFile(name);
        if(path.existsAsFile()&&!path.deleteFile())return false;
        juce::FileOutputStream stream(path);
        if(!stream.openedOk())return false;
        const auto image=e.createComponentSnapshot(e.getLocalBounds(),true,scale);
        juce::PNGImageFormat png;
        return !image.isNull()&&png.writeImageToStream(image,stream)&&stream.getStatus().wasOk();
    }
    static bool run(Editor& e,Session& s){
        const auto fail=[](int line){std::fprintf(stderr,"Dynamic EQ editor regression failed at line %d\n",line);return false;};
        e.model_.open();
        // Validate actual shared painter pixels with explicit fixture levels.
        // These are visual test specimens only, never fabricated live telemetry.
        {
            using namespace armix::ui::meter;
            PortraitLedPainter painter;painter.prepare(30);
            LaneState state;state.update(-12,0,30);state.update(-30,10,30);
            LaneState full;full.update(0,0,30);
            LaneState idle;
            const auto render=[&](const LaneState& v){
                juce::Image im(juce::Image::RGB,10,420,true);
                {juce::Graphics g(im);g.fillAll(juce::Colour(0xff030b11));painter.paint(g,0,0,v);}
                return im;
            };
            const auto held=render(state),all=render(full),off=render(idle);
            const int top=420-state.markerRow(30)*pitch-cellHeight;
            const auto distance=[](juce::Colour a,juce::Colour b){
                return std::abs(int(a.getRed())-int(b.getRed()))+std::abs(int(a.getGreen())-int(b.getGreen()))+std::abs(int(a.getBlue())-int(b.getBlue()));
            };
            // Test every interior pixel row, including both ends of the LED.
            for(int y=top+1;y<top+cellHeight-1;++y){
                if(distance(held.getPixelAt(5,y),all.getPixelAt(5,y))>12||
                   distance(held.getPixelAt(5,y),off.getPixelAt(5,y))<60){
                    std::fprintf(stderr,"V51 hold pixel mismatch y=%d held=%08x full=%08x idle=%08x\n",y,
                        unsigned(held.getPixelAt(5,y).getARGB()),unsigned(all.getPixelAt(5,y).getARGB()),unsigned(off.getPixelAt(5,y).getARGB()));
                    return fail(__LINE__);
                }
            }
            if(distance(held.getPixelAt(5,top-2),off.getPixelAt(5,top-2))>12||
               distance(held.getPixelAt(5,top+cellHeight),off.getPixelAt(5,top+cellHeight))>12||
               distance(held.getPixelAt(5,410),all.getPixelAt(5,410))>12||
               held.getPixelAt(0,100)!=off.getPixelAt(0,100))return fail(__LINE__);
            const auto file=juce::File::getCurrentWorkingDirectory().getChildFile("dynamic-eq-evidence").getChildFile("v44-full-cell-peak.png");
            file.getParentDirectory().createDirectory();file.deleteFile();
            juce::FileOutputStream stream(file);juce::PNGImageFormat png;
            if(!stream.openedOk()||!png.writeImageToStream(held,stream))return fail(__LINE__);
        }
        // Pure, deterministic timing regression; no sleeps or fake telemetry.
        VisualTween motion;motion.retarget(1.f,100.,120.);
        if(!motion.advance(160.)||motion.value<=.5f||motion.value>=1.f)return fail(__LINE__);
        if(motion.advance(220.)||motion.value!=1.f)return fail(__LINE__);
        motion.retarget(0.f,220.,100.);motion.advance(270.);const auto mid=motion.value;
        motion.retarget(1.f,270.,90.);if(motion.value!=mid||motion.advance(360.)||motion.value!=1.f)return fail(__LINE__);
        auto click=[&](float x,float y,int count=1){
            e.pointerDown({x,y},juce::ModifierKeys{},count);e.pointerUp();
        };
        auto settle=[&](){
            std::array<float,128> l{},r{};
            // Let production timer be the sole telemetry consumer. Feed real
            // deterministic PCM; never substitute fabricated render curves.
            unsigned phase=0;
            for(int i=0;i<32;++i){
                for(std::size_t j=0;j<l.size();++j) {
                    const double t=double(phase++)/48000.;
                    l[j]=r[j]=float(.04*std::sin(2.*pi*770.*t)+.01*std::sin(2.*pi*3500.*t));
                }
                s.processStereo(l.data(),r.data(),l.size());e.timerCallback();
            }
            if(e.combined_.isEmpty()||e.staticCurve_.isEmpty()||e.pre_.isEmpty()||e.post_.isEmpty()||e.displaySpectrum_.count<300)return fail(__LINE__);
            return true;
        };
        // At first open, point coordinates must use prepared sample rate,
        // not an empty telemetry snapshot. Select restored 770 Hz band.
        const auto point=e.point(s.desired().bands[0]);
        if(point.x<400.f||point.x>550.f)return fail(__LINE__);
        click(point.x,point.y);if(e.model_.selected()!=0||e.motionSelected_!=0)return fail(__LINE__);
        if(!capture(e,"v41-selection-reveal-start.png"))return fail(__LINE__);
        e.tickMotion(e.motionNow()+150.);
        if(e.quickMotion_.value!=1.f||e.selectionMotion_.value!=1.f||!capture(e,"v41-selection-reveal-end.png"))return fail(__LINE__);
        click(218,393);if(!settle())return fail(__LINE__);if(s.desired().bands[0].enabled||!capture(e,"band-bypassed.png"))return fail(__LINE__);
        click(218,393);click(565,392);if(!settle())return fail(__LINE__);
        if(!s.desired().bands[0].enabled||!s.desired().bands[0].dynamicsEnabled||e.bandPaths_[0].isEmpty()||e.rangePaths_[0].isEmpty())return fail(__LINE__);
        if(!capture(e,"band-active.png")||!capture(e,"band-active-125.png",1.25f))return fail(__LINE__);
        // Observe the composed JUCE pixels, not the SVG or source alpha.
        // Disable only the emission gate for identical response/PCM data.
        const auto opticalGraph=[&](int gate){
            juce::Image im(juce::Image::RGB,960,560,true);
            juce::Graphics graphics(im);graphics.fillAll(juce::Colour(0xff172333));
            const auto old=e.hostPower_;e.hostPower_=gate;e.drawGraph(graphics);e.hostPower_=old;
            return im;
        };
        const auto lit=opticalGraph(0),unlit=opticalGraph(1);
        const auto anchor=e.point(s.desired().bands[0]);
        int warmHalo=0,maxWarming=0;
        for(int x=-25;x<-12;++x)for(int y=-24;y<2;++y){
            const auto r2=x*x+y*y;
            if(r2<19*19||r2>25*25)continue;
            const auto px=int(std::round(anchor.x))+x,py=int(std::round(anchor.y))+y;
            const auto a=lit.getPixelAt(px,py),b=unlit.getPixelAt(px,py);
            const int redAdded=int(a.getRed())-int(b.getRed());
            const int blueAdded=int(a.getBlue())-int(b.getBlue());
            // A warm halo superimposed on a blue graph need not become orange
            // in absolute RGB. Verify it adds sustained red-relative light.
            const int warming=redAdded-blueAdded;
            warmHalo+=redAdded>=6&&warming>=8;
            maxWarming=std::max(maxWarming,warming);
        }
        if(warmHalo<12){
            std::fprintf(stderr,"Dynamic EQ warm optical halo: %d matching pixels, max red-relative lift %d\n",warmHalo,maxWarming);
            return fail(__LINE__);
        }
        // Analyzer OFF retains EQ/PCM and must discard the visual envelope.
        for(int i=0;i<3;++i)click(485,535);
        if(e.analyzerMode_!=3||!e.pre_.isEmpty()||!e.post_.isEmpty()||e.displaySpectrum_.count!=0)return fail(__LINE__);
        if(!capture(e,"analyzer-off.png"))return fail(__LINE__);
        click(485,535);if(!settle()||e.analyzerMode_!=0)return fail(__LINE__);
        click(700,433);if(!e.model_.details()||!capture(e,"dynamics-details.png"))return fail(__LINE__);
        click(687,302);if(!e.detectorMenuOpen_||!capture(e,"v44-detector-open.png"))return fail(__LINE__);
        click(800,200);if(e.detectorMenuOpen_||e.model_.selected()!=0)return fail(__LINE__);
        click(687,302);e.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
        e.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        if(e.detectorMenuOpen_||!settle()||s.desired().bands[0].detector!=Detector::external)return fail(__LINE__);
        click(687,302);click(700,331);if(!settle()||s.desired().bands[0].detector!=Detector::internal)return fail(__LINE__);
        click(687,302);e.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));if(e.detectorMenuOpen_)return fail(__LINE__);
        // Frequency knob drag through the same hit route used by mouseDown.
        e.pointerDown({341,406},juce::ModifierKeys{},1);
        e.pointerDrag({341,386});e.pointerUp();if(!settle())return fail(__LINE__);
        if(s.desired().bands[0].frequency<=770.)return fail(__LINE__);
        e.model_.undo();if(!settle())return fail(__LINE__);if(s.desired().bands[0].frequency!=770.)return fail(__LINE__);
        // Premium feedback must not alter PCM or canonical values merely on hover.
        e.setHover({341,406});e.tickMotion(e.motionNow()+100.);
        if(s.desired().bands[0].frequency!=770.||e.hoverMotion_.value!=1.f||!capture(e,"v41-rotary-hover.png"))return fail(__LINE__);
        e.pointerDown({341,406},juce::ModifierKeys{},1);
        e.pointerDrag({341,386},true);
        if(s.desired().bands[0].frequency<=770.||!capture(e,"v41-rotary-drag.png"))return fail(__LINE__);
        e.pointerUp();if(!settle())return fail(__LINE__);
        const auto fine=s.desired().bands[0].frequency;
        if(fine<=770.||fine>=850.)return fail(__LINE__);
        click(341,406,2);if(!settle()||s.desired().bands[0].frequency!=Band{}.frequency||!capture(e,"v41-rotary-reset.png"))return fail(__LINE__);
        e.model_.undo();if(!settle()||s.desired().bands[0].frequency!=fine)return fail(__LINE__);
        // Pure placement regression at plot corners and the original 12.55 kHz
        // failure, with Details both open and closed. Actual pointer test follows.
        for(bool details:{false,true}){
            for(const auto pnt:{Editor::P{49.f,63.f},Editor::P{877.f,63.f},
                                Editor::P{49.f,483.f},Editor::P{877.f,483.f},
                                Editor::P{Editor::hzX(12550.),Editor::dbY(-.1)}}){
                std::array<Editor::R,bandCount> occupied{};
                occupied[0]=Editor::rect(pnt.x-19,pnt.y-19,38,38);
                const auto q=Editor::placeQuick(pnt,occupied,details);
                if(q.isEmpty()||!Editor::plot().contains(q.expanded(3.f))||
                   q.expanded(3.f).intersects(occupied[0])||
                   q.expanded(3.f).intersects(Editor::rect(183,357,560,120))||
                   (details&&q.expanded(3.f).intersects(Editor::rect(493,243,250,104))))return fail(__LINE__);
            }
        }
        // Far-right readout is collision-free; both quick controls are usable.
        click(Editor::hzX(12550.),Editor::dbY(-.1),2);if(!settle())return fail(__LINE__);
        const int high=e.model_.selected();if(high<0||high==0)return fail(__LINE__);
        e.tickMotion(e.motionNow()+160.);
        const auto readout=e.quickBounds();if(readout.isEmpty())return fail(__LINE__);
        for(std::size_t i=0;i<bandCount;++i)if(s.desired().bands[i].present){
            const auto d=e.point(s.desired().bands[i]);if(readout.expanded(3.f).intersects(Editor::rect(d.x-19,d.y-19,38,38)))return fail(__LINE__);
        }
        const auto power=e.quickPowerBounds().getCentre();click(power.x,power.y);
        if(!settle()||s.desired().bands[std::size_t(high)].enabled)return fail(__LINE__);
        click(power.x,power.y);if(!settle()||!s.desired().bands[std::size_t(high)].enabled)return fail(__LINE__);
        if(!capture(e,"v42-high-band-readout.png"))return fail(__LINE__);
        const auto audition=e.quickAuditionBounds().getCentre();
        if(e.quickAuditionBounds().isEmpty())return fail(__LINE__);
        e.pointerDown(audition,juce::ModifierKeys{},1);
        if(s.desired().monitor.solo!=high||!settle()||!capture(e,"v44-point-audition.png"))return fail(__LINE__);
        e.pointerUp();if(!settle()||s.desired().monitor.solo!=-1)return fail(__LINE__);
        e.pointerDown(audition,juce::ModifierKeys{},1);
        const auto priorHz=s.desired().bands[std::size_t(high)].frequency;
        e.pointerDrag({audition.x-12.f,audition.y});
        if(!settle()||s.desired().bands[std::size_t(high)].frequency>=priorHz||
           s.desired().monitor.solo!=high)return fail(__LINE__);
        e.focusLost(juce::Component::focusChangedDirectly);
        if(!settle()||s.desired().monitor.solo!=-1)return fail(__LINE__);
        e.model_.remove();if(!settle())return fail(__LINE__);e.model_.select(0);
        const auto pressPower=[&]{
            if(e.power_.isEnabled())e.power_.onClick();
        };
        if(e.power_.getComponentID()!="dynamic-eq.power"||
            e.power_.getBounds()!=juce::Rectangle<int>(892,15,24,24)||
            e.close_.getX()-e.power_.getRight()!=6||e.headerCommandAt({655.f,28.f})!=0||
            e.getComponentAt(e.power_.getBounds().getCentre())!=&e.power_||
            e.getComponentAt(e.close_.getBounds().getCentre())!=&e.close_||
            e.headerCommandAt({874.f,28.f})!=11)return fail(__LINE__);
        const auto saturatedPowerPixels=[&](bool green){
            const auto img=e.power_.createComponentSnapshot(e.power_.getLocalBounds());
            int total=0;
            for(int y=0;y<img.getHeight();++y)for(int x=0;x<img.getWidth();++x){
                const auto p=img.getPixelAt(x,y);
                if(green?p.getGreen()>p.getRed()+32&&p.getGreen()>p.getBlue()+32:
                   p.getRed()>165&&p.getRed()>p.getGreen()+24&&p.getGreen()>p.getBlue()+24)++total;
            }
            return total;
        };
        if(saturatedPowerPixels(true)<4)return fail(__LINE__);
        pressPower();if(!settle()||s.desired().enabled||!e.bypassed()||saturatedPowerPixels(false)<4||!capture(e,"v42-global-bypass.png"))return fail(__LINE__);
        std::array<float,128> l{},r{};l.fill(.125f);r.fill(-.125f);s.processStereo(l.data(),r.data(),l.size());
        for(std::size_t i=0;i<l.size();++i)if(std::abs(l[i]-.125f)>1.e-6f||std::abs(r[i]+.125f)>1.e-6f)return fail(__LINE__);
        pressPower();if(!settle()||!s.desired().enabled||e.bypassed())return fail(__LINE__);
        int host=0,calls=0;
        e.bindHostPower([&](bool b){++calls;host=b?1:0;return true;},[&]{return host;});
        pressPower();if(!e.bypassed()||host!=1||!s.desired().enabled||calls!=1)return fail(__LINE__);
        pressPower();if(e.bypassed()||host!=0||calls!=2)return fail(__LINE__);
        host=2;e.timerCallback();pressPower();if(!e.bypassed()||calls!=2)return fail(__LINE__);
        e.bindHostPower({},{});if(e.bypassed())return fail(__LINE__);
        const auto before=e.model_.program();
        click(500,28);if(!e.presetMenuOpen_||(!capture(e,"v42-preset-open.png")||!capture(e,"v42-preset-open-125.png",1.25f)))return fail(__LINE__);
        pressPower();if(e.presetMenuOpen_||e.bypassed())return fail(__LINE__);
        click(500,28);
        click(800,200);if(e.presetMenuOpen_||e.model_.selected()!=0)return fail(__LINE__);
        click(500,28);e.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));if(e.presetMenuOpen_)return fail(__LINE__);
        click(500,28);click(500,85);if(e.presetMenuOpen_||!settle()||e.currentPreset()!=1)return fail(__LINE__);
        e.model_.undo();if(!settle())return fail(__LINE__);e.model_.select(0);
        if(!Editor::sameBand(e.model_.program()[0],before[0])||e.currentPreset()!=-1)return fail(__LINE__);
        if(e.close_.getComponentID()!="dynamic-eq.close"||e.close_.getBounds()!=juce::Rectangle<int>(922,15,24,24))return fail(__LINE__);
        const auto solo=Editor::soloButtonBounds(),details=Editor::detailsButtonBounds();
        const auto bandPower=Editor::bandPowerBounds();
        if(bandPower!=Editor::rect(207,382,22,22)||solo!=Editor::rect(235,382,22,22)||
           details!=Editor::rect(681,419,48,26)||solo.intersects(details)||
           solo.getY()!=bandPower.getY()||solo.getWidth()!=bandPower.getWidth()||
           solo.getHeight()!=bandPower.getHeight()||solo.getX()-bandPower.getRight()!=6.f||
           !Editor::rect(183,357,560,120).contains(solo))return fail(__LINE__);
        for(int k=0;k<5;++k)if(solo.intersects(Editor::knobValueRect(k))||
            details.intersects(Editor::knobRect(k).expanded(4,2)))return fail(__LINE__);
        const bool wasEnabled=s.desired().bands[0].enabled;
        click(276,456);click(718,460);click(267,393);
        if(!settle()||s.desired().monitor.solo!=-1||s.desired().bands[0].enabled!=wasEnabled)return fail(__LINE__);
        click(bandPower.getCentreX(),bandPower.getCentreY());
        if(!settle()||s.desired().bands[0].enabled==wasEnabled)return fail(__LINE__);
        click(bandPower.getCentreX(),bandPower.getCentreY());
        if(!settle()||s.desired().bands[0].enabled!=wasEnabled)return fail(__LINE__);
        click(solo.getCentreX(),solo.getCentreY());
        if(!settle()||s.desired().monitor.solo!=0||!capture(e,"v45-inspector-solo.png"))return fail(__LINE__);
        click(solo.getCentreX(),solo.getCentreY());
        if(!settle()||s.desired().monitor.solo!=-1)return fail(__LINE__);
        click(solo.getCentreX(),solo.getCentreY());click(708,28);if(!settle())return fail(__LINE__);
        if(s.desired().monitor.solo!=0||!s.desired().monitor.delta)return fail(__LINE__);
        e.model_.close();if(!settle())return fail(__LINE__);
        return s.quiescent()&&s.desired().monitor.solo==-1&&!s.desired().monitor.delta;
    }
};
}
int main(){
    juce::ScopedJuceInitialiser_GUI gui;
    DynamicEqProcessor p;p.prepareToPlay(48000.,128);
    if(!p.isReady()||p.getLatencySamples()!=0)return 1;
    ProgramState v;v.bands[0].present=v.bands[0].enabled=true;v.bands[0].frequency=770.;v.bands[0].gain=6.;
    const auto wire=StateCodec::encode(v);if(!p.restoreUnpublishedState(wire.data(),int(wire.size())))return 2;
    p.sealForRealtime();
    juce::AudioBuffer<float> pcm(2,128);juce::MidiBuffer midi;
    double in=0.,out=0.;unsigned index=0;
    for(int block=0;block<300;++block){
        for(int j=0;j<128;++j){const float x=float(.05*std::sin(2.*pi*770.*index++/48000.));
            pcm.setSample(0,j,x);pcm.setSample(1,j,x);if(block>=250)in+=double(x)*x;}
        p.processBlock(pcm,midi);
        if(block>=250)for(int j=0;j<128;++j){const double x=pcm.getSample(0,j);out+=x*x;}
    }
    if(std::abs(10.*std::log10(out/in)-6.)>.15)return 3;
    juce::MemoryBlock state;p.getStateInformation(state);
    if(state.getSize()!=wire.size()||std::memcmp(state.getData(),wire.data(),wire.size())!=0)return 4;
    for(int i=0;i<3;++i){
        auto editor=armix::ui::createHostedAudioEditor(p);
        if(!editor||editor->getWidth()!=960||editor->getHeight()!=560)return 5;
        auto* panel=dynamic_cast<Editor*>(editor->getChildComponent(0));
        if(!panel||!panel->artworkReady())return 6;
        if(i==0&&!EditorQualification::run(*panel,p.session()))return 9;
        const auto image=editor->createComponentSnapshot(editor->getLocalBounds());
        if(image.isNull()||image.getWidth()!=960||image.getHeight()!=560)return 7;
        editor.reset();if(p.getActiveEditor()!=nullptr)return 10;
    }
    DynamicEqProcessor restored;restored.prepareToPlay(96000.,128);
    if(!restored.restoreUnpublishedState(state.getData(),int(state.getSize())))return 8;
    std::puts("Dynamic EQ native adapter: PCM, zero PDC, state, resource decode, offscreen render, reopen PASS");
}
