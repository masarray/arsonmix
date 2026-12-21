// SPDX-License-Identifier: AGPL-3.0-only
// Match the Windows desktop host include context: GDI exports ::Rectangle.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "../../engine/builtin_fx/OpticProcessor.h"
#include "../../src/NativeFxFaceplateWindow.h"
#include "../../engine/core/LiveChannelFxGraph.h"
#include <iostream>
#include <cstdlib>
#include <thread>
#include <chrono>
using namespace arsonmix::optic;
using armix::builtin_fx::OpticProcessor;
using armix::mixer::LiveChannelFxGraph;
static void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<"\n";std::exit(1);}}
int main(){
 juce::ScopedJuceInitialiser_GUI init;
 auto owner=std::make_unique<OpticProcessor>();auto& p=*owner;
 check(p.getName()=="Voice Changer"&&juce::String(OpticProcessor::catalogIdentity)=="armix.builtin.optic.v1","product name and stable preset identity");
 p.setRateAndBufferSizeDetails(48000,128);p.prepareToPlay(48000,128);
 check(p.isReady()&&p.getLatencySamples()==1536&&p.hasEditor(),"prepare");
 // The same real retained insert class used by native and legacy mixer.
 // Do NOT call consumeRealtimeEdits manually; that was the old false PASS.
 LiveChannelFxGraph::FxInstance slot(std::move(owner),OpticProcessor::catalogIdentity,"Voice Changer",128);
 check(slot.nativeControl&&slot.continuousBypassProcessing,"native graph lease");
 auto ref=std::make_unique<Core>();check(ref->prepare(48000)&&ref->setSettings(fieldPreset(0)),"reference");
 auto stale=std::make_unique<Core>();check(stale->prepare(48000)&&stale->setSettings(fieldPreset(0)),"stale reference");
 check(armix::builtin_fx::OpticV22Editor::assetsValid(),"original V2.2 asset dimensions and fonts");
 auto* editor=p.createEditorAndMakeActive();check(editor&&editor->getWidth()==900&&editor->getHeight()==590,"approved V2.2 editor");
 auto* optical=dynamic_cast<armix::builtin_fx::OpticV22Editor*>(editor);check(optical!=nullptr,"not temporary FIELD editor");
 optical->bindHostPower([&](bool b){slot.bypassRequested.store(b);return true;},[&]{return slot.bypassRequested.load()?1:0;});
 p.setMetering(true);
 auto find=[&](const char* id)->juce::Component*{
  const auto search=[&](auto&& self,juce::Component& parent)->juce::Component*{
   for(int i=0;i<parent.getNumChildComponents();++i){auto* child=parent.getChildComponent(i);if(child->getComponentID()==id)return child;if(auto* found=self(self,*child))return found;}return nullptr;
  };return search(search,*editor);
 };
 auto click=[&](const char* id){auto* b=dynamic_cast<juce::Button*>(find(id));check(b&&b->isEnabled()&&bool(b->onClick),"working control");b->onClick();};
 auto screenshot=[&](const char* name){
  optical->refreshDisplay();
  const auto image=editor->createComponentSnapshot(editor->getLocalBounds(),true,1.0f);
  check(image.isValid()&&image.getWidth()==900&&image.getHeight()==590,"assembled native editor raster");
  auto file=juce::File::getCurrentWorkingDirectory().getChildFile(name);file.deleteFile();
  juce::FileOutputStream output(file);juce::PNGImageFormat png;
  check(output.openedOk()&&png.writeImageToStream(image,output),"native screenshot");
 };
 // Scope: real assembled editor pixels and JUCE window client geometry.
 auto* close=find("optic.close");auto* power=find("optic.power");
 check(close&&power&&close->getBounds()==juce::Rectangle<int>(864,27,24,24),"close has a dedicated 24px header slot");
 check(power->getBounds()==juce::Rectangle<int>(834,27,24,24)
       &&close->getBounds().getCentreY()==power->getBounds().getCentreY()
       &&close->getX()-power->getRight()==6,"adjacent shared FX buttons with a 6px gap");
 const auto frame=editor->createComponentSnapshot(editor->getLocalBounds(),true,1.f);
 // Sample bare metal where the obsolete 58x44 power backing used to be.
 // Metal has the same color across this unobstructed part of the header.
 for(int x:{803,811,819})check(frame.getPixelAt(x,39)==frame.getPixelAt(829,39),"no obsolete Power backing retained in native raster");
 for(int x=0;x<900;++x)check(frame.getPixelAt(x,0).getAlpha()==255&&frame.getPixelAt(x,589).getAlpha()==255,"opaque full-bleed chassis edge");
 for(int y=0;y<590;++y)check(frame.getPixelAt(0,y).getAlpha()==255&&frame.getPixelAt(899,y).getAlpha()==255,"opaque side edge");
 check(frame.getPixelAt(0,0).getRed()>100&&frame.getPixelAt(0,589).getRed()>40,"metal gradient reaches the corners");
 screenshot("optic-v22-initial.png");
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
 arsonmix::optic::visual::Frame wave;
 check(p.readVisualFrame(wave)&&wave.input.level>0&&wave.output.level>0,"actual retained PCM produces Liquid Light telemetry");
 optical->refreshDisplay();std::this_thread::sleep_for(std::chrono::milliseconds(60));
 screenshot("optic-v22-liquid-light.png");
 auto liveA=editor->createComponentSnapshot(juce::Rectangle<int>(250,78,490,108),true,1.0f);
 for(int k=0;k<8;++k)block(false,true);
 std::this_thread::sleep_for(std::chrono::milliseconds(35));optical->refreshDisplay();
 auto liveB=editor->createComponentSnapshot(juce::Rectangle<int>(250,78,490,108),true,1.0f);
 bool changedWave=false;
 for(int j=0;j<108&&!changedWave;++j)for(int i=0;i<490;++i)if(liveA.getPixelAt(i,j)!=liveB.getPixelAt(i,j)){changedWave=true;break;}
 check(changedWave,"native LCD pixels evolve with PCM");
 for(std::size_t i:{10u,12u,0u,1u,3u,11u,9u}){
  select(i);check(!p.stateSnapshotQuiescent(),"edit pending before callback");
  check(ref->setSettings(fieldPreset(i)),"reference preset");
  different=false;
  for(int k=0;k<48;++k)block(false,true);
  check(different,"preset audibly changes PCM relative to unchanged Banana engine");
  if(i==12)screenshot("optic-v22-demon.png");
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
 auto* dial=dynamic_cast<juce::Slider*>(find("optic.module.0.amount"));check(dial!=nullptr,"optical amount hitbox");
 dial->setValue(63.5,juce::sendNotificationSync);auto changed=p.port().requested();
 check(std::abs(changed.characterAmount-.635f)<.0001f,"dial writes canonical amount");check(ref->setSettings(changed),"direct dial reference");block(false,true);
 auto* mix=dynamic_cast<juce::Slider*>(find("optic.mix"));check(mix!=nullptr,"mix control");
 mix->setValue(80,juce::sendNotificationSync);changed=p.port().requested();
 check(std::abs(changed.mix-.8f)<.0001f,"mix write");check(ref->setSettings(changed),"direct mix reference");block(false,true);
 const auto original=p.port().requested();
 auto* browser=dynamic_cast<armix::builtin_fx::optic_v22::PresetBox*>(presetsBox);check(browser!=nullptr,"factory browser");
 // Use actual native LookAndFeel and row bounds, not a mock renderer.
 browser->showPopup();check(find("optic.library.scrim")->isVisible(),"factory modal scrim");
 auto* row=dynamic_cast<juce::TextButton*>(find("optic.voice.0"));
 auto* favorite=dynamic_cast<juce::TextButton*>(find("optic.favorite.0"));
 check(row&&favorite&&bool(row->getProperties()["optic.library.flat"]),"planar native library row");
 const auto nr=armix::builtin_fx::optic_v22::libraryNameBounds(row->getWidth(),row->getHeight());
 const auto dr=armix::builtin_fx::optic_v22::libraryDescriptorBounds(row->getWidth(),row->getHeight());
 check(nr.getCentreY()==dr.getCentreY()&&nr.getRight()<=dr.getX()&&dr.getRight()<=favorite->getX()-row->getX(),"preset columns aligned, no favorite overlap");
 const auto beforeHover=encodeWords(p.port().requested());
 juce::Image idle(juce::Image::ARGB,row->getWidth(),row->getHeight(),true),hover(idle.createCopy());
 {juce::Graphics g(idle);row->getLookAndFeel().drawButtonBackground(g,*row,juce::Colours::black,false,false);}
 {juce::Graphics g(hover);row->getLookAndFeel().drawButtonBackground(g,*row,juce::Colours::black,true,false);}
 const auto normal=idle.getPixelAt(row->getWidth()/2,row->getHeight()-2),lit=hover.getPixelAt(row->getWidth()/2,row->getHeight()-2);
 check(lit.getGreen()>normal.getGreen()&&lit.getBlue()>normal.getBlue(),"hover lights the lower shadow");
 check(encodeWords(p.port().requested())==beforeHover,"hover never auditions or edits sound");
 click("optic.voice.0");click("optic.favorite.0");screenshot("optic-v22-library.png");check(encodeWords(p.port().requested())==encodeWords(fieldPreset(0)),"library live audition");click("optic.library.cancel");check(!find("optic.library.scrim")->isVisible(),"factory modal released");check(encodeWords(p.port().requested())==encodeWords(original),"cancel restores complete snapshot");
 browser->showPopup();click("optic.voice.12");click("optic.library.apply");check(encodeWords(p.port().requested())==encodeWords(fieldPreset(12)),"apply factory voice");click("optic.undo");check(encodeWords(p.port().requested())==encodeWords(original),"undo factory recall");
 click("optic.surprise");check(p.port().requested().character==original.character&&p.port().requested().mix==original.mix&&p.port().requested().outputDb==original.outputDb,"surprise locks and master trim");screenshot("optic-v22-surprise.png");click("optic.surprise.discard");check(encodeWords(p.port().requested())==encodeWords(original),"surprise discard");
 click("optic.advanced");screenshot("optic-v22-advanced.png");click("optic.advanced");
 for(int i=0;i<3;++i){auto* c=dynamic_cast<armix::builtin_fx::optic_v22::PresetBox*>(find(("optic.module."+juce::String(i)+".choice").toRawUTF8()));check(c!=nullptr,"optical module selector");c->showPopup();
  auto* panel=find("optic.module.library");check(panel&&panel->isVisible()&&panel->getBounds()==juce::Rectangle<int>(49+278*i,174,246,274),"approved selector overlay");
  check(panel->getNumChildComponents()==1&&panel->getChildComponent(0)->getName()=="Voice Changer module library","public module accessibility name");
  const auto file="optic-v22-module-"+juce::String(i)+".png";screenshot(file.toRawUTF8());check(editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)),"selector escape");check(!panel->isVisible(),"selector dismissed");}
 check(encodeWords(p.port().requested())==encodeWords(original),"selector open/cancel leaves sound unchanged");
 click("optic.power");check(slot.bypassRequested.load(),"host slot bypass");block(false,false);click("optic.power");check(!slot.bypassRequested.load(),"host slot enable");
 check(p.meters().serial!=0,"real PCM metering");
 // An owned host closes by hiding; settle audition before the next PCM block.
 optical->setHostVisible(true);browser->showPopup();click("optic.voice.0");
 optical->setHostVisible(false);check(encodeWords(p.port().requested())==encodeWords(original),"host hide cancels preview");
 const auto meterSerial=p.meters().serial;block(false,false);check(p.meters().serial==meterSerial,"hidden editor does not meter");
 check(!p.readVisualFrame(wave),"hidden editor invalidates Liquid Light snapshot");
 // Same chrome policy class as PluginEditorWindow; no OS peer required
 // to assert client bounds and the actual close callback.
 struct TestWindow final:armix::ui::NativeFxFaceplateWindow{
  TestWindow():NativeFxFaceplateWindow("Voice Changer smoke",juce::Colours::black,0,false){}
  void closeButtonPressed()override{setVisible(false);}
 };
 {
  TestWindow w;w.setContentOwnsChrome(true);w.setUsingNativeTitleBar(false);w.setTitleBarHeight(0);w.setResizable(false,false);
  w.setContentNonOwned(editor,true);w.setVisible(true);
  check(w.getLocalBounds()==editor->getBounds()&&w.getWidth()==900&&w.getHeight()==590,"single chassis owns entire client rectangle");
  // JUCE hit testing excludes hidden components. Check real targets only
  // after the editor is visible inside its host window.
  check(editor->getComponentAt(power->getBounds().getCentre())==power,"Power receives caption hit");
  check(editor->getComponentAt(close->getBounds().getCentre())==close,"Close receives caption hit");
  check(editor->getComponentAt(861,39)==editor,"caption gap is not clickable");
  check(editor->getComponentAt(814,39)==editor,"obsolete Power slot is not clickable");
  click("optic.close");check(!w.isVisible(),"header close hides host");
  check(p.getActiveEditor()==editor,"close retains editor registration and processor");
  w.clearContentComponent();
 }
 p.editorBeingDeleted(editor);delete editor;check(!p.getActiveEditor(),"close");
 editor=p.createEditorAndMakeActive();check(editor!=nullptr,"reopen");p.editorBeingDeleted(editor);delete editor;
 std::cout<<"OPTIC GUI -> retained FxInstance -> normal PCM/ACK, latest intent, silent block, rack bypass and editor reopen PASS\n";
 return 0;
}
