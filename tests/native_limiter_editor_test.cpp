// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/LimiterProcessor.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include <cstdlib>
#include <iostream>
namespace armix::builtin_fx {
struct LimiterNativeEditorTestPeer {
    static void service(LimiterNativeEditor& editor,double now){editor.servicePresentation(now);}
    static bool hasVerticalRhythm(const LimiterNativeEditor& editor){
        const auto p=editor.panels();
        return p.deck.getY()-p.left.getBottom()==14&&p.readouts.getY()-p.right.getBottom()==14&&
               p.readouts.getX()==p.right.getX()&&p.status.getY()-p.readouts.getBottom()==8&&
               p.readouts.getX()-p.deck.getRight()==10&&p.left.getHeight()>=140;
    }
    static bool hasApprovedFigmaGeometry(const LimiterNativeEditor& e){
        const auto p=e.panels();
        return e.getWidth()==704&&e.getHeight()==467&&
            p.left==juce::Rectangle<int>{14,50,476,209}&&p.right==juce::Rectangle<int>{500,50,190,209}&&
            p.deck==juce::Rectangle<int>{14,273,476,150}&&p.readouts==juce::Rectangle<int>{500,273,190,150}&&
            e.captionBand()==juce::Rectangle<int>{0,8,704,24}&&
            e.preset.getBounds()==juce::Rectangle<int>{132,8,141,24}&&e.natural.getBounds()==juce::Rectangle<int>{465,8,56,24}&&
            e.reset.getBounds()==juce::Rectangle<int>{129,230,53,24}&&e.automatic.getBounds()==juce::Rectangle<int>{361,230,102,24}&&
            e.advanced.getBounds()==juce::Rectangle<int>{14,432,154,28};
    }
    static bool hasCentredRotorAndDotoReadouts(LimiterNativeEditor& e){
        if(e.rotorCapOffset!=0.f||e.rotorCapScale<1.18f||
           !e.lcdFont(13.f).getTypefaceName().containsIgnoreCase("Doto"))return false;
        for(auto& dial:e.dials){
            auto* value=dynamic_cast<juce::Label*>(dial.findChildWithID("limiter.lcd.value"));
            if(!value||!value->getFont().getTypefaceName().containsIgnoreCase("Doto"))return false;
        }
        return true;
    }
    static bool rotorCapIsOpaqueOnActualRender(LimiterNativeEditor& e){
        const auto centrePixel=[&](juce::Colour underlay) {
            juce::Image raster(juce::Image::RGB,80,80,true);
            juce::Graphics g(raster);g.fillAll(underlay);
            e.look.drawRotarySlider(g,0,0,80,80,.25f,
                float(juce::MathConstants<double>::pi*1.25),float(juce::MathConstants<double>::pi*2.75),e.dials[0]);
            return raster.getPixelAt(40,40);
        };
        const auto onRed=centrePixel(juce::Colours::red);
        const auto onGreen=centrePixel(juce::Colours::green);
        // Original cap raster stores alpha 254 at its centre; tolerate rounding of that one alpha step.
        return std::abs(int(onRed.getRed())-int(onGreen.getRed()))<=2&&
            std::abs(int(onRed.getGreen())-int(onGreen.getGreen()))<=2&&
            std::abs(int(onRed.getBlue())-int(onGreen.getBlue()))<=2&&onRed.getRed()<100;
    }
    static bool loudnessPalette(){
        using namespace armix::lms;
        const auto target=LimiterProcessor::targets[0].lufs;
        return target==-13.0f&&
            limiterDeliveryInk(-14,true,target,false)==limiterTargetGreen&&
            limiterDeliveryInk(-13,true,target,false)==limiterTargetGreen&&
            limiterDeliveryInk(-12,true,target,false)==limiterTargetGreen&&
            limiterDeliveryInk(-14.04,true,target,false)==limiterTargetGreen&&
            limiterDeliveryInk(-11.9,true,target,false)==limiterTargetRed&&
            limiterDeliveryInk(-14.1,true,target,false)==limiterTargetAmber&&
            limiterDeliveryInk(-18,true,target,false)==limiterDeepAmber&&
            limiterDeliveryInk(-8,true,target,false)==limiterDeepRed&&
            limiterDeliveryInk(-16,true,target,false)!=limiterTargetAmber&&
            limiterDeliveryInk(-10,true,target,false)!=limiterTargetRed&&
            limiterDeliveryInk(-17,true,-16,false)==limiterTargetGreen&&
            limiterDeliveryInk(-3,true,-1,true)==limiterTargetGreen&&
            limiterDeliveryInk(-1.1,true,-1,true)==limiterTargetAmber&&
            limiterDeliveryInk(-.99,true,-1,true)==limiterTargetRed&&
            limiterDeliveryInk(0,false,-1,true)==limiterNeutralInk;
    }
    static juce::Rectangle<int> lane(const LimiterNativeEditor& editor,unsigned index){
        const auto pane=editor.panels().right;
        using namespace armix::native_mixer::meter_art;
        return {pane.getX()+editor.ledX[index]+2,pane.getY()+editor.ledY,meterWidth,
                editor.meterRows*meterPitch};
    }
};
}
using namespace armix::builtin_fx;
namespace {
void check(bool ok,const char* reason){if(!ok){std::cerr<<reason<<'\n';std::exit(1);}}
template<class T>T& find(juce::Component& root,const char* id){
    auto* x=dynamic_cast<T*>(root.findChildWithID(id));check(x,"control is mounted");return *x;
}
bool eq(double a,double b){return std::abs(a-b)<1e-4;}
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    LimiterProcessor p;p.prepareToPlay(48000.,128);p.sealForRealtime();
    auto editor=armix::ui::createHostedAudioEditor(p);
    auto* native=dynamic_cast<LimiterNativeEditor*>(editor.get());check(native,"actual browser-free Limiter factory");
    check(LimiterNativeEditorTestPeer::loudnessPalette(),"profile colors distinguish loudness window and peak ceiling");
    check(LimiterNativeEditorTestPeer::hasCentredRotorAndDotoReadouts(*native),
          "larger rotor is coaxial with the arc and all editable readouts use the embedded Doto face");
    check(LimiterNativeEditorTestPeer::rotorCapIsOpaqueOnActualRender(*native),
          "the actual JUCE rotation paint does not let the underlay bleed through the cap centre");
    check(LimiterNativeEditorTestPeer::hasApprovedFigmaGeometry(*native),"native controls and panels match approved Figma frame at 704x467");
    int power=0;
    bool admitted=true;
    armix::ui::BuiltInFxBypass bypass=armix::ui::BuiltInFxBypass::none;
    const auto analysis=std::make_shared<LimiterProcessor::Analysis>();
    native->bindHost({[&]{return admitted;},[]{return true;},[&]{return bypass;},[&]{++power;},"Vocal",analysis,{}, {},
        [](const juce::String& id)->std::optional<LimiterProcessor::Settings>{
            if(id!="stored")return {};
            auto s=limiter::presets.front().settings;s.gainDb=12.f;s.ceilingDb=-15.f;
            s.style=limiter::Style::punch;return s;
        }});
    native->setHostVisible(true);
    auto& gain=find<juce::Slider>(*native,"limiter.gain");
    auto& ceiling=find<juce::Slider>(*native,"limiter.ceiling");
    auto& threshold=find<juce::Slider>(*native,"limiter.threshold");
    auto& release=find<juce::Slider>(*native,"limiter.release");
    auto& automatic=find<juce::TextButton>(*native,"limiter.auto");
    const auto original=p.accepted();
    auto& preset=find<juce::TextButton>(*native,"limiter.preset");
    const auto presetBefore=preset.getButtonText();
    gain.onDragStart();
    gain.setValue(6,juce::sendNotificationSync);gain.setValue(7,juce::sendNotificationSync);
    for(int i=0;i<4;++i){
        native->refreshHostState();
        check(gain.isEnabled()&&eq(gain.getValue(),7)&&preset.getButtonText()==presetBefore,
              "interleaved editor refresh cannot overwrite the user-owned knob or flash its preset");
    }
    gain.onDragEnd();
    check(p.pending()&&p.accepted()==original,"two drag edits coalesce but no optimistic accepted state");
    check(eq(gain.getValue(),7)&&preset.isEnabled()&&preset.getButtonText()==presetBefore,
          "release preserves the newest knob value without preset flicker");
    p.consumeRealtimeEdits();p.serviceControl();native->refreshHostState();
    check(p.pending()&&eq(p.accepted().settings.gainDb,6)&&eq(gain.getValue(),7)&&preset.getButtonText()==presetBefore,
          "first receipt updates engine, not the newer knob position");
    p.consumeRealtimeEdits();p.serviceControl();native->refreshHostState();
    check(!p.pending()&&eq(p.accepted().settings.gainDb,7)&&eq(gain.getValue(),7),"terminal callback accepted latest gain");
    ceiling.setValue(-3,juce::sendNotificationSync);p.consumeRealtimeEdits();p.serviceControl();
    threshold.setValue(-12,juce::sendNotificationSync);p.consumeRealtimeEdits();p.serviceControl();
    check(eq(p.accepted().settings.gainDb,9)&&eq(p.accepted().settings.ceilingDb,-3),
          "linked threshold alters gain and never moves the independent ceiling");
    if(p.accepted().settings.autoRelease){automatic.onClick();p.consumeRealtimeEdits();p.serviceControl();}
    juce::Thread::sleep(45);juce::Timer::callPendingTimersSynchronously();
    check(release.isEnabled(),"manual switch enables release");release.setValue(125,juce::sendNotificationSync);
    p.consumeRealtimeEdits();p.serviceControl();check(eq(p.accepted().settings.releaseMs,125),"manual release settles from actual processor");
    find<juce::TextButton>(*native,"limiter.advanced").onClick();
    check(native->chooseTarget(5),"custom delivery uses processor target table");
    find<juce::Slider>(*native,"limiter.target-lufs").setValue(-19,juce::sendNotificationSync);
    find<juce::Slider>(*native,"limiter.target-dbtp").setValue(-2.1,juce::sendNotificationSync);
    check(eq(p.target().lufs,-19)&&eq(p.target().dbtp,-2.1)&&eq(p.accepted().settings.ceilingDb,-3),
          "delivery targets are advisory, not limiter threshold writes");
    find<juce::TextButton>(*native,"limiter.output-lock").onClick();
    check(native->choosePreset(0),"factory preset accepted");
    p.consumeRealtimeEdits();p.serviceControl();
    check(eq(p.accepted().settings.gainDb,9)&&eq(p.accepted().settings.ceilingDb,-3),"preset lock preserves gain and ceiling");
    check(!native->chooseUserPreset("missing")&&native->chooseUserPreset("stored"),"user preset load needs an existing record");
    p.consumeRealtimeEdits();p.serviceControl();
    check(p.accepted().settings.style==limiter::Style::punch&&eq(p.accepted().settings.gainDb,9)&&
          eq(p.accepted().settings.ceilingDb,-3),"user preset uses accepted output lock");
    find<juce::TextButton>(*native,"limiter.analysis.reset").onClick();
    check(!p.pending(),"analysis reset does not queue parameter edits");
    auto& powerKey=find<juce::TextButton>(*native,"limiter.power");
    check(powerKey.getToggleState(),"active paint follows accepted state");
    powerKey.onClick();check(power==1,"power reaches existing host");
    find<juce::TextButton>(*native,"limiter.advanced").onClick();
    const auto snap=[&]{return native->createComponentSnapshot(native->getLocalBounds(),true,1.f);};
    const auto idle=snap();
    juce::AudioBuffer<float> pcm(2,128);juce::MidiBuffer midi;
    for(int block=0;block<40;++block){
        for(int ch=0;ch<2;++ch)for(int i=0;i<128;++i)pcm.setSample(ch,i,(ch==0?.50f:.018f)*std::sin(float(i+block*128)*.35f));
        p.processBlock(pcm,midi);
    }
    const auto now=juce::Time::getMillisecondCounterHiRes();
    LimiterNativeEditorTestPeer::service(*native,now);
    const auto face=snap();
    check(face.isValid()&&face.getWidth()==704,"actual native renderer");
    // Live meter packets and loudness analysis may change, but an untouched
    // dial (including the pointer pixels) stays visually identical.
    for(const auto* dial:{&gain,&threshold,&ceiling,&release}){
        const auto b=dial->getBounds();
        for(int y=b.getY();y<b.getBottom();++y)
            for(int x=b.getX();x<b.getRight();++x)
                check(face.getPixelAt(x,y)==idle.getPixelAt(x,y),"meter tick cannot alter an idle knob");
    }
    const auto litPixels=[&](const juce::Image& image,unsigned index){
        const auto bounds=LimiterNativeEditorTestPeer::lane(*native,index);
        check(!bounds.isEmpty()&&image.getBounds().contains(bounds),"meter lane is inside the actual native raster");
        int count=0;
        for(int y=bounds.getY();y<bounds.getBottom();++y)
            if(image.getPixelAt(bounds.getCentreX(),y)!=idle.getPixelAt(bounds.getCentreX(),y))++count;
        return count;
    };
    const auto inL=litPixels(face,0),inR=litPixels(face,1);
    const auto outL=litPixels(face,3),outR=litPixels(face,4);
    if(!(inL>inR&&inR>0&&outL>outR&&outR>0))
        std::cerr<<"Stereo lane pixels (IN L/R; OUT L/R): "<<inL<<'/'<<inR<<"; "<<outL<<'/'<<outR<<'\n';
    check(inL>inR&&inR>0&&outL>outR&&outR>0,
          "real stereo meter renders separate nonzero left and right levels");
    for(int i=0;i<96;++i){pcm.clear();p.processBlock(pcm,midi);}
    LimiterNativeEditorTestPeer::service(*native,now+50.);
    const auto held=snap();
    check(litPixels(held,0)>0&&litPixels(held,0)<inL&&
          litPixels(held,3)>0&&litPixels(held,3)<outL,
          "silence leaves a held LED after both live level bars fall");
    for(const auto width:{590,704,1000}){
        native->setSize(width,width==590?427:467);
        const auto bounds=native->getLocalBounds();
        check(LimiterNativeEditorTestPeer::hasVerticalRhythm(*native),"editor bands keep their breathing room");
        const auto& close=find<juce::Button>(*native,"limiter.close");
        const auto& footer=find<juce::Button>(*native,"limiter.advanced");
        const auto& reset=find<juce::Button>(*native,"limiter.analysis.reset");
        check(automatic.getY()==reset.getY()&&automatic.getHeight()==reset.getHeight()&&
              std::abs(automatic.getBounds().getCentreX()-release.getBounds().getCentreX())<=5&&automatic.getBottom()<release.getY(),
              "Auto Release aligns with Reset and sits directly above the Release knob");
        check(footer.getHeight()==28&&bounds.contains(footer.getBounds()),"footer is a full-height key");
        for(const auto* id:{"limiter.preset","limiter.save-as","limiter.more","limiter.natural","limiter.punch","limiter.smooth","limiter.power"}){
            const auto& key=find<juce::Button>(*native,id);
            check(key.getHeight()==24&&key.getY()==close.getY()&&bounds.contains(key.getBounds()),
                  "all caption keys match Close height and alignment");
        }
        for(const auto* dial:{&gain,&threshold,&ceiling,&release})
            check(bounds.contains(dial->getBounds())&&dial->getHeight()>=86,"control geometry survives compact layout");
        check(threshold.getBounds().getCentreX()-gain.getBounds().getCentreX()<=110,
              "wide layout preserves the compact horizontal knob pitch");
        for(unsigned i=0;i<4;++i){
            const auto a=LimiterNativeEditorTestPeer::lane(*native,i);
            const auto b=LimiterNativeEditorTestPeer::lane(*native,i+1);
            check(!a.intersects(b)&&b.getX()-a.getX()<=35,"five compact and distinct Mixer LED lanes");
        }
        check(!gain.getBounds().intersects(threshold.getBounds())&&
              !ceiling.getBounds().intersects(release.getBounds()),"rotary controls do not overlap");
    }
    native->setSize(704,467);
    if(argc==2){
        auto file=juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
        check(!file.exists()||file.deleteFile(),"remove stale raster");juce::FileOutputStream o(file);
        check(o.openedOk()&&juce::PNGImageFormat().writeImageToStream(face,o),"save native raster");
    }
    bypass=armix::ui::BuiltInFxBypass::insert;native->refreshHostState();
    check(!powerKey.getToggleState(),"bypass display follows accepted state, without another switch");
    const auto dim=native->createComponentSnapshot(native->getLocalBounds(),true,1.f);
    int greenPixels=0,amberPixels=0;
    const auto key=powerKey.getBounds();
    for(int y=key.getY();y<key.getBottom();++y)for(int x=key.getX();x<key.getRight();++x){
        const auto on=face.getPixelAt(x,y),off=dim.getPixelAt(x,y);
        if(on.getGreen()>200&&on.getRed()+30<on.getGreen()&&on.getBlue()+25<on.getGreen())++greenPixels;
        if(off.getRed()>215&&off.getRed()>off.getGreen()+35&&off.getGreen()>off.getBlue()+30)++amberPixels;
    }
    check(greenPixels>5&&amberPixels>5,"actual Limiter power raster distinguishes bright green and bypass amber");
    check(face.getPixelAt(437,4)==dim.getPixelAt(437,4)&&face.getPixelAt(200,90)!=dim.getPixelAt(200,90),
          "bypass only dims the body");
    gain.setValue(4,juce::sendNotificationSync);check(p.pending(),"edit queued before window closes");
    native->setHostVisible(false);editor.reset();p.consumeRealtimeEdits();p.serviceControl();
    auto reopened=armix::ui::createHostedAudioEditor(p);
    check(reopened&&eq(find<juce::Slider>(*reopened,"limiter.gain").getValue(),4),"real accepted ACK survives close/reopen");
    std::cout<<"PASS: native Limiter factory, coalesced controls, threshold, release, delivery, recall lock, close/reopen and bypass\n";
}
