// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/BenderProcessor.h"
#include "../../engine/core/LiveChannelFxGraph.h"
#include <iostream>
#include <cstdlib>
using namespace arsonmix::bender;
using armix::builtin_fx::BenderProcessor;
using armix::builtin_fx::BenderNativeEditor;
using armix::mixer::LiveChannelFxGraph;
static void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<"\n";std::exit(1);}}
int main(){
 juce::ScopedJuceInitialiser_GUI init;
 auto owner=std::make_unique<BenderProcessor>();auto& p=*owner;
 p.prepareToPlay(48000,128);
 check(p.isReady()&&p.getLatencySamples()==0&&p.hasEditor(),"prepare");
 LiveChannelFxGraph::FxInstance slot(std::move(owner),BenderProcessor::catalogIdentity,"FLUX",128);
 check(slot.nativeControl&&slot.continuousBypassProcessing,"native graph lease");
 NativeCore reference;check(reference.prepare(48000,128),"reference");
 auto* editor=dynamic_cast<BenderNativeEditor*>(p.createEditorAndMakeActive());
 check(editor&&editor->artworkReady()&&editor->getWidth()==901&&editor->getHeight()==416,"V3.6 compact artwork");
 juce::Slider* pitch=nullptr;juce::Button* expand=nullptr;juce::Button* power=nullptr;juce::Button* close=nullptr;
 for(int i=0;i<editor->getNumChildComponents();++i){auto* c=editor->getChildComponent(i);
  if(auto* s=dynamic_cast<juce::Slider*>(c);s&&s->getName()=="Pitch")pitch=s;
  if(auto* b=dynamic_cast<juce::Button*>(c)){if(b->getName()=="Edit Motion")expand=b;if(b->getName()=="FX power")power=b;if(b->getComponentID()=="flux.close")close=b;}
 }
 check(pitch&&expand&&power&&close,"native controls and internal close");
 // Exercise the exact Figma-export menu renderer without a desktop modal.
 {using namespace armix::builtin_fx::bender_ui;juce::Image menu(juce::Image::ARGB,210,218,true);juce::Graphics g(menu);
  auto& skin=hardwareMenuSkin();skin.drawPopupMenuBackground(g,210,218);
  skin.drawPopupMenuItem(g,{5,5,200,26},false,true,false,true,false,"Warm Vocal",{},nullptr,nullptr);
  skin.drawPopupMenuItem(g,{5,31,200,26},false,true,true,false,false,"Deep Voice",{},nullptr,nullptr);
  check(menu.getPixelAt(12,18)!=menu.getPixelAt(12,44),"selected and hover artwork distinct");
  check(menu.getPixelAt(105,100).getAlpha()>0,"menu shell filled");
 }
 check(close->getBounds()==armix::builtin_fx::bender_ui::rect(1667,21,82,78),"close geometry");
 const auto compact=editor->createComponentSnapshot(editor->getLocalBounds());check(compact.isValid()&&compact.getWidth()==901&&compact.getHeight()==416,"compact plate snapshot");
 // The real editor includes the settings button; menu action uses the same
 // bounded ViewModel transaction tested headlessly.
 bool settingsFound=false;
 for(int i=0;i<editor->getNumChildComponents();++i)
  if(auto* b=dynamic_cast<juce::Button*>(editor->getChildComponent(i));b&&b->getName()=="Settings")settingsFound=true;
 check(settingsFound,"manual tempo menu control");
 expand->onClick();check(editor->getHeight()==661,"expanded");
 check(editor->createComponentSnapshot(editor->getLocalBounds()).isValid(),"expanded render");
 expand->onClick();check(editor->getHeight()==416,"collapse");
 const auto collapsed=editor->createComponentSnapshot(editor->getLocalBounds());check(collapsed.isValid()&&collapsed.getBounds()==compact.getBounds(),"compact restored geometry");
 for(int x=0;x<compact.getWidth();x+=7)for(int y=400;y<416;++y)check(compact.getPixelAt(x,y)==collapsed.getPixelAt(x,y),"compact lower chassis stable");
 struct TestHost:juce::DocumentWindow{bool closed=false;TestHost():DocumentWindow("FLUX test",juce::Colours::black,0,false){}void closeButtonPressed()override{closed=true;setVisible(false);}} host;
 host.setUsingNativeTitleBar(false);host.setTitleBarHeight(0);host.setContentNonOwned(editor,true);close->onClick();check(host.closed&&p.getActiveEditor()==editor,"internal close hides only editor");host.clearContentComponent();
 bool bypass=false;editor->bindHostPower([&](bool v){bypass=v;return true;},[&]{return bypass?1:0;});
 std::array<float,128> l{},r{},x{},y{};std::uint64_t sample=0;bool changed=false;
 auto block=[&](bool compare){
  for(int j=0;j<128;++j,++sample){l[j]=x[j]=float(.18*std::sin(sample*.024)+.045*std::sin(sample*.072));r[j]=y[j]=.6f*l[j];}
  slot.render(l.data(),r.data(),128,bypass);check(reference.render(x.data(),y.data(),128),"reference render");
  check(p.stateSnapshotQuiescent()&&!slot.processFaulted(),"real graph ACK and health");
  for(int j=0;j<128;++j){check(std::isfinite(l[j])&&std::isfinite(r[j]),"finite PCM");if(compare){check(std::abs(l[j]-x[j])<1e-6f&&std::abs(r[j]-y[j])<1e-6f,"graph PCM reference parity");changed|=std::abs(l[j]-float(.18*std::sin((sample-128+j)*.024)+.045*std::sin((sample-128+j)*.072)))>1e-3f;}}
 };
 for(int k=0;k<24;++k)block(true);
 pitch->setValue(7.,juce::sendNotificationSync);
 check(!p.stateSnapshotQuiescent(),"UI intent pending before callback");
 check(reference.port.submit(p.core().port.requested()),"reference state");
 changed=false;for(int k=0;k<48;++k)block(true);check(changed,"real changed PCM");
 juce::MemoryBlock saved;p.getStateInformation(saved);check(saved.getSize()==296,"FLX1 snapshot");
 check(!p.restoreUnpublishedState(saved.getData(),int(saved.getSize())),"sealed restore rejected");
 power->onClick();check(bypass,"retained power intent");
 pitch->setValue(-5.,juce::sendNotificationSync);check(reference.port.submit(p.core().port.requested()),"bypass reference");for(int k=0;k<24;++k)block(false);
 power->onClick();check(!bypass,"power wake");for(int k=0;k<32;++k)block(false);block(true);
 p.editorBeingDeleted(editor);delete editor;check(!p.getActiveEditor(),"close");
 editor=dynamic_cast<BenderNativeEditor*>(p.createEditorAndMakeActive());check(editor&&editor->artworkReady(),"reopen");p.editorBeingDeleted(editor);delete editor;
 std::cout<<"FLUX V3.6 real insert smoke PASS\n";return 0;
}
