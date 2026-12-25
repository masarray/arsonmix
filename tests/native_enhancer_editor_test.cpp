// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/EnhancerProcessor.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include "../src/NativeFxFaceplateWindow.h"
#include <cstdlib>
#include <iostream>
using namespace armix::builtin_fx;
namespace {
void check(bool v,const char* reason){if(!v){std::cerr<<reason<<'\n';std::exit(1);}}
template<class T>T* control(juce::Component& c,const char* name){
    auto* found=dynamic_cast<T*>(c.findChildWithID(name));check(found,"Enhancer control exists");return found;
}
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    EnhancerProcessor legacy;legacy.prepareToPlay(48000.,128);
    auto legacyView=armix::ui::createHostedAudioEditor(legacy);
    check(legacy.getName()=="Enhancer"&&dynamic_cast<LegacyEnhancerNativeEditor*>(legacyView.get()),"V1 keeps its original editor");
    auto* legacyNative=static_cast<LegacyEnhancerNativeEditor*>(legacyView.get());
    legacyNative->bindHost({[]{return true;},{},[]{return armix::ui::BuiltInFxBypass::none;},[]{}});
    if(argc==2){
        auto image=legacyView->createComponentSnapshot(legacyView->getLocalBounds(),true,1.f);
        auto file=juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]).getSiblingFile("enhancer-native-v1.png");
        check(!file.exists()||file.deleteFile(),"remove stale legacy evidence");
        juce::FileOutputStream out(file);check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,out),"legacy raster evidence");
    }
    legacyView.reset();
    for(const auto& preset:enhancer::v2Presets)
        check(preset.params.valid()&&preset.params.amount>0.f&&preset.id!="neutral","V2 factory catalog contains only actionable musical settings");
    check(enhancer::v2Presets.size()==24&&enhancer::presets[0].id=="neutral","V2 catalog expanded without altering legacy V1 presets");
    EnhancerV2Processor p;p.prepareToPlay(48000.,128);
    check(p.isReady()&&p.hasEditor(),"registered native processor factory");
    auto owned=armix::ui::createHostedAudioEditor(p);
    auto* view=dynamic_cast<EnhancerNativeEditor*>(owned.get());
    check(view&&p.getName()=="Enhancer V2"&&!view->isOpaque(),"separate transparent V2 editor factory");
    const auto cold=EnhancerNativeEditor::tubeFrame(0.f),hot=EnhancerNativeEditor::tubeFrame(1.f);
    check(cold.isValid()&&cold.getBounds()==hot.getBounds(),"one tube photograph geometry");
    int lightChanged=0;
    for(int y=0;y<hot.getHeight();++y)for(int x=0;x<hot.getWidth();++x){
        const auto a=cold.getPixelAt(x,y),b=hot.getPixelAt(x,y);
        check(a.getAlpha()==b.getAlpha(),"heater does not change the physical alpha silhouette");
        if(b.getRed()>a.getRed()+25)++lightChanged;
    }
    check(lightChanged>100,"heater changes filament brightness");
    EnhancerNativeEditor::Reply pending;
    int sent=0,power=0;
    armix::ui::BuiltInFxBypass bypass=armix::ui::BuiltInFxBypass::none;
    view->bindHost({[]{return true;},[&](auto values,std::uint64_t base,auto done){
        if(!p.queue({p.epoch(),base+1,values}))return false;
        ++sent;pending=std::move(done);return true;
    },[&]{return bypass;},[&]{++power;}});
    auto* amount=control<juce::Slider>(*view,"amount");
    auto* trim=control<juce::Slider>(*view,"trimDb");
    auto* lcd=control<juce::Label>(*view,"amount.lcd");
    check(lcd&&lcd->getFont().getTypefaceName().containsIgnoreCase("Doto"),
          "embedded Doto luminous numeric display");
    armix::ui::meter::LaneState lane;
    check(lane.observe(true,-12.f,100.,14)&&lane.peak==11,"shared meter starts on hot input");
    lane.observe(true,-48.f,100.+armix::ui::meter::holdMs-1.,14);
    check(lane.lit==3&&lane.peak==11&&lane.markerRow(14)==11,"whole peak LED remains while live input falls");
    lane.observe(true,-48.f,100.+armix::ui::meter::holdMs+armix::ui::meter::releaseStepMs+1.,14);
    check(lane.peak==10,"shared peak LED releases by one step");
    // Exercise the real shared painter, not a hand-authored raster.
    armix::ui::meter::PortraitLedPainter painter;
    painter.prepare(20,true,true);
    juce::Image ramp(juce::Image::RGB,10,280,true,juce::SoftwareImageType{});
    armix::ui::meter::LaneState full;full.lit=20;
    {juce::Graphics g(ramp);g.fillAll(juce::Colours::black);painter.paint(g,0,0,full);}
    for(int y=0;y<280;y+=14)check(ramp.getPixelAt(4,y)==juce::Colours::black,"meter uses opaque black cell separators");
    juce::Image dark(juce::Image::RGB,20,560,true,juce::SoftwareImageType{});
    {juce::Graphics g(dark);g.fillAll(juce::Colours::black);g.addTransform(juce::AffineTransform::scale(2.f));painter.paint(g,0,0,{});}
    for(int i=0;i<20;++i){
        check(dark.getPixelAt(4,i*28+12)==juce::Colours::black&&dark.getPixelAt(15,i*28+12)==juce::Colours::black,
              "unlit cell vertical borders remain solid black at 2x");
        check(dark.getPixelAt(10,i*28+1)==juce::Colours::black&&dark.getPixelAt(10,i*28+12)==juce::Colour(0xff0a1015),
              "unlit LED is a dark LCD aperture with no grey highlight");
    }
    const auto low=ramp.getPixelAt(4,275),mid=ramp.getPixelAt(4,100),high=ramp.getPixelAt(4,8);
    check(low.getGreen()>low.getRed()&&mid.getRed()>low.getRed()&&high.getRed()>high.getGreen(),"mixer absolute gradient is green to yellow to red");
    auto* smart=control<juce::TextButton>(*view,"smart");
    const auto smartFace=[&](bool hover,bool down){
        juce::Image img(juce::Image::ARGB,smart->getWidth(),smart->getHeight(),true,juce::SoftwareImageType{});
        juce::Graphics g(img);smart->getLookAndFeel().drawButtonBackground(g,*smart,juce::Colours::transparentBlack,hover,down);
        return img;
    };
    const auto rest=smartFace(false,false),hover=smartFace(true,false),press=smartFace(true,true);
    int amberRest=0,amberHover=0,amberPress=0,changed=0;
    const auto amber=[](juce::Colour c){return c.getRed()>190&&c.getGreen()>70&&c.getBlue()<100;};
    for(int y=0;y<rest.getHeight();++y)for(int x=0;x<rest.getWidth();++x){
        const auto a=rest.getPixelAt(x,y),b=hover.getPixelAt(x,y),c=press.getPixelAt(x,y);
        if(amber(a))++amberRest;if(amber(b))++amberHover;if(amber(c))++amberPress;
        if(a!=c)++changed;
        if(y<3||y>=rest.getHeight()-3||x<3||x>=rest.getWidth()-3)
            check(a==b&&a==c,"hardware shell does not move during hover or press");
    }
    if(!(amberRest>20&&amberHover>=amberRest*.90&&amberPress>=amberRest*.90&&changed>10))
        std::cerr<<"SMART LED counts (rest/hover/press/different): "<<amberRest<<"/"<<amberHover<<"/"<<amberPress<<"/"<<changed<<'\n';
    check(amberRest>20&&amberHover>=amberRest*.90&&amberPress>=amberRest*.90&&changed>10,
          "selected SMART remains luminous with visible press feedback");
    auto* powerKey=control<armix::ui::FxCaptionPowerControl>(*view,"enhancer.power");
    check(powerKey->isEnabled()&&powerKey->getToggleState()&&powerKey->getWantsKeyboardFocus(),"shared power has accepted active and keyboard face");
    powerKey->onClick();check(power==1&&powerKey->getToggleState(),"power routes to host only, no optimistic state");
    juce::TextButton* preset=nullptr;
    for(auto* child:view->getChildren())
        if(child->getTitle()=="Factory preset")preset=dynamic_cast<juce::TextButton*>(child);
    check(preset&&preset->isEnabled(),"native preset control is accessible");
    const auto* previousButton=control<juce::TextButton>(*view,"prev");
    const auto* nextButton=control<juce::TextButton>(*view,"next");
    check(previousButton->getRight()<preset->getX()&&preset->getRight()<nextButton->getX(),
          "preset selector and adjacent navigation have distinct hitboxes");
    check(std::abs(float(preset->getBounds().getCentreX())/view->getWidth()-1011.f/1860.f)<.005f,
          "preset group is optically centered at the approved position");
    check(bool(preset->onClick)&&bool(previousButton->onClick)&&bool(nextButton->onClick),
          "dropdown and navigation invoke native callbacks");
    // Rotation is a property of the LED only, never the photographic cap.
    // Compare the inner cap pixels at two values, away from the radial marker.
    const auto firstValue=amount->getValue();
    const auto capOne=amount->createComponentSnapshot(amount->getLocalBounds(),true,1.f);
    amount->setValue(.23,juce::dontSendNotification);
    const auto capTwo=amount->createComponentSnapshot(amount->getLocalBounds(),true,1.f);
    amount->setValue(firstValue,juce::dontSendNotification);
    check(capOne.isValid()&&capTwo.isValid(),"knob raster comparison");
    const auto stationary=amount->getLocalBounds().reduced(juce::roundToInt(amount->getWidth()*.40f));
    for(int y=stationary.getY();y<stationary.getBottom();++y)
        for(int x=stationary.getX();x<stationary.getRight();++x)
            check(capOne.getPixelAt(x,y)==capTwo.getPixelAt(x,y),"gold cap pixels stay stationary through knob rotation");
    const std::array<const char*,4> voiceKnobs{"bass","body","detail","width"};
    for(std::size_t i=0;i<voiceKnobs.size();++i){
        const auto* knob=control<juce::Slider>(*view,voiceKnobs[i]);
        check(std::abs(knob->getWidth()-view->getWidth()*186.f/1860.f)<=1.f,
              "signature knobs maintain enlarged 186 design-pixel diameter");
        if(i>0){
            const auto* left=control<juce::Slider>(*view,voiceKnobs[i-1]);
            check(knob->getX()-left->getRight()>=juce::roundToInt(view->getWidth()*10.f/1860.f),
                  "small knob rings and hitboxes have real spacing");
        }
    }
    for(auto* b:{preset,smart,control<juce::TextButton>(*view,"prev"),control<juce::TextButton>(*view,"next"),
                  control<juce::TextButton>(*view,"ab"),control<juce::TextButton>(*view,"settings")}){
        check(b->getMouseCursor()==juce::MouseCursor(juce::MouseCursor::PointingHandCursor),"hardware keys expose hand cursor");
        check(!b->getClickingTogglesState(),"hardware buttons never optimistically flip accepted state");
    }
    const auto initialPreset=preset->getButtonText();
    amount->onDragStart();
    amount->setValue(.77,juce::sendNotificationSync);trim->setValue(-3,juce::sendNotificationSync);smart->onClick();
    amount->onDragEnd();
    check(p.accepted().amount==.65f&&sent==0&&preset->getButtonText()==initialPreset,"draft does not change the accepted preset");

    view->setHostVisible(true);
    const auto tick=[](){juce::Thread::sleep(55);juce::Timer::callPendingTimersSynchronously();};
    tick();
    // TimerThread scheduling may be delayed on a busy shared runner; keep
    // the one-command and pre-ACK invariants, wait only for its first receipt.
    for(int i=0;sent==0&&i<3;++i)tick();
    check(sent==1&&pending&&p.accepted().trimDb==0,"one coalesced edit; no optimistic persistence");
    p.consumeRealtimeEdits();
    enhancer::Control::Ack ack{};check(p.pollAck(ack)&&ack.applied,"bounded PCM command accepted");
    auto reply=std::exchange(pending,{});reply(true);
    check(p.accepted().amount==.77f&&p.accepted().trimDb==-3.f&&!p.accepted().smart,"true receipt updates all edited controls");
    check(view->choosePreset(0),"factory preset is actionable");
    tick();check(sent==2,"factory preset uses same CONTROL queue");
    p.consumeRealtimeEdits();check(p.pollAck(ack)&&ack.applied&&p.accepted().smart,"factory preset restored through DSP");
    reply=std::exchange(pending,{});reply(true);
    auto image=view->createComponentSnapshot(view->getLocalBounds(),true,1.f);check(image.isValid(),"live face captures");
    const auto blueEmitters=[](const juce::Image& art,juce::Rectangle<int> r){
        int count=0;
        for(int y=r.getY();y<r.getBottom();++y)for(int x=r.getX();x<r.getRight();++x){
            const auto p=art.getPixelAt(x,y);
            if(p.getBlue()>145 && p.getBlue()-p.getRed()>45 && p.getGreen()>90)++count;
        }
        return count;
    };
    // Compare an unobstructed header strip to the original RGBA photo. A
    // retained LED brush opacity previously darkened the entire hardware.
    int length=0;const auto* bytes=NativeEnhancerArtworkBinary::getNamedResource("body_bass_light_apertures_png",length);
    const auto original=juce::ImageCache::getFromMemory(bytes,length);
    double authored=0,rendered=0;
    for(int y=8;y<13;++y)for(int x=260;x<340;++x){
        const auto src=original.getPixelAt(x*2,y*2),dst=image.getPixelAt(x,y);
        authored+=src.getRed()+src.getGreen()+src.getBlue();
        rendered+=dst.getRed()+dst.getGreen()+dst.getBlue();
    }
    check(rendered>authored*.90,"chassis retains photo luminosity independently of the bass LED");
    const auto activeBlue=blueEmitters(image,amount->getBounds());
    check(activeBlue>40,"live rotary shows saturated blue emitters, not a dark track");
    const auto inner=amount->getBounds().reduced(juce::roundToInt(amount->getWidth()*.22f));
    check(blueEmitters(image,inner)>6,"cyan vector pointer emits inside the cap rather than only the outer ring");
    auto hiDpi=view->createComponentSnapshot(view->getLocalBounds(),true,1.5f);
    check(hiDpi.isValid()&&blueEmitters(hiDpi,amount->getBounds().toFloat().transformedBy(
        juce::AffineTransform::scale(1.5f)).getSmallestIntegerContainer())>activeBlue,
        "real 150% raster retains the LED treatment");
    if(argc==2){
        auto dir=juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
        check(!dir.exists()||dir.deleteFile(),"remove stale Enhancer evidence");
        juce::FileOutputStream s(dir);check(s.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,s),"face evidence");
        const auto scaledFile=dir.getSiblingFile("enhancer-native-150.png");
        check(!scaledFile.exists()||scaledFile.deleteFile(),"remove stale HiDPI Enhancer evidence");
        juce::FileOutputStream scaled(scaledFile);
        check(scaled.openedOk()&&juce::PNGImageFormat().writeImageToStream(hiDpi,scaled),"150% face evidence");
    }
    // Test live PCM telemetry with a bounded non-musical 60 Hz test tone.
    // The old generic round-rect exposed thousands of transparent pixels
    // as dark backing. Qualify real RGBA silhouette at both authored and
    // fractional DPI: no metal loss, no exterior matte, both lamp holes
    // remain part of the solid native window for their live emitters.
    for(const auto size:{juce::Point<int>{930,423},juce::Point<int>{1395,635}}){
        const int w=size.x,h=size.y;
        const auto region=armix::ui::hardwareArtworkRegion(original,w,h);
        check(!region.empty(),"artwork-derived region exists");
        std::vector<unsigned char> mask(std::size_t(w)*std::size_t(h));
        for(const auto& r:region)
            for(int y=r.top;y<r.bottom;++y)
                std::fill(mask.begin()+std::size_t(y)*w+r.left,mask.begin()+std::size_t(y)*w+r.right,255);
        const auto marked=[&](int x,int y){return mask[std::size_t(y)*w+x]!=0;};
        const auto art=original.rescaled(w,h,juce::Graphics::highResamplingQuality);
        juce::Image::BitmapData pixels(art,juce::Image::BitmapData::readOnly);
        check(!marked(0,0)&&!marked(w-1,0)&&!marked(0,h-1)&&!marked(w-1,h-1),
              "all four exterior corners remain transparent");
        check(!marked(w/2,0)&&!marked(w/2,h-1),"dark top/bottom matte is outside the photo");
        check(marked(w/2,h/2)&&marked(480*w/1860,813*h/846)&&marked(1372*w/1860,813*h/846),
              "actual optical apertures remain in the interactive faceplate");
        int removedMatte=0,metalLoss=0;
        const float radius=70.f*float(w)/1860.f;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            const auto a=pixels.getPixelColour(x,y).getAlpha();
            if(a>=armix::ui::artwork::opaqueEdgeCoverage&&!marked(x,y))++metalLoss;
            const float dx=std::max({0.f,radius-(x+.5f),x+.5f-(w-radius)});
            const float dy=std::max({0.f,radius-(y+.5f),y+.5f-(h-radius)});
            if(dx*dx+dy*dy<=radius*radius&&a<16&&!marked(x,y))++removedMatte;
        }
        check(metalLoss==0&&removedMatte>500,"actual shape removes old dark backing without clipping opaque metal");
    }
    // The static chassis has an alpha aperture at the actual lamp core.
    check(original.getPixelAt(480,813).getAlpha()==0,"footer light shines through the original PNG alpha hole");
    const auto footer=juce::Rectangle<int>(178,405,125,5);
    const auto blueEnergy=[&](const juce::Image& art){
        int sum=0;
        for(int y=footer.getY();y<footer.getBottom();++y)for(int x=footer.getX();x<footer.getRight();++x)
            sum+=art.getPixelAt(x,y).getBlue();
        return sum;
    };
    juce::AudioBuffer<float> pcm(2,128);juce::MidiBuffer midi;
    for(int block=0;block<40;++block){
        for(int sample=0;sample<128;++sample){
            const float v=.45f*std::sin(float(block*128+sample)*juce::MathConstants<float>::twoPi*60.f/48000.f);
            pcm.setSample(0,sample,v);pcm.setSample(1,sample,v);
        }
        if(block==39)p.requestObservation();
        p.processBlock(pcm,midi);
    }
    tick();
    auto litFooter=view->createComponentSnapshot(view->getLocalBounds(),true,1.f);
    check(blueEnergy(litFooter)>blueEnergy(image)*2,"live bass lights the recessed footer substantially brighter than idle");
    bypass=armix::ui::BuiltInFxBypass::insert;tick();
    check(powerKey->isEnabled()&&!powerKey->getToggleState(),"explicit insert bypass retains actionable accepted OFF");
    auto dim=view->createComponentSnapshot(view->getLocalBounds(),true,1.f);
    check(dim.getPixelAt(3,3)==image.getPixelAt(3,3)&&dim.getPixelAt(230,120)!=image.getPixelAt(230,120),"bypass dims body, not header");
    for(const auto point:{juce::Point<int>{30,170},{450,70},{400,380},{900,335}})
        check(dim.getPixelAt(point.x,point.y)==image.getPixelAt(point.x,point.y),"Figma bypass leaves chassis and footer unchanged");
    int orangePixels=0, sumX=0,sumY=0;
    for(int y=178;y<245;++y)for(int x=260;x<670;++x){
        auto c=dim.getPixelAt(x,y);
        if(c.getRed()>235&&c.getGreen()>145&&c.getGreen()<185&&c.getBlue()<85){++orangePixels;sumX+=x;sumY+=y;}
    }
    check(orangePixels>1000&&std::abs(float(sumX)/orangePixels-465.f)<10.f&&std::abs(float(sumY)/orangePixels-211.f)<10.f,
          "Figma orange bypass label is centred on the faceplate");
    check(blueEmitters(dim,amount->getBounds())<activeBlue/5,"bypass extinguishes emitter halo and core");
    check(blueEnergy(image)>blueEnergy(dim)&&blueEmitters(dim,footer)==0,
          "idle is dim, bypass switches the bass-reactive footer aperture completely off");
    if(argc==2){
        auto file=juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]).getSiblingFile("enhancer-native-bypassed.png");
        check(!file.exists()||file.deleteFile(),"remove stale bypass evidence");
        juce::FileOutputStream out(file);
        check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(dim,out),"bypass face evidence");
    }
    bypass=armix::ui::BuiltInFxBypass::rack;tick();
    check(!powerKey->isEnabled()&&!powerKey->getToggleState(),"inherited rack bypass stays OFF and cannot override rack");
    bypass=armix::ui::BuiltInFxBypass::global;tick();
    check(!powerKey->isEnabled()&&!powerKey->getToggleState(),"inherited global bypass stays OFF and cannot override global");
    bypass=armix::ui::BuiltInFxBypass::none;tick();
    check(powerKey->isEnabled()&&powerKey->getToggleState(),"accepted re-enable restores active face");
    amount->setValue(.21,juce::sendNotificationSync);
    auto external=p.accepted();external.width=.47f;
    check(p.queue({p.epoch(),p.revision()+1,external}),"an independent authorized control changes revision");
    p.consumeRealtimeEdits();check(p.pollAck(ack)&&ack.applied,"foreign receipt is accepted");
    tick();check(sent==2&&p.accepted().amount==.65f&&p.accepted().width==.47f,
                 "stale native draft does not overwrite the independent edit");
    const auto presetBefore=preset->getButtonText();
    amount->onDragStart();
    amount->setValue(.72,juce::sendNotificationSync);
    tick();check(sent==3&&pending,"next user gesture remains usable");
    amount->setValue(.81,juce::sendNotificationSync);
    amount->onDragEnd();
    check(std::abs(amount->getValue()-.81)<.001&&preset->getButtonText()==presetBefore,"release keeps knob and preset stable");
    p.consumeRealtimeEdits();check(p.pollAck(ack)&&ack.applied,"engine accepts earlier draft");
    reply=std::exchange(pending,{});reply(true);
    check(std::abs(amount->getValue()-.81)<.001&&preset->getButtonText()==presetBefore,"earlier receipt cannot rewind knob or preset");
    tick();check(sent==4&&pending,"latest drag value follows the earlier receipt");
    view->setHostVisible(false);owned.reset();
    p.consumeRealtimeEdits();check(p.pollAck(ack)&&ack.applied,"closing window does not cancel an admitted PCM edit");
    reply=std::exchange(pending,{});reply(true);
    auto reopened=armix::ui::createHostedAudioEditor(p);
    check(reopened&&std::abs(control<juce::Slider>(*reopened,"amount")->getValue()-.81)<.001,"reopen reads accepted state");
    auto* compareView=dynamic_cast<EnhancerNativeEditor*>(reopened.get());
    check(compareView,"reopened native Enhancer");
    auto* close=control<armix::ui::FloatingCloseButton>(*compareView,"close");
    check(close->getWantsKeyboardFocus(),"shared close button preserves keyboard accessibility");
    auto* ab=control<juce::TextButton>(*compareView,"ab");
    bool refuse=true;
    std::atomic<std::uint64_t> fence{1};
    compareView->bindHost({[]{return true;},[&](auto values,std::uint64_t base,auto done){
        if(refuse)return false;
        if(!p.queue({p.epoch(),base+1,values,&fence,fence.load()}))return false;
        pending=std::move(done);return true;
    },[&]{return bypass;},[&]{++power;}});
    const auto saved=p.accepted();
    ab->onClick();
    check(!pending&&!ab->getToggleState()&&p.accepted().amount==saved.amount,
        "busy A/B submission keeps both comparison slots and face unchanged");
    refuse=false;ab->onClick();
    check(pending&&!ab->getToggleState()&&!ab->isEnabled(),"A/B waits for real receipt");
    fence.fetch_add(1);p.consumeRealtimeEdits();
    check(p.pollAck(ack)&&!ack.applied,"stale A/B command rejected by PCM generation fence");
    reply=std::exchange(pending,{});reply(false);
    check(!ab->getToggleState()&&p.accepted().amount==saved.amount&&ab->isEnabled(),"failed PCM A/B preserves original slot and retry");
    ab->onClick();p.consumeRealtimeEdits();check(p.pollAck(ack)&&ack.applied,"retry reaches alternate");
    reply=std::exchange(pending,{});reply(true);
    check(ab->getToggleState()&&p.accepted().amount==enhancer::Parameters{}.amount,"accepted alternate commits B");
    ab->onClick();p.consumeRealtimeEdits();check(p.pollAck(ack)&&ack.applied,"compare back applies");
    reply=std::exchange(pending,{});reply(true);
    check(!ab->getToggleState()&&p.accepted().amount==saved.amount&&p.accepted().width==saved.width&&
        p.accepted().trimDb==saved.trimDb&&p.accepted().smart==saved.smart,"A/B recovers accepted original after reject and retry");
    // Host itself is transparent, not just the editor raster.
    {
        armix::ui::NativeFxFaceplateWindow window("Enhancer V2",juce::Colours::black,0,false);
        window.setContentOwnsChrome(true);window.setTransparentFaceplate(original);
        window.setUsingNativeTitleBar(false);window.setTitleBarHeight(0);window.setResizable(false,false);
        window.setContentNonOwned(compareView,true);
        check(!window.isOpaque()&&window.getBorderThickness()==juce::BorderSize<int>{},"no native faceplate chrome");
        auto hostRaster=window.createComponentSnapshot(window.getLocalBounds(),true,1.f);
        check(hostRaster.getPixelAt(0,0).getAlpha()==0&&hostRaster.getPixelAt(hostRaster.getWidth()-1,0).getAlpha()==0,
              "host raster preserves transparent corners");
#if defined(_WIN32)
        // The previous test stopped before desktop creation: that missed the
        // actual Windows layered-peer presentation regression. Use the real
        // host mounting path with a genuinely visible mixer owner and verify
        // the visible client and the native render context, not just JUCE
        // component pixels.
        juce::DocumentWindow mixer("Mixer owner",juce::Colour(0xff15191e),0);
        mixer.centreWithSize(600,400);mixer.setVisible(true);
        const auto expected=compareView->getLocalBounds();
        check(expected.getWidth()==930&&expected.getHeight()==423,"authored V2 geometry");
        window.centreWithSize(window.getWidth(),window.getHeight());
        window.mountHardwareFaceplatePeer();
        armix::ui::placeFloatingEditor(window,mixer,true);
        check(armix::ui::attachOwnedFloatingWindow(window,mixer),"native mixer owner");
        window.setVisible(true);
        window.toFront(true);
        const auto verify=[&](){
            juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
            check(armix::ui::verifyOwnedFloatingPresentation(window,mixer),"real owned window presented");
            auto* peer=window.getPeer();
            check(peer&&window.isOpaque()&&window.getLocalBounds()==expected&&compareView->getBounds()==expected,
                  "actual opaque HWND retains authored V2 geometry and content");
            const auto native=peer->getBounds();
            check(std::abs(native.getWidth()-expected.getWidth())<=1&&std::abs(native.getHeight()-expected.getHeight())<=1,
                  "native client is full-size, not a miniature");
            const auto client=armix::ui::win32::hardwareWindowClientPixels(peer->getNativeHandle());
            const auto region=armix::ui::hardwareArtworkRegion(original,client.width,client.height);
            check(armix::ui::win32::hardwareArtworkRegionMatches(peer->getNativeHandle(),client,region.data(),unsigned(region.size())),
                  "actual HWND region is generated from original RGBA at device-pixel size");
            check(!armix::ui::win32::hardwareWindowRegionMatches(peer->getNativeHandle(),1860,70),
                  "old approximate rounded backing is not the installed region");
            window.repaint();
            peer->performAnyPendingRepaintsNow();
            juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
            auto nativeRaster=juce::createSnapshotOfNativeWindow(peer->getNativeHandle());
            check(nativeRaster.isValid()&&nativeRaster.getWidth()>=expected.getWidth()/2&&
                  nativeRaster.getHeight()>=expected.getHeight()/2,
                  "native peer raster is full-size");
            int bright=0;
            for(int y=nativeRaster.getHeight()/20;y<nativeRaster.getHeight()*9/10;y+=5)
                for(int x=nativeRaster.getWidth()/20;x<nativeRaster.getWidth()*19/20;x+=5)
                    if(nativeRaster.getPixelAt(x,y).getBrightness()>.35f)++bright;
            check(bright>100,"visible native peer contains the real luminous hardware face");
            return nativeRaster;
        };
        (void)verify();
        auto* firstPeer=window.getPeer();
        window.setVisible(false);
        check(!window.isVisible(),"close hides V2");
        window.setVisible(true);window.toFront(true);
        check(window.getPeer()==firstPeer,"reopen retains the ordinary native peer");
        const auto reopenedRaster=verify();
        if(argc==2){
            const auto path=juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]).getSiblingFile("enhancer-native-owned-peer.png");
            check(!path.exists()||path.deleteFile(),"replace old peer screenshot");
            juce::FileOutputStream out(path);
            check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(reopenedRaster,out),"owned-window screenshot");
        }
        window.setVisible(false);mixer.setVisible(false);
#endif
        window.clearContentComponent();
    }
}
