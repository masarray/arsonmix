// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/OpticProcessor.h"
#include "../../engine/core/LiveChannelFxGraph.h"
#include <iostream>
#include <cstdlib>
using namespace arsonmix::optic;
using armix::builtin_fx::OpticProcessor;
using armix::mixer::LiveChannelFxGraph;
static void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<"\n";std::exit(1);}}
int main(){
 juce::ScopedJuceInitialiser_GUI init;
 auto owner=std::make_unique<OpticProcessor>();auto& p=*owner;
 p.setRateAndBufferSizeDetails(48000,128);p.prepareToPlay(48000,128);
 check(p.isReady()&&p.getLatencySamples()==1536&&p.hasEditor(),"prepare");
 // The same real retained insert class used by native and legacy mixer.
 // Do NOT call consumeRealtimeEdits manually; that was the old false PASS.
 LiveChannelFxGraph::FxInstance slot(std::move(owner),OpticProcessor::catalogIdentity,"OPTIC",128);
 check(slot.nativeControl&&slot.continuousBypassProcessing,"native graph lease");
 auto ref=std::make_unique<Core>();check(ref->prepare(48000)&&ref->setSettings(fieldPreset(0)),"reference");
 auto stale=std::make_unique<Core>();check(stale->prepare(48000)&&stale->setSettings(fieldPreset(0)),"stale reference");
 auto* editor=p.createEditorAndMakeActive();check(editor&&editor->getWidth()==684&&editor->getHeight()==354,"editor");
 juce::ComboBox* presetsBox=nullptr;
 for(int i=0;i<editor->getNumChildComponents();++i){
  if(auto* c=dynamic_cast<juce::ComboBox*>(editor->getChildComponent(i));c&&c->getNumItems()==int(presets.size()))presetsBox=c;
 }
 check(presetsBox!=nullptr,"actual GUI preset control");
 std::array<float,128> l{},r{},x{},y{},u{},v{};std::uint64_t sample=0;
 bool different=false;
 auto block=[&](bool bypass,bool compare,bool silence=false){
  for(int j=0;j<128;++j,++sample){l[j]=x[j]=u[j]=silence?0.f:float(.18*std::sin(sample*.024)+.045*std::sin(sample*.087)+.025*std::sin(sample*.41));r[j]=y[j]=v[j]=-.6f*l[j];}
  slot.render(l.data(),r.data(),128,bypass);
  ref->process(x.data(),y.data(),128);stale->process(u.data(),v.data(),128);
  check(p.stateSnapshotQuiescent(),"normal graph render must apply latest edit");
  check(!slot.processFaulted(),"render fault");
  for(int j=0;j<128;++j){
   check(std::isfinite(l[j])&&std::isfinite(r[j]),"finite PCM");
   if(compare){
    check(std::abs(l[j]-x[j])<1e-6f&&std::abs(r[j]-y[j])<1e-6f,"live graph PCM matches current direct engine, not stale preset");
    different|=std::abs(l[j]-u[j])>1e-3f||std::abs(r[j]-v[j])>1e-3f;
   }
  }
 };
 auto select=[&](std::size_t i){
  presetsBox->setSelectedId(int(i)+1,juce::sendNotificationSync);
  check(encodeWords(p.port().requested())==encodeWords(fieldPreset(i)),"GUI writes complete preset");
 };
 for(int k=0;k<32;++k)block(false,true);
 for(std::size_t i:{10u,12u,0u,1u,3u,11u,9u}){
  select(i);check(!p.stateSnapshotQuiescent(),"edit pending before callback");
  check(ref->setSettings(fieldPreset(i)),"reference preset");
  different=false;
  for(int k=0;k<48;++k)block(false,true);
  check(different,"preset audibly changes PCM relative to unchanged Banana engine");
  juce::MemoryBlock saved;p.getStateInformation(saved);check(saved.getSize()==44,"state capture after real block");
  check(!p.restoreUnpublishedState(saved.getData(),int(saved.getSize())),"sealed state restore prohibited");
 }
 // Latest GUI intent wins even if several selections precede one callback.
 select(12);select(10);select(0);check(ref->setSettings(fieldPreset(0)),"coalesced reference");
 block(false,true,true);
 // Real host rack bypass path stays warm and still acknowledges preset.
 for(int k=0;k<32;++k)block(true,false);
 select(12);check(!p.stateSnapshotQuiescent(),"bypassed edit queued");
 check(ref->setSettings(fieldPreset(12)),"bypass reference");
 block(true,false,true);
 for(int k=0;k<32;++k)block(false,false);
 block(false,true);
 p.editorBeingDeleted(editor);delete editor;check(!p.getActiveEditor(),"close");
 editor=p.createEditorAndMakeActive();check(editor!=nullptr,"reopen");p.editorBeingDeleted(editor);delete editor;
 std::cout<<"OPTIC GUI -> retained FxInstance -> normal PCM/ACK, latest intent, silent block, rack bypass and editor reopen PASS\n";
 return 0;
}
