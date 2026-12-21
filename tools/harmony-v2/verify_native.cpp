// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/harmony_v2/HarmonyV2Processor.h"
#include "../../engine/builtin_fx/harmony_v2/HarmonyV2Preset.h"
#include "verify_semantic_m1.h"
#include <iostream>
#include <memory>
#include <limits>
using namespace arsonmix::harmony_v2;
namespace arsonmix::harmony_v2 {
struct HarmonyV2EditorVisualProbe {
    static void step(HarmonyV2Editor& e,const HarmonyV2Processor::VisualSnapshot& s,bool fresh) {
        e.visual_=s;e.advancePresentation(fresh);
    }
    static const auto& notes(const HarmonyV2Editor& e){return e.piano_;}
    static int leadLight(const HarmonyV2Editor& e){return e.lights_[0].brightness;}
    static bool stationaryChassis(const juce::Image& idle,const juce::Image& active){
        const auto in=[](int x,int y,layout::Rect r){
            return x>=r.x&&x<r.x+r.w&&y>=r.y&&y<r.bottom();
        };
        for(int y=0;y<layout::height;++y)
            for(int x=0;x<layout::width;++x)
                if(!in(x,y,layout::piano)&&!in(x,y,layout::voices)
                    &&idle.getPixelAt(x,y)!=active.getPixelAt(x,y))return false;
        return true;
    }
    static bool atomicPianoTile(HarmonyV2Editor& e){
        if(!e.pianoTileValid_||e.pianoTile_.hasAlphaChannel()||e.chassis_.hasAlphaChannel())return false;
        // A Windows 150% pixel-sized dirty rect must repaint the same surface
        // as full painting, including its corners and recessed background.
        using F=juce::AffineTransform;
        constexpr int width=layout::width*3/2,height=layout::height*3/2;
        const auto dirty=e.pianoRegion_.transformedBy(F::scale(1.5f)).getIntersection({0,0,width,height});
        juce::Image whole(juce::Image::RGB,width,height,true),partial(juce::Image::RGB,width,height,true);
        const auto draw=[&](juce::Image& image,bool clipped){
            juce::Graphics g(image);
            if(clipped)g.reduceClipRegion(dirty);
            g.addTransform(F::scale(1.5f));e.paint(g);
        };
        draw(whole,false);draw(partial,true);
        for(int y=dirty.getY();y<dirty.getBottom();++y)
            for(int x=dirty.getX();x<dirty.getRight();++x)
                if(whole.getPixelAt(x,y)!=partial.getPixelAt(x,y))return false;
        return true;
    }
    static void refresh(HarmonyV2Editor& e){e.refresh();}
    static bool geometry(const HarmonyV2Editor& e){
        if(!layout::valid()||e.chassis_.getWidth()!=layout::width||e.chassis_.getHeight()!=layout::height)return false;
        if(!e.pianoTile_.isValid()||e.pianoTile_.getWidth()!=layout::piano.w||e.pianoTile_.getHeight()!=layout::piano.h)return false;
        for(std::size_t i=0;i<layout::dials.size();++i){
            if(e.dials_[i].getBounds()!=HarmonyV2Editor::rect(layout::dials[i]))return false;
            if(i<layout::lcds.size()&&e.dials_[i].getBounds().intersects(HarmonyV2Editor::rect(layout::lcds[i])))return false;
        }
        const std::array<const juce::Component*,18> controls{{&e.dials_[0],&e.dials_[1],&e.dials_[2],&e.dials_[3],&e.dials_[4],&e.dials_[5],&e.dials_[6],&e.dials_[7],&e.preset_,&e.ab_,&e.key_,&e.scale_,&e.bypass_,&e.voice_[0],&e.voice_[1],&e.voice_[2],&e.mode_,&e.close_}};
        for(std::size_t i=0;i<controls.size();++i){
            auto expected=HarmonyV2Editor::rect(layout::hitTargets[i]);
            if(controls[i]==&e.bypass_){
                constexpr int extent=armix::ui::FxCaptionPowerControl::extent;
                expected=expected.withSizeKeepingCentre(extent,extent);
            }
            if(controls[i]->getBounds()!=expected)return false;
        }
        return true;
    }
    static bool hitRouting(HarmonyV2Editor& e){
        const std::array<juce::Component*,18> controls{{&e.dials_[0],&e.dials_[1],&e.dials_[2],&e.dials_[3],&e.dials_[4],&e.dials_[5],&e.dials_[6],&e.dials_[7],&e.preset_,&e.ab_,&e.key_,&e.scale_,&e.bypass_,&e.voice_[0],&e.voice_[1],&e.voice_[2],&e.mode_,&e.close_}};
        // JUCE getComponentAt() rejects an invisible root, even for offscreen
        // snapshots. Exercise both lifecycle states without creating a desktop peer.
        e.setVisible(false);
        for(auto* c:controls){
            if(e.getComponentAt(c->getBounds().getCentre())!=nullptr){
                std::cerr<<"Hidden editor unexpectedly routes "<<c->getComponentID().toStdString()<<"\n";return false;
            }
        }
        e.setVisible(true);
        for(auto* c:controls){
            auto* hit=e.getComponentAt(c->getBounds().getCentre());
            if(hit!=c&&(!hit||!c->isParentOf(hit))){
                std::cerr<<"Hit target "<<c->getComponentID().toStdString()
                    <<" resolved to "<<(hit?hit->getComponentID().toStdString():"<null>")<<"\n";
                return false;
            }
            if(!c->isVisible()||!c->isEnabled()){
                std::cerr<<"Unavailable control "<<c->getComponentID().toStdString()<<"\n";return false;
            }
        }
        return true;
    }
    static int captionInk(const juce::Image& image,bool green){
        int total=0;
        for(int y=0;y<image.getHeight();++y)for(int x=0;x<image.getWidth();++x){
            const auto p=image.getPixelAt(x,y);
            if(green ? p.getGreen()>p.getRed()+32&&p.getGreen()>p.getBlue()+32
                     : p.getRed()>165&&p.getRed()>p.getGreen()+24&&p.getGreen()>p.getBlue()+24)++total;
        }
        return total;
    }
    static bool closeRaster(HarmonyV2Editor& e){
        const auto warmth=[&](bool hover,bool pressed){
            juce::Image image(juce::Image::ARGB,24,24,true);
            // Release the Direct2D graphics context before reading the
            // image; an active paint target has not committed its pixels.
            {
                juce::Graphics g(image);
                e.close_.paintButton(g,hover,pressed);
            }
            int total=0;
            for(int y=0;y<24;++y)for(int x=0;x<24;++x){
                const auto p=image.getPixelAt(x,y);
                total+=std::max(0,int(p.getRed())-int(p.getGreen()))*int(p.getAlpha())/255;
            }
            return total;
        };
        const auto idle=warmth(false,false), hover=warmth(true,false), down=warmth(true,true);
        const bool valid=hover>idle+150&&down>hover+150;
        if(!valid)std::cerr<<"Harmony Close raster: red ink idle="<<idle<<" hover="<<hover<<" down="<<down<<"\n";
        return valid;
    }
    static bool musicSourceRouting(HarmonyV2Editor& e){
        int selections=0;
        e.bindMusicSources([]{return std::vector<HarmonyV2Editor::MusicSource>{{42,"Backing music"}};},
            [&](std::uint64_t id){++selections;return (id==0||id==42)&&e.fx_.setMusicSourceChannel(id);});
        const bool shown=e.musicKey_.isVisible()&&e.musicKey_.isEnabled()&&e.musicKey_.getButtonText()=="KEY: Manual";
        const bool blocked=!e.applyMusicSourceChoice(41)&&e.fx_.musicSourceChannel()==0;
        const bool selected=e.applyMusicSourceChoice(42)&&e.fx_.musicSourceChannel()==42&&
            e.musicKey_.getButtonText()=="KEY: Manual fallback";
        const bool reset=e.applyMusicSourceChoice(0)&&e.fx_.musicSourceChannel()==0;
        e.bindMusicSources({},{});
        return shown&&blocked&&selected&&reset&&selections==3&&!e.musicKey_.isVisible();
    }
    static bool powerRouting(HarmonyV2Editor& e){
        HarmonyV2Editor::HostPower state{true,false,false,false};int writes=0;
        e.bindHostPower([&](bool bypass){++writes;state.slot=bypass;return true;},[&]{return state;});
        const bool initiallyOn=e.bypass_.isEnabled()&&e.bypass_.getToggleState();
        const int green=captionInk(e.bypass_.createComponentSnapshot(e.bypass_.getLocalBounds()),true);
        e.bypass_.onClick();
        const int orange=captionInk(e.bypass_.createComponentSnapshot(e.bypass_.getLocalBounds()),false);
        const bool off=state.slot&&!e.bypass_.getToggleState()&&writes==1;
        e.bypass_.onClick();const bool on=!state.slot&&e.bypass_.getToggleState()&&writes==2;
        state.rack=true;e.refresh();const bool rackBlocked=!e.bypass_.isEnabled();e.bypass_.onClick();
        state.rack=false;state.global=true;e.refresh();const bool globalBlocked=!e.bypass_.isEnabled();e.bypass_.onClick();
        const bool unchanged=writes==2;
        e.bindHostPower([](bool){return true;},[]{return HarmonyV2Editor::HostPower{true,false,false,false};});
        const bool powerOK=initiallyOn&&off&&on&&rackBlocked&&globalBlocked&&unchanged&&green>3&&orange>3;
        if(!powerOK)std::cerr<<"Harmony Power: initial="<<initiallyOn<<" off="<<off<<" on="<<on
            <<" rackBlocked="<<rackBlocked<<" globalBlocked="<<globalBlocked<<" writes="<<writes
            <<" green="<<green<<" orange="<<orange<<"\n";
        return powerOK&&closeRaster(e);
    }
    static bool extendedRouting(HarmonyV2Editor& e){
        const auto baseline=e.fx_.values();
        const auto near=[](float a,float b){return std::abs(a-b)<.002f;};
        for(std::size_t i=0;i<e.entry_.size();++i){
            if(e.getComponentAt(e.entry_[i].getBounds().getCentre())!=&e.entry_[i])return false;
        }
        if(!e.commitText(0,"+7.25 st")||!near(e.fx_.values()[3],7.25f))return false;
        if(!e.commitText(1,"-25 %")||!near(e.fx_.values()[4],-.25f))return false;
        if(!e.commitText(2,"18")||!near(e.fx_.values()[5],.18f))return false;
        if(!e.commitText(3,"80 %")||!near(e.fx_.values()[6],.8f))return false;
        if(!e.commitText(4,"65")||!near(e.fx_.values()[9],.65f))return false;
        if(!e.commitText(5,"-6.25 dB")||!near(e.fx_.values()[10],-6.25f))return false;
        if(!e.commitText(6,"Off")||e.fx_.values()[7]!=0.f)return false;
        if(!e.commitText(7,"5.55 kHz")||!near(e.fx_.values()[8],5550.f))return false;
        const auto edited=e.fx_.values();
        for(auto bad:{"","nan","inf","7junk","99 st","-13"})if(e.commitText(0,bad)||e.fx_.values()!=edited)return false;
        e.key_.setSelectedId(8,juce::sendNotificationSync);e.scale_.setSelectedId(1,juce::sendNotificationSync);
        if(e.fx_.values()[0]!=7.f||e.fx_.values()[1]!=0.f)return false;
        for(int i=0;i<7;++i){
            e.preset_.setSelectedId(99,juce::dontSendNotification);
            e.preset_.setSelectedId(i+1,juce::sendNotificationSync);
            auto expected=factoryPresets[std::size_t(i)].values;expected[0]=7;expected[1]=0;
            const auto actual=e.fx_.values();
            for(std::size_t j=0;j<actual.size();++j)if(!near(actual[j],expected[j]))return false;
            if(e.preset_.getSelectedId()!=i+1)return false;
        }
        const auto shift=e.fx_.values();
        e.key_.setSelectedId(2,juce::sendNotificationSync);
        e.scale_.setSelectedId(2,juce::sendNotificationSync);
        e.voice_[0].onClick();
        if(e.fx_.values()!=shift||!e.entry_[3].isEnabled())return false;
        if(!e.commitText(3,"30")||!near(e.fx_.values()[6],.3f))return false;
        e.mode_.setSelectedId(2,juce::sendNotificationSync);
        if(!e.entry_[3].isEnabled())return false;
        for(int i=0;i<3;++i){e.voice_[i].onClick();if(e.fx_.values()[2]!=float(i+1))return false;}
        e.voice_[1].onClick();if(e.fx_.values()[2]!=1.f)return false;
        // A/B is processor-owned; compare both banks, including mode and key.
        const auto a=e.fx_.values();const bool wasB=e.fx_.comparisonBActive();
        e.ab_.onClick();if(e.fx_.comparisonBActive()==wasB)return false;
        const auto b=e.fx_.values();if(!e.commitText(0,"-3.50"))return false;
        const auto editedB=e.fx_.values();
        e.ab_.onClick();if(e.fx_.values()!=a)return false;
        e.ab_.onClick();if(e.fx_.values()!=editedB)return false;
        e.ab_.onClick();if(e.fx_.values()!=a)return false;
        (void)b;
        // Portable preset routing via the same host callbacks used by the rack.
        auto stored=baseline;stored[3]=5.5f;stored[0]=9;stored[1]=0;
        e.bindUserPresets([]{return std::vector<HarmonyV2Editor::UserPreset>{{"test-id","Test preset"},{"bad-id","Invalid preset"}};},
            [](const juce::String&){return juce::String{};},
            [stored](const juce::String& id)->std::optional<HarmonyV2Editor::Values>{
                if(id=="test-id")return stored;return {};
            });
        e.preset_.setSelectedId(1000,juce::sendNotificationSync);
        if(!near(e.fx_.values()[3],5.5f)||e.fx_.values()[0]!=9.f||e.preset_.getSelectedId()!=1000)return false;
        const auto recalled=e.fx_.values();
        e.preset_.setSelectedId(1001,juce::sendNotificationSync);
        if(e.fx_.values()!=recalled||e.preset_.getSelectedId()!=1000)return false;
        e.bindUserPresets({},{},{});
        if(!e.fx_.applyValues(baseline))return false;
        // Exact-entry -> actual processor PCM -> gain at delayed sample.
        if(!e.commitText(4,"0")||!e.commitText(5,"-6"))return false;
        juce::AudioBuffer<float> settle(2,8192);settle.clear();juce::MidiBuffer midi;
        e.fx_.processBlock(settle,midi);
        if(!e.fx_.stateSnapshotQuiescent())return false;
        juce::AudioBuffer<float> impulse(2,e.fx_.getLatencySamples()+1);impulse.clear();
        impulse.setSample(0,0,1.f);impulse.setSample(1,0,1.f);e.fx_.processBlock(impulse,midi);
        if(!near(impulse.getSample(0,e.fx_.getLatencySamples()),std::pow(10.f,-6.f/20.f)))return false;
        if(!e.fx_.applyValues(baseline))return false;
        e.refresh();return true;
    }
    static bool editRouting(HarmonyV2Editor& e){
        const auto baseline=e.fx_.values();
        for(std::size_t i=0;i<e.dials_.size();++i){
            const auto index=e.dialIndices_[i];const auto& spec=parameterSpecs[index];
            const auto before=e.fx_.values();const auto target=before[index]==spec.low?spec.high:spec.low;
            e.dials_[i].setValue(target,juce::sendNotificationSync);
            const auto after=e.fx_.values();
            for(std::size_t j=0;j<after.size();++j)if(std::abs(after[j]-(j==index?target:before[j]))>.002f)return false;
        }
        if(!e.fx_.applyValues(baseline))return false;e.refresh();
        // Host loss must not commit a programmatic edit; reopening access restores readback.
        e.bindHostAccess([]{return false;});
        if(e.dials_[0].isEnabled())return false;
        e.dials_[0].setValue(baseline[3]==-12.f?12.f:-12.f,juce::sendNotificationSync);
        if(e.fx_.values()!=baseline)return false;
        e.bindHostAccess([]{return true;});
        return e.dials_[0].isEnabled()&&std::abs(e.dials_[0].getValue()-baseline[3])<.002;
    }
};
}
static unsigned diffRect(const juce::Image& a,const juce::Image& b,layout::Rect r){
    unsigned n=0;
    for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x)
        if(a.getPixelAt(x,y)!=b.getPixelAt(x,y))++n;
    return n;
}
static unsigned diffPiano(const juce::Image& a,const juce::Image& b){return diffRect(a,b,layout::piano);}
static bool saveSnapshot(const juce::Image& image,const juce::String& name){
    const auto path=juce::SystemStats::getEnvironmentVariable("HARMONY_V2_VISUAL_ARTIFACT_DIR",{});
    if(path.isEmpty())return true;
    const juce::File dir(path);
    if(dir.createDirectory().failed())return false;
    auto file=dir.getChildFile(name+".png");
    if(file.existsAsFile()&&!file.deleteFile())return false;
    auto stream=file.createOutputStream();
    return stream&&juce::PNGImageFormat().writeImageToStream(image,*stream);
}
#define CHECK(x) do { if(!(x)){std::cerr<<"FAIL: "<<#x<<" at "<<__LINE__<<"\n";return 1;} }while(false)
int main(){
    CHECK(verifySemanticM1());
    juce::ScopedJuceInitialiser_GUI gui;
    auto p=std::make_unique<HarmonyV2Processor>();
    p->prepareToPlay(48000.,256);
    CHECK(p->isReady());CHECK(p->getLatencySamples()==0&&p->hasLiveLead());
    CHECK(p->getParameters().size()==12);CHECK(p->hasEditor());
    CHECK(p->applyValues(factoryPresets[2].values));
    const auto expected=p->values();
    juce::MemoryBlock state;p->getStateInformation(state);
    CHECK(state.getSize()==52);
    auto q=std::make_unique<HarmonyV2Processor>();q->prepareToPlay(48000.,256);
    CHECK(q->restoreUnpublishedState(state.getData(),int(state.getSize())));
    for(std::size_t i=0;i<expected.size();++i)CHECK(std::abs(q->values()[i]-expected[i])<.001f);
    auto invalid=expected;invalid[4]=std::numeric_limits<float>::quiet_NaN();
    CHECK(!q->applyValues(invalid));
    CHECK(!q->restoreUnpublishedState(state.getData(),47));
    ParameterValues decoded{};CHECK(PortablePreset::decode(PortablePreset::encode(expected),decoded));
    CHECK(decoded==expected);
    juce::MemoryBlock oldState;{juce::MemoryOutputStream w(oldState,false);w.writeInt(0x31563248);for(std::size_t i=0;i<legacyParameterCount;++i)w.writeFloat(expected[i]);}
    CHECK(oldState.getSize()==48&&q->restoreUnpublishedState(oldState.getData(),48));
    CHECK(q->values()[modeIndex]==0.f&&q->getLatencySamples()==1920&&!q->hasLiveLead());
    auto oldPreset=PortablePreset::encode(expected);oldPreset.getDynamicObject()->removeProperty("mode");
    CHECK(PortablePreset::decode(oldPreset,decoded)&&decoded[modeIndex]==0.f);
    CHECK(q->restoreUnpublishedState(state.getData(),int(state.getSize())));
    CHECK(q->getLatencySamples()==0);
    for(auto mode:{Mode::harmony,Mode::shift}){
        auto v=expected;v[modeIndex]=float(mode);
        juce::MemoryBlock old;{juce::MemoryOutputStream w(old,false);w.writeInt(0x32563248);for(float a:v)w.writeFloat(a);}
        CHECK(q->restoreUnpublishedState(old.getData(),int(old.getSize())));
        CHECK(q->getLatencySamples()==(mode==Mode::harmony?0:1920));
    }
    CHECK(q->restoreUnpublishedState(state.getData(),int(state.getSize()))&&q->getLatencySamples()==0);
    // A published live instance must never request a PDC update when mode changes.
    q->sealForRealtime();
    for(auto mode:{Mode::legacy,Mode::shift,Mode::harmony}){
        auto v=expected;v[modeIndex]=float(mode);CHECK(q->applyValues(v));
        juce::AudioBuffer<float> probe(2,256);probe.clear();juce::MidiBuffer events;
        q->processBlock(probe,events);
        CHECK(q->getLatencySamples()==0&&q->stateSnapshotQuiescent());
    }
    p->sealForRealtime();
    CHECK(!p->restoreUnpublishedState(state.getData(),int(state.getSize())));
    CHECK(p->applyValues(factoryPresets[1].values));CHECK(!p->stateSnapshotQuiescent());
    juce::AudioBuffer<float> b(2,256);juce::MidiBuffer midi;b.clear();
    p->processBlock(b,midi);CHECK(p->stateSnapshotQuiescent());
    for(int channel=0;channel<2;++channel)for(int i=0;i<256;++i)CHECK(std::isfinite(b.getSample(channel,i)));
    p->onRealtimeBypass(true,true);p->processBlock(b,midi);
    HarmonyV2Processor::VisualSnapshot visual;CHECK(p->readVisual(visual));CHECK(visual.stems==0&&visual.output[0]==0.f&&visual.output[1]==0.f);
    // Exercise the actual native editor with telemetry from real PCM; no
    // screenshot mock, demo values or fake meter injected into the processor.
    CHECK(p->applyValues(defaultValues()));
    // Unchanged revision must not skip control reapplication after reprepare.
    auto dry=defaultValues();dry[9]=0.f;dry[10]=-6.f;
    q->sealForRealtime();CHECK(q->applyValues(dry));
    q->processBlock(b,midi);CHECK(q->stateSnapshotQuiescent());
    for(double rate:{48000.,44100.}){
        q->releaseResources();q->prepareToPlay(rate,256);
        CHECK(q->isReady()&&q->stateSnapshotQuiescent());
        juce::AudioBuffer<float> impulse(2,q->getLatencySamples()+1);impulse.clear();
        impulse.setSample(0,0,1.f);impulse.setSample(1,0,1.f);
        q->processBlock(impulse,midi);
        CHECK(std::abs(impulse.getSample(0,q->getLatencySamples())-std::pow(10.f,-6.f/20.f))<.001f);
    }
    // Host automation may call setValue directly, without a listener message.
    q->getParameters()[10]->setValue(q->parameter(10).convertTo0to1(0.f));
    CHECK(!q->stateSnapshotQuiescent());
    juce::AudioBuffer<float> settle(2,8192);settle.clear();q->processBlock(settle,midi);
    CHECK(q->stateSnapshotQuiescent());
    juce::AudioBuffer<float> unity(2,q->getLatencySamples()+1);unity.clear();
    unity.setSample(0,0,1.f);unity.setSample(1,0,1.f);q->processBlock(unity,midi);
    CHECK(std::abs(unity.getSample(0,q->getLatencySamples())-1.f)<.001f);
    p->onRealtimeBypass(false,false);
    b.clear();
    for(int i=0;i<200;++i)p->processBlock(b,midi);
    CHECK(p->readVisual(visual));CHECK(visual.stems==0&&visual.pitchHz==0.f);
    for(int i=0;i<2;++i){
        std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
        CHECK(editor!=nullptr);CHECK(editor->getWidth()==layout::width&&editor->getHeight()==layout::height);
        auto* h=dynamic_cast<HarmonyV2Editor*>(editor.get());CHECK(h&&h->artworkReady());
        h->bindHostAccess([]{return true;});
        h->bindHostPower([](bool){return true;},[]{return HarmonyV2Editor::HostPower{true,false,false,false};});
        CHECK(editor->getNumChildComponents()>=16);CHECK(HarmonyV2EditorVisualProbe::geometry(*h));
        CHECK(HarmonyV2EditorVisualProbe::hitRouting(*h));
        CHECK(HarmonyV2EditorVisualProbe::editRouting(*h));
        CHECK(HarmonyV2EditorVisualProbe::powerRouting(*h));
        if(i==0){
            CHECK(HarmonyV2EditorVisualProbe::musicSourceRouting(*h));
            CHECK(HarmonyV2EditorVisualProbe::extendedRouting(*h));
        }
        else {
            const auto a=p->values();CHECK(!p->comparisonBActive());
            CHECK(p->toggleComparison()&&p->comparisonBActive()&&std::abs(p->values()[3]+3.5f)<.002f);
            CHECK(p->toggleComparison()&&!p->comparisonBActive()&&p->values()==a);
            HarmonyV2EditorVisualProbe::refresh(*h);
        }
        auto* mode=dynamic_cast<juce::ComboBox*>(editor->findChildWithID("harmony-v2.mode"));
        CHECK(mode!=nullptr);mode->setSelectedId(3,juce::sendNotificationSync);
        CHECK(p->values()[modeIndex]==2.f&&!editor->findChildWithID("harmony-v2.key")->isEnabled());
        mode->setSelectedId(2,juce::sendNotificationSync);CHECK(p->values()[modeIndex]==1.f);
        const auto snapshot=editor->createComponentSnapshot(editor->getLocalBounds());
        CHECK(snapshot.isValid()&&snapshot.getWidth()==layout::width&&snapshot.getHeight()==layout::height);
        if(i==0){
            CHECK(saveSnapshot(snapshot,"01-idle"));
            for(int block=0;block<240;++block){
                for(int sample=0;sample<256;++sample){
                    const double t=double(block*256+sample)/48000.;
                    const float v=float(.23*std::sin(2.*3.141592653589793*146.8324*t)
                        +.12*std::sin(4.*3.141592653589793*146.8324*t)
                        +.05*std::sin(6.*3.141592653589793*146.8324*t));
                    b.setSample(0,sample,v);b.setSample(1,sample,v);
                }
                p->processBlock(b,midi);
                CHECK(p->readVisual(visual));
                HarmonyV2EditorVisualProbe::step(*h,visual,true);
            }
            CHECK(std::abs(visual.pitchHz-146.8324f)<1.6f);
            const auto voiced=HarmonyV2EditorVisualProbe::notes(*h);
            CHECK(voiced.midi[0]==50); // D3 from PCM
            for(std::size_t lane=1;lane<4;++lane)
                CHECK(voiced.midi[lane]>=0&&(voiced.roles(voiced.midi[lane])&(1u<<lane))!=0);
            const auto active=editor->createComponentSnapshot(editor->getLocalBounds());
            CHECK(diffPiano(snapshot,active)>300);
            CHECK(HarmonyV2EditorVisualProbe::stationaryChassis(snapshot,active));
            CHECK(HarmonyV2EditorVisualProbe::atomicPianoTile(*h));
            CHECK(diffRect(snapshot,active,layout::voices)>8);
            CHECK(saveSnapshot(active,"02-voiced"));
            CHECK(HarmonyV2EditorVisualProbe::leadLight(*h)==12);
            CHECK(diffRect(snapshot,active,{153,96,533,28})>100); // accepted-voice wave behind keybed
            auto briefGap=visual;briefGap.pitchHz=0.f;briefGap.stems=0;
            HarmonyV2EditorVisualProbe::step(*h,briefGap,true);
            CHECK(HarmonyV2EditorVisualProbe::leadLight(*h)==12); // no dropout strobe on a single frame
            HarmonyV2EditorVisualProbe::step(*h,visual,true);
            HarmonyV2EditorVisualProbe::step(*h,visual,true);
            const auto held=editor->createComponentSnapshot(editor->getLocalBounds());
            CHECK(diffPiano(active,held)==0); // no autonomous drawing for a held note
            const auto mutedWet=visual;
            auto dryValues=defaultValues();dryValues[9]=0.f;
            CHECK(p->applyValues(dryValues));
            HarmonyV2EditorVisualProbe::refresh(*h);
            HarmonyV2EditorVisualProbe::step(*h,mutedWet,true);
            CHECK((HarmonyV2EditorVisualProbe::notes(*h).midi==std::array<int,4>{50,-1,-1,-1}));
            CHECK(saveSnapshot(editor->createComponentSnapshot(editor->getLocalBounds()),"03-lead-only"));
            CHECK(p->applyValues(defaultValues()));HarmonyV2EditorVisualProbe::refresh(*h);
            for(int block=0;block<220;++block){
                b.clear();p->processBlock(b,midi);CHECK(p->readVisual(visual));
                HarmonyV2EditorVisualProbe::step(*h,visual,true);
            }
            CHECK(visual.stems==0&&visual.pitchHz==0.f);
            CHECK(HarmonyV2EditorVisualProbe::notes(*h).midi==PianoNotes{}.midi);
            CHECK(HarmonyV2EditorVisualProbe::notes(*h).first==voiced.first); // hold keyboard range on a breath
            HarmonyV2EditorVisualProbe::step(*h,visual,false); // reset when the stream is stale/stopped
            CHECK(HarmonyV2EditorVisualProbe::notes(*h)==PianoNotes{});
            const auto silent=editor->createComponentSnapshot(editor->getLocalBounds());
            CHECK(diffPiano(snapshot,silent)==0);
            CHECK(saveSnapshot(silent,"04-return-to-idle"));
            auto extreme=defaultValues();extreme[3]=-12.f;extreme[4]=-1.f;extreme[5]=1.f;extreme[6]=1.f;extreme[9]=1.f;extreme[10]=-24.f;extreme[7]=2000.f;extreme[8]=2100.f;
            CHECK(p->applyValues(extreme));HarmonyV2EditorVisualProbe::refresh(*h);
            const auto range=editor->createComponentSnapshot(editor->getLocalBounds());
            CHECK(saveSnapshot(range,"05-control-extremes"));
            for(const auto& r:layout::lcds)CHECK(diffRect(silent,range,r)>12);
            CHECK(p->applyValues(defaultValues()));
        }
    }
    p->releaseResources();q->releaseResources();
    // Fast chord fallback is independent of the slower key; no identity leaks.
    HarmonyMusicGuide guide;guide.prepare(48000);guide.select(99);
    guide.observe(98,{0,0,.4f},{0,0,.4f});CHECK(!guide.read().key.valid()&&!guide.read().chord.valid());
    guide.observe(99,{0,0,.4f},{7,0,.4f});CHECK(guide.fresh(99)&&guide.read().chord.root==7);
    guide.advance(13199);CHECK(guide.fresh(99)&&guide.read().chord.valid());
    guide.advance(1);CHECK(!guide.fresh(99)&&!guide.read().chord.valid()&&guide.read().key.valid());
    guide.advance(58800);CHECK(!guide.read().key.valid());
    guide.observe(99,{0,0,.4f},{0,0,.4f});guide.select(100);
    CHECK(!guide.fresh(99)&&!guide.read().key.valid()&&!guide.read().chord.valid());
    std::cout<<"Harmony V2 native adapter, state, ACK and editor smoke PASS\n";
}
