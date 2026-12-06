// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/MultibandProcessor.h"
#include "../../engine/core/LiveChannelFxGraph.h"
#include <iostream>
#include <cstdlib>
using armix::builtin_fx::MultibandProcessor;
using armix::builtin_fx::MultibandV41Editor;
using armix::mixer::LiveChannelFxGraph;
static void check(bool ok,const char* msg){if(!ok){std::cerr<<"FAIL: "<<msg<<"\n";std::exit(1);}}
int main(){
 juce::ScopedJuceInitialiser_GUI gui;
 auto owner=std::make_unique<MultibandProcessor>();auto& p=*owner;
 p.prepareToPlay(48000,128);check(p.isReady()&&p.getLatencySamples()==0,"prepare");
 LiveChannelFxGraph::FxInstance slot(std::move(owner),MultibandProcessor::catalogIdentity,"Multiband Dynamics",128);
 check(slot.nativeControl&&slot.continuousBypassProcessing,"retained graph");
 auto* editor=dynamic_cast<MultibandV41Editor*>(p.createEditorAndMakeActive());
 check(editor&&editor->getWidth()==1040&&editor->getHeight()==560&&editor->assetsValid(),"native faceplate and hardware assets");
 editor->bindHostPower([&](bool b){slot.bypassRequested.store(b);return true;},[&]{return slot.bypassRequested.load()?1:0;});
 editor->setHostVisible(true);
 auto find=[&](const char* id)->juce::Component*{
  for(int i=0;i<editor->getNumChildComponents();++i){auto* c=editor->getChildComponent(i);if(c->getComponentID()==id)return c;}return nullptr;
 };
 auto click=[&](const char* id){auto* b=dynamic_cast<juce::Button*>(find(id));check(b&&b->isEnabled()&&bool(b->onClick),"button");b->onClick();};
 auto screenshot=[&](const char* name){
  auto image=editor->createComponentSnapshot(editor->getLocalBounds(),true,1.f);
  check(image.isValid()&&image.getWidth()==1040&&image.getHeight()==560,"native screenshot");
  auto file=juce::File::getCurrentWorkingDirectory().getChildFile(name);file.deleteFile();
  juce::FileOutputStream stream(file);juce::PNGImageFormat png;
  check(stream.openedOk()&&png.writeImageToStream(image,stream),"write screenshot");
 };
 std::array<float,128> l{},r{};std::uint64_t sample=0;
 auto block=[&](bool bypass){
  for(int i=0;i<128;++i,++sample){l[i]=float(.16*std::sin(sample*.032)+.12*std::sin(sample*.22));r[i]=-.7f*l[i];}
  slot.render(l.data(),r.data(),128,bypass);
  check(!slot.processFaulted(),"graph PCM");
  for(int i=0;i<128;++i)check(std::isfinite(l[i])&&std::isfinite(r[i]),"finite PCM");
  p.serviceControl();
 };
 screenshot("multiband-v41-selected.png");
 const auto neutral=p.requested();click("multiband.band.2");check(p.requested()==neutral,"navigation is audio-neutral");
 auto* ratio=dynamic_cast<juce::Slider*>(find("multiband.slider.0"));
 check(ratio!=nullptr,"ratio control");
 ratio->setValue(.55,juce::sendNotificationSync);
 check(p.requested().band[2].compressor.ratio>1.&&p.requested()!=neutral,"live canonical edit");
 for(int i=0;i<24;++i)block(false);
 check(p.stateSnapshotQuiescent()&&p.accepted()==p.requested(),"graph ACK");
 armix::builtin_fx::multiband::Binding::Snapshot meter;check(p.pollMeter(meter)&&meter.meter.frames>0,"actual PCM telemetry");
 juce::MemoryBlock saved;p.getStateInformation(saved);check(saved.getSize()>0,"accepted state capture");
 click("multiband.all");screenshot("multiband-v41-all.png");click("multiband.all");
 click("multiband.solo.2");check(p.requested().soloMask!=0,"solo edit");
 editor->setHostVisible(false);check(p.requested().soloMask==0,"hidden editor clears audition");
 for(int i=0;i<16;++i)block(false);
 editor->setHostVisible(true);
 click("multiband.power");check(slot.bypassRequested.load(),"host bypass");
 for(int i=0;i<16;++i)block(true);
 click("multiband.power");check(!slot.bypassRequested.load(),"host enable");
 for(int i=0;i<16;++i)block(false);
 p.editorBeingDeleted(editor);delete editor;
 check(p.getActiveEditor()==nullptr,"editor deletion");
 editor=dynamic_cast<MultibandV41Editor*>(p.createEditorAndMakeActive());check(editor&&editor->assetsValid(),"reopen");p.editorBeingDeleted(editor);delete editor;
 std::cout<<"Multiband native V4.1 retained FX smoke PASS\n";
}
