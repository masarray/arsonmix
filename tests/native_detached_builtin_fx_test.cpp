// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/NativeDetachedBuiltInFx.h"
#include "../src/NativeLogicalMixerWorkspace.h"
#include "../src/NativeMixerSessionFxRestore.h"
#include "../src/NativeMixerSessionStore.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include <cstdlib>
#include <iostream>

using namespace armix;
using namespace armix::builtin_fx;
namespace {
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
template<class C>
C& control(juce::Component& c,const juce::String& id){
    const auto find=[&](auto&& self,juce::Component& root)->C*{
        if(root.getComponentID()==id)return dynamic_cast<C*>(&root);
        for(auto* child:root.getChildren())if(auto* found=self(self,*child))return found;
        return nullptr;
    };
    auto* result=find(find,c);if(!result){std::cerr<<id<<'\n';check(false,"actual editor control not found");}return *result;
}
void click(juce::Component& c,const juce::String& id){auto& b=control<juce::Button>(c,id);check(b.isEnabled(),"actual button is enabled");b.onClick();}
void adjust(juce::Component& c,const char* id,double v){
    auto& slider=control<juce::Slider>(c,id);check(slider.isEnabled(),"actual slider is enabled");
    slider.setValue(v,juce::sendNotificationSync);
}
struct RoundTrip {
    session::NativeLogicalMixerWorkspace workspace;
    const mixer::ChannelId channel{1};
    juce::AudioPluginFormatManager formats;
    juce::File folder;
    storage::BuiltInFxUserPresetStore presets;
    std::uint64_t sequence=0;
    bool mayEdit=true;
    explicit RoundTrip(juce::File root):folder(std::move(root)),presets(folder){
        check(folder.createDirectory().wasOk(),"temporary workspace");
    }
    juce::var request(const char* op,juce::var payload){
        auto o=std::make_unique<juce::DynamicObject>();
        o->setProperty("operation",op);o->setProperty("workspaceToken",workspace.workspaceToken());
        o->setProperty("baseRevision",juce::String(std::to_string(workspace.revision())));
        o->setProperty("channelId",juce::String(std::to_string(channel.value)));
        o->setProperty("payload",std::move(payload));return juce::var(o.release());
    }
    void add(const char* catalog){
        juce::var payload(new juce::DynamicObject());
        auto* dto=payload.getDynamicObject();
        dto->setProperty("catalogId",catalog);
        dto->setProperty("slot",int(workspace.document().roster.find(channel)->insertCatalogIds.size()));
        check(workspace.apply(request("ADD_FX_REFERENCE",payload)).accepted,"document-only rack insertion");
    }
    void toggle(std::size_t slot){
        juce::var payload(new juce::DynamicObject());
        payload.getDynamicObject()->setProperty("slot",int(slot));
        payload.getDynamicObject()->setProperty("enabled",!workspace.slotFxBypassed(channel,slot,workspace.storedFx(channel,slot)));
        check(workspace.apply(request("SET_FX_SLOT_BYPASS",payload)).accepted,"accepted metadata-only bypass");
    }
    session::StoredInsert insert(std::size_t slot)const{
        session::StoredInsert i;
        if(auto* it=workspace.storedFx(channel,slot))i=*it;
        else {i.channel=channel;i.slot=slot;i.catalogId=workspace.document().roster.find(channel)->insertCatalogIds[slot].c_str();}
        return i;
    }
    std::unique_ptr<juce::AudioProcessor> prepare(std::size_t slot){
        auto i=insert(slot);
        const auto it=std::find_if(workspace.states().begin(),workspace.states().end(),[&](const auto& x){return x.sha256==i.sha256;});
        std::unique_ptr<juce::AudioProcessor> p;
        check(session::NativeMixerSessionFxRestore::prepareProcessor(i,it==workspace.states().end()?nullptr:&*it,formats,48000.,128,p).isEmpty(),
              "real unpublished processor restored from canonical registry");
        return p;
    }
    ui::HostedAudioEditor open(juce::AudioProcessor& p,std::size_t slot){
        auto editor=ui::createHostedAudioEditor(p);
        check(bool(editor),"production native editor factory");
        check(ui::detached_fx::bind(*editor,p,presets,{
            []{return true;},[this]{return mayEdit;},[this,slot]{
                return workspace.slotFxBypassed(channel,slot,workspace.storedFx(channel,slot))?
                    ui::BuiltInFxBypass::insert:ui::BuiltInFxBypass::none;
            },[this,slot]{toggle(slot);},
            []{return std::vector<ui::detached_fx::Context::Source>{{9007199254741099ULL,"Backing Music"}};},
            "Voice / OFFLINE"
        },sequence),"same detached binding as app");
        return editor;
    }
    void persist(std::size_t slot,juce::AudioProcessor& p){
        juce::MemoryBlock bytes;p.getStateInformation(bytes);
        check(!bytes.isEmpty()&&workspace.saveFx(insert(slot),bytes),"accepted serialized state copied into exact rack slot");
    }
};
}

int main(){
    juce::ScopedJuceInitialiser_GUI gui;
    RoundTrip r(juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("arsonmix-fx-offline-","",false));
    for(const auto* id:{ChannelHarmonyProcessor::catalogIdentity,KeyControlProcessor::catalogIdentity,
                       AntiNoizProcessor::catalogIdentity,EnhancerProcessor::catalogIdentity,LimiterProcessor::catalogIdentity})r.add(id);
    using Store=session::NativeMixerSessionStore;
    // Rehydrate a legacy Harmony v1 state (before Guide and Doubler were serialized).
    {
        auto p=r.prepare(0);juce::MemoryBlock v1;p->getStateInformation(v1);
        v1.setSize(37);static_cast<char*>(v1.getData())[4]=1;
        check(r.workspace.saveFx(r.insert(0),v1),"legacy Harmonice blob");
        const auto file=r.folder.getChildFile("legacy-webview.smix");
        check(Store::writeFile(file,r.workspace.document(),r.workspace.states()).isEmpty(),"write legacy codec state");
        session::MixerSessionDocument doc;std::vector<shows::BinaryState> states;
        check(Store::readFile(file,doc,states).isEmpty()&&states.size()==1&&states.front().bytes.getSize()==37,
            "open stored legacy Harmonice without an interface");
        check(r.workspace.load(std::move(doc),std::move(states)),"admit logical state only");
    }
    {
        auto p=r.prepare(0);auto e=r.open(*p,0);
        click(*e,"harm.note-3");click(*e,"harm.source");
        click(*e,"harm.source-9007199254741099");
        adjust(*e,"harm.dial-2",63);
        r.persist(0,*p);
        const auto& h=static_cast<ChannelHarmonyProcessor&>(*p);
        check(h.acceptedSettings().key==3&&h.acceptedSettings().guideChannelId==9007199254741099ULL,"legacy v1 note/Guide exact ID");
    }
    {
        auto p=r.prepare(1);auto e=r.open(*p,1);click(*e,"key.up");click(*e,"key.power");
        r.mayEdit=false;control<juce::Button>(*e,"key.up").onClick();r.mayEdit=true;
        check(static_cast<KeyControlProcessor&>(*p).acceptedKey()==1,"KeyControl offline ACK and no edit while session busy");
        r.persist(1,*p);
    }
    {
        auto p=r.prepare(2);auto e=r.open(*p,2);
        const auto before=static_cast<AntiNoizProcessor&>(*p).acceptedSettings();
        adjust(*e,"an.pause-threshold",-41);
        const auto after=static_cast<AntiNoizProcessor&>(*p).acceptedSettings();
        check(std::abs(after.manual.thresholdDb+41.f)<.001f,"detached Expander applies via the production editor");
        check(!control<juce::Slider>(*e,"an.denoise-threshold").isEnabled()&&after.noiseOffsetDb==before.noiseOffsetDb&&
              after.spectralManual==before.spectralManual&&!control<juce::Button>(*e,"an.learn").isEnabled()&&
              !control<juce::Button>(*e,"an.audition").isEnabled(),"offline editing cannot fake a learned profile or audition");
        r.persist(2,*p);
    }
    {
        auto p=r.prepare(3);auto e=r.open(*p,3);
        adjust(*e,"detail",.81);
        // Deliberately no timer tick before closing.
        e.reset();r.persist(3,*p);
    }
    {
        auto p=r.prepare(4);auto e=r.open(*p,4);
        adjust(*e,"limiter.gain",7.2);
        check(!control<juce::Button>(*e,"limiter.analysis.reset").isEnabled(),"no fake offline analysis");
        r.persist(4,*p);
    }
    const auto file=r.folder.getChildFile("legacy-offline-edited.smix");
    check(Store::writeFile(file,r.workspace.document(),r.workspace.states()).isEmpty(),"real portable .smix write");
    session::MixerSessionDocument doc;
    std::vector<shows::BinaryState> states;
    check(Store::readFile(file,doc,states).isEmpty()&&doc.logicalOnly&&states.size()==5,"fresh archive read, no PCM admission");
    check(r.workspace.load(std::move(doc),std::move(states)),"load exact saved workspace");
    check(r.workspace.slotFxBypassed(r.channel,1,r.workspace.storedFx(r.channel,1)),"bypass survives save and reload");
    auto harmonic=r.prepare(0);const auto h=static_cast<ChannelHarmonyProcessor&>(*harmonic).acceptedSettings();
    check(h.key==3&&h.guideChannelId==9007199254741099ULL&&std::abs(h.wet-.63f)<.0001f,"Harmonice Guide and wet restore");
    auto pitch=r.prepare(1);check(static_cast<KeyControlProcessor&>(*pitch).acceptedKey()==1,"KeyControl recalled");
    auto noise=r.prepare(2);const auto noiz=static_cast<AntiNoizProcessor&>(*noise).acceptedSettings();
    check(std::abs(noiz.manual.thresholdDb+41.f)<.001f,"Anti Noiz Expander is recalled without a device");
    auto enhance=r.prepare(3);check(std::abs(static_cast<EnhancerProcessor&>(*enhance).accepted().detail-.81f)<.001f,"Enhancer last edit recalled");
    auto limit=r.prepare(4);check(std::abs(static_cast<LimiterProcessor&>(*limit).accepted().settings.gainDb-7.2f)<.001f,"Limiter recalled");
    check(r.folder.deleteRecursively(),"remove temporary workspace");
    std::cout<<"PASS: five native editors consume detached setting receipts and restore old .smix state without a device\n";
}
