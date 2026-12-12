// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "GuitarRigEditor.h"
#include <iostream>
#include <stdexcept>
#include <memory>
namespace armix::builtin_fx {
struct Forge65RuntimeProbe {
 static void require(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
 static void run(const juce::File& out,const juce::String& source={}){
  require(out.createDirectory().wasOk(),"evidence folder");
  GuitarRigProcessor p;
  p.prepareToPlay(48000.,128);
  auto destroy=[&](juce::AudioProcessorEditor* ptr){if(ptr){p.editorBeingDeleted(ptr);delete ptr;}};
  std::unique_ptr<juce::AudioProcessorEditor,decltype(destroy)> owner(p.createEditorAndMakeActive(),destroy);
  auto& ui=dynamic_cast<GuitarRigEditor&>(*owner);
  ui.stopTimer();ui.setVisible(true);
  require(ui.usesPrecisionChrome()&&ui.getWidth()==1672&&ui.getHeight()==805,"actual embedded V8.2 native art");
  auto hit=[&](juce::Component& c){
   auto* actual=ui.getComponentAt(c.getBounds().getCentre());
   require(c.isVisible()&&c.isEnabled()&&(actual==&c||c.isParentOf(actual)),"real hit target");
  };
  auto click=[&](juce::Button& b){hit(b);require(bool(b.onClick),"live button");b.onClick();};
  auto set=[&](juce::Slider& s,double v){hit(s);s.setValue(v,juce::sendNotificationSync);};
  auto block=[&]{
   juce::AudioBuffer<float> pcm(2,128);juce::MidiBuffer midi;
   for(int i=0;i<128;++i){pcm.setSample(0,i,.18f*std::sin(i*.072f));pcm.setSample(1,i,.14f*std::sin(i*.081f));}
   p.processBlock(pcm,midi);
   for(int c=0;c<2;++c)for(int i=0;i<128;++i)require(std::isfinite(pcm.getSample(c,i)),"finite PCM");
  };
  auto settle=[&]{for(int i=0;i<8;++i){ui.timerCallback();block();}ui.timerCallback();
    require(p.stateSnapshotQuiescent()&&armix::guitarfx::sameTone(p.acceptedProgram(),ui.draft_),"canonical PCM ACK");};
  auto save=[&](const char* name,float scale=1.f){
    auto im=ui.createComponentSnapshot(ui.getLocalBounds(),true,scale);
    require(im.isValid()&&std::abs(im.getWidth()-ui.getWidth()*scale)<=1&&std::abs(im.getHeight()-ui.getHeight()*scale)<=1,"native raster dimensions");
    require(im.getPixelAt(16,16)!=im.getPixelAt(im.getWidth()/2,im.getHeight()/2),"nonblank native raster");
    juce::FileOutputStream stream(out.getChildFile(name));juce::PNGImageFormat png;
    require(stream.openedOk()&&png.writeImageToStream(im,stream),"save real native screenshot");
    if(juce::String(name)=="00-preset-menu.png"||juce::String(name)=="03-pedals-bypassed.png"||juce::String(name)=="07-compact.png"){
     juce::FileOutputStream jpg(out.getChildFile(juce::String(name)+".jpg"));juce::JPEGImageFormat enc;enc.setQuality(.72f);
     require(jpg.openedOk()&&enc.writeImageToStream(im.rescaled(1000,482),jpg),"review raster");
    }
  };
  ui.timerCallback();
  require(ui.opticalPaint_[0]==1.f&&ui.opticalPaint_[1]==0.f&&!ui.opticalTimer_.isTimerRunning(),"initial selection idle");
  require(!ui.observedLive()&&ui.status_.getText()=="DSP OFFLINE"&&ui.meterIn_.state.lit==0&&ui.meterIn_.state.peak==0&&ui.meterIn_.db==-120,"no fake startup PCM");
  auto hostState=GuitarRigEditor::HostOverlay::none;
  ui.bindHostPower([&](bool bypass){hostState=bypass?GuitarRigEditor::HostOverlay::slot:GuitarRigEditor::HostOverlay::none;return true;},[&]{return hostState;});
  click(ui.rigPower_);require(hostState==GuitarRigEditor::HostOverlay::slot,"rig bypass host intent");save("09-global-bypass.png");
  click(ui.rigPower_);require(hostState==GuitarRigEditor::HostOverlay::none,"rig resume host intent");
  click(ui.navButtons_[0]);require(ui.tab_==1&&ui.sliders_[0].isVisible(),"pedals navigation");
  click(ui.focusButtons_[1]);ui.advanceOptics(juce::Time::getMillisecondCounter()+forge66::transitionMs);
  require(ui.opticalPaint_[0]==0.f&&ui.opticalPaint_[1]==1.f,"exclusive drive focus");
  click(ui.navButtons_[3]);require(ui.libraryMenu_.isVisible(),"anchored installed gear drawer");save("08-library.png");click(ui.libraryMenu_.rows_[2]);require(ui.tab_==2&&!ui.libraryMenu_.isVisible(),"library selection opens amp");
  click(ui.studio_);
  require(!ui.sliders_[0].isVisible()&&!ui.driveSlider_.isVisible(),"overview has no phantom knob hit targets");
  require(ui.shell_.ready()&&!ui.preset_.isVisible()&&ui.presetHit_.isVisible(),"custom shell and no native dropdown");
  require(ui.precision_.amp.getWidth()==1596&&ui.precision_.amp.getHeight()==350&&ui.precision_.signature.getWidth()==984,"actual V8.2 asset geometry");
  const auto distinct=[](const juce::Image& a,const juce::Image& b){
   if(a.getWidth()!=b.getWidth()||a.getHeight()!=b.getHeight())return false;
   unsigned different=0;
   for(int y=0;y<a.getHeight();++y)for(int x=0;x<a.getWidth();++x)
    if(a.getPixelAt(x,y)!=b.getPixelAt(x,y))++different;
   return different>unsigned(a.getWidth()*a.getHeight()/100);
  };
  require(distinct(ui.precision_.keyOff,ui.precision_.keyOn)&&distinct(ui.precision_.rigOff,ui.precision_.rigOn)&&distinct(ui.precision_.navOff,ui.precision_.navOn),"V8.2 distinct physical PNG state pairs");
  click(ui.presetHit_);require(ui.presetMenu_.isVisible(),"anchored preset popup");save("00-preset-menu.png");
  click(ui.presetMenu_.rows_[2]);require(!ui.presetMenu_.isVisible()&&ui.selectedPreset_==3,"custom preset selection");settle();
  click(ui.scale_);require(ui.getWidth()==1421&&ui.getHeight()==684,"aspect scale 85 percent");
  click(ui.scale_);require(ui.getWidth()==1170&&ui.getHeight()==564,"aspect scale 70 percent");save("07-compact.png");
  click(ui.scale_);require(ui.getWidth()==1672&&ui.getHeight()==805,"aspect scale returns to full");
  click(ui.presetHit_);require(ui.presetMenu_.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey))&&!ui.presetMenu_.isVisible(),"escape dismisses custom menu");
  click(ui.navButtons_[0]);save("01-pedalboard.png");save("02-pedalboard-150dpi.png",1.5f);
  set(ui.sliders_[0],.37);set(ui.sliders_[1],.25);set(ui.sliders_[2],.60);set(ui.driveSlider_,.70);
  settle();auto edited=p.acceptedProgram();
  require(std::abs(edited.blocks[0].values[0]-.37f)<.001f&&std::abs(edited.blocks[0].values[1]-.25f)<.001f&&std::abs(edited.blocks[0].values[2]-.60f)<.001f&&std::abs(edited.blocks[1].values[0]-.70f)<.001f,"four independent pedal values");
  const bool gateWasOn=p.acceptedProgram().blocks[0].enabled,driveWasOn=p.acceptedProgram().blocks[1].enabled;
  require(ui.stomp_.getToggleState()==gateWasOn&&ui.driveStomp_.getToggleState()==driveWasOn,"initial latched switch readback");
  click(ui.stomp_);click(ui.driveStomp_);
  require(ui.stomp_.getToggleState()==!gateWasOn&&ui.driveStomp_.getToggleState()==!driveWasOn&&p.acceptedProgram().blocks[0].enabled==gateWasOn,"immediate mechanical intent before PCM ACK");
  save("11-pedal-pending.png");settle();
  require(p.acceptedProgram().blocks[0].enabled!=gateWasOn&&p.acceptedProgram().blocks[1].enabled!=driveWasOn,"pedal bypass ACK");
  require(ui.stomp_.getToggleState()==!gateWasOn&&ui.driveStomp_.getToggleState()==!driveWasOn,"mechanical state follows ACK");
  save("03-pedals-bypassed.png");
  click(ui.focusButtons_[2]);
  ui.advanceOptics(juce::Time::getMillisecondCounter()+forge66::transitionMs);
  require(ui.opticalPaint_[0]==0.f&&ui.opticalPaint_[2]==1.f&&!ui.opticalTimer_.isTimerRunning(),"optical selection settles");
  set(ui.sliders_[0],.55);set(ui.sliders_[1],.30);set(ui.sliders_[2],.80);settle();
  require(std::abs(p.acceptedProgram().blocks[2].values[0]-.55f)<.001f&&std::abs(p.acceptedProgram().blocks[2].values[1]-.30f)<.001f&&std::abs(p.acceptedProgram().blocks[2].values[2]-.80f)<.001f,"three amp parameters");save("04-amplifier.png");
  click(ui.ampRocker_);settle();require(!p.acceptedProgram().blocks[2].enabled,"amp power ACK");
  click(ui.focusButtons_[3]);require(!ui.sliders_[0].isVisible()&&!ui.driveSlider_.isVisible(),"no phantom cabinet controls");
  click(ui.power_[3]);settle();require(!p.acceptedProgram().blocks[3].enabled,"cab bypass ACK");save("05-cabinet.png");
  auto bankA=p.acceptedProgram();click(ui.bankButtons_[1]);settle();click(ui.library_[1]);settle();click(ui.bankButtons_[0]);settle();
  require(armix::guitarfx::sameTone(bankA,p.acceptedProgram()),"A/B retained independent tone");
  click(ui.studio_);save("06-return-studio.png");
  const auto savedB=p.acceptedBankProgram(1);juce::MemoryBlock savedBefore;p.getStateInformation(savedBefore);
  click(ui.auditionButtons_[0]);require(p.auditionActive(),"begin isolated audition");
  click(ui.library_[3]);settle();const auto candidate=p.acceptedProgram();
  require(armix::guitarfx::sameTone(candidate,armix::guitarfx::factoryTone(3))&&armix::guitarfx::sameTone(bankA,p.acceptedBankProgram(0)),"live preview does not overwrite bank");
  juce::MemoryBlock during;p.getStateInformation(during);require(during==savedBefore,"preview never persists in session");
  click(ui.bankButtons_[0]);settle();require(p.auditionOriginal()&&armix::guitarfx::sameTone(bankA,p.acceptedProgram()),"audition original PCM ACK");
  click(ui.bankButtons_[1]);settle();require(!p.auditionOriginal()&&armix::guitarfx::sameTone(candidate,p.acceptedProgram()),"audition candidate PCM ACK");save("10-audition.png");
  click(ui.auditionButtons_[1]);settle();require(!p.auditionActive()&&armix::guitarfx::sameTone(bankA,p.acceptedProgram()),"Cancel restores original");
  click(ui.auditionButtons_[0]);click(ui.library_[3]);settle();click(ui.auditionButtons_[0]);settle();
  require(!p.auditionActive()&&p.auditionCanUndo()&&armix::guitarfx::sameTone(candidate,p.acceptedBankProgram(0)),"Keep commits acknowledged candidate");
  click(ui.auditionButtons_[1]);settle();require(!p.auditionCanUndo()&&armix::guitarfx::sameTone(bankA,p.acceptedProgram())&&armix::guitarfx::sameTone(savedB,p.acceptedBankProgram(1)),"Undo and untouched other bank");
  // Real catalog row clicks, audition rollback and GRX1 v3 round-trip.
  using armix::guitarfx::GearCategory;
  click(ui.auditionButtons_[0]);click(ui.navButtons_[3]);click(ui.libraryMenu_.rows_[4]);click(ui.libraryMenu_.rows_[1]);save("12-model-catalog.png");click(ui.libraryMenu_.rows_[2]);settle();
  require(armix::guitarfx::gearId(p.acceptedProgram(),GearCategory::amplifier)==1&&armix::guitarfx::sameTone(bankA,p.acceptedBankProgram(0)),"catalog preview uses PCM not artwork");
  click(ui.auditionButtons_[0]);settle();juce::MemoryBlock modelState;p.getStateInformation(modelState);
  GuitarRigProcessor restored;require(restored.restoreUnpublishedState(modelState.getData(),int(modelState.getSize())),"v3 model restore");
  require(armix::guitarfx::gearId(restored.acceptedProgram(),GearCategory::amplifier)==1,"model ID survives restore");
  click(ui.auditionButtons_[1]);settle();require(armix::guitarfx::sameTone(p.acceptedProgram(),bankA),"model Undo");
  // Native variable topology, real hit targets and existing transaction/PCM path.
  using namespace armix::guitarfx;
  click(ui.boardEdit_);require(ui.dynamicBoardStage(),"dynamic board opens from legacy layout");
  click(ui.boardActions_[2]);const auto compId=ui.boardSelectedId_;settle();
  click(ui.boardActions_[3]);const auto tremId=ui.boardSelectedId_;settle();
  require(p.acceptedProgram().count==6&&compId!=tremId,"two real added pedals");
  click(ui.boardActions_[4]);settle();
  require(blockIndex(p.acceptedProgram(),tremId)<blockIndex(p.acceptedProgram(),compId),"ordered PCM program");
  set(ui.boardKnobs_[0],.73);settle();
  require(std::abs(p.acceptedProgram().blocks[blockIndex(p.acceptedProgram(),tremId)].values[0]-.73f)<.001f,"selected stable ID parameter");
  click(ui.boardSwitch_);settle();require(!p.acceptedProgram().blocks[blockIndex(p.acceptedProgram(),tremId)].enabled,"dynamic pedal bypass");
  const auto midiKey="pedal."+std::to_string(compId)+".p0";
  auto midiIndex=p.midiIndex(midiKey,false);require(midiIndex.has_value(),"dynamic MIDI identity");
  auto fence=std::make_shared<std::atomic<uint64_t>>(1);
  require(p.queueMidiScalar(*midiIndex,.64,fence,1),"dynamic MIDI submit");settle();
  require(std::abs(p.acceptedProgram().blocks[blockIndex(p.acceptedProgram(),compId)].values[0]-.64f)<.001f,"dynamic MIDI accepted after reorder");
  const auto expanded=p.acceptedProgram();juce::MemoryBlock expandedState;p.getStateInformation(expandedState);
  GuitarRigProcessor restoredBoard;require(restoredBoard.restoreUnpublishedState(expandedState.getData(),int(expandedState.getSize())),"v4 topology restore");
  require(sameTone(restoredBoard.acceptedProgram(),expanded)&&restoredBoard.allocatePedalId()>tremId,"stable identity watermark on restore");
  save("13-expanded-board.png");
  // Two drive pedals must own separate algorithmic model parameters.
  click(ui.boardActions_[1]);const auto secondDrive=ui.boardSelectedId_;settle();
  click(ui.navButtons_[3]);click(ui.libraryMenu_.rows_[0]);click(ui.libraryMenu_.rows_[3]);settle();
  require(blockGearId(p.acceptedProgram().blocks[blockIndex(p.acceptedProgram(),secondDrive)])==2&&
          blockGearId(p.acceptedProgram().blocks[blockIndex(p.acceptedProgram(),2)])==0,"independent drive model selection");
  click(ui.boardActions_[6]);settle();require(blockIndex(p.acceptedProgram(),secondDrive)==maxBlocks,"remove second drive");
  click(ui.boardChainHits_[unsigned(firstModuleIndex(expanded,Module::amplifier))]);settle();
  set(ui.sliders_[0],.46);settle();require(std::abs(p.acceptedProgram().blocks[firstModuleIndex(p.acceptedProgram(),Module::amplifier)].values[0]-.46f)<.001f,"amp binding after topology");
  click(ui.boardEdit_);click(ui.boardRows_[unsigned(blockIndex(ui.draft_,tremId))]);click(ui.boardActions_[6]);settle();
  require(blockIndex(p.acceptedProgram(),tremId)==maxBlocks&&!p.midiIndex("pedal."+std::to_string(tremId)+".p0",false),"deleted pedal MIDI target removed");
  click(ui.auditionButtons_[0]);click(ui.boardActions_[2]);settle();click(ui.auditionButtons_[1]);settle();
  require(p.acceptedProgram().count==5,"topology audition Cancel");
  const auto boardBeforeKeep=p.acceptedProgram();click(ui.auditionButtons_[0]);click(ui.boardActions_[3]);settle();const auto kept=p.acceptedProgram();
  click(ui.auditionButtons_[0]);settle();require(sameTone(p.acceptedBankProgram(0),kept),"topology Keep");
  click(ui.auditionButtons_[1]);settle();require(sameTone(p.acceptedProgram(),boardBeforeKeep),"topology Undo");
  click(ui.bankButtons_[1]);settle();require(sameTone(p.acceptedProgram(),savedB),"other bank preserved");
  click(ui.bankButtons_[0]);settle();require(sameTone(p.acceptedProgram(),boardBeforeKeep),"expanded bank restored");
  // Restore baseline A/B for the pre-existing close rollback probe.
  require(p.queueProgram(bankA,p.nextRequestId()),"restore legacy tone after board probe");for(int n=0;n<8;++n){block();p.serviceCompletions();}ui.syncAudibleTone();
  if(ui.boardEditing_)ui.toggleBoardEditor();
  // The 44 px artwork anchor is not the shared Close hitbox.
  constexpr auto closeExtent=armix::ui::FloatingCloseButton::extent;
  auto requireCloseGeometry=[&]{
   const auto bounds=ui.close_.getBounds();
   const auto anchor=ui.scaled82({1602,25,44,44});
   require(bounds.getWidth()==closeExtent&&bounds.getHeight()==closeExtent&&
           bounds.getCentre()==anchor.getCentre()&&anchor.contains(bounds)&&ui.getLocalBounds().contains(bounds),
           "V8.2 canonical Close hitbox stays inside its header anchor");
  };
  requireCloseGeometry();
  for(float x:{20.f,560.f,980.f,1140.f,1260.f,1500.f,1660.f})require(ui.headerDragArea({x,45.f}),"full header drag area");
  require(!ui.headerDragArea({1500,109}),"navigation is not titlebar");
  require(ui.getComponentAt(1500,45)==&ui&&ui.getComponentAt(560,45)==&ui,"right and left background header hit");
  require(ui.presetHit_.owner==&ui&&ui.rigPower_.owner==&ui&&ui.scale_.owner==&ui&&ui.bankButtons_[1].owner==&ui,"interactive header drag owners");
  bool closed=false;ui.bindHostWindow([&]{closed=true;},{});
  ui.setWindowScale(.70f);requireCloseGeometry();hit(ui.close_);
  ui.setWindowScale(1.f);requireCloseGeometry();
  const auto closeAt=ui.close_.getBounds().getCentre();
  require(ui.getComponentAt(ui.close_.getRight()+2,closeAt.y)==&ui,
          "space next to Close still hits draggable background");
  click(ui.close_);require(closed,"host close callback");
  // Offline timeout and quantized unchanged state are tested without sleeping.
  // Consume the final manually rendered restore blocks before simulating inactivity.
  // Otherwise the next UI poll correctly sees a fresh serial and resets the timeout.
  ui.timerCallback();
  require(ui.observedLive()&&ui.lastSerial_==p.observedBlockSerial(),"final PCM receipt before offline timeout");
  ui.lastBlockMs_=juce::Time::getMillisecondCounter()-1000u;ui.timerCallback();
  require(!ui.observedLive()&&ui.meterIn_.state.lit==0&&ui.meterIn_.state.peak==0&&ui.meterIn_.db==-120&&ui.meterOut_.state.lit==0&&ui.meterOut_.state.peak==0&&ui.meterOut_.db==-120&&ui.linkIn_==0&&ui.linkOut_==0,"stale meters and endpoints clear");
  require(p.beginAudition()&&p.queueProgram(candidate,p.nextRequestId()),"preview queued before close");
  owner.reset();
  for(int i=0;i<8;++i){block();p.serviceCompletions();}
  require(!p.auditionActive()&&p.stateSnapshotQuiescent()&&armix::guitarfx::sameTone(p.acceptedProgram(),bankA),"close rollback after pending preview");
  owner.reset(p.createEditorAndMakeActive());auto& reopened=dynamic_cast<GuitarRigEditor&>(*owner);
  reopened.stopTimer();reopened.timerCallback();
  require(!reopened.observedLive()&&armix::guitarfx::sameTone(reopened.draft_,bankA),"reopen retains tone without stale PCM");
  require(out.getChildFile("report.txt").replaceWithText("FORGE_V68_NATIVE_SMOKE_PASS "+source+" | V8.2 approved hardware artwork, contextual editors, ordered pedalboard and library drawer; actual embedded editor; custom preset, resize, canonical close callback, hit targets, seven scalar controls, four module toggles, A/B, PCM ACK, transactional audition/cancel/keep/undo and close rollback, timeout and reopen. No physical device or listening FAT.\n"),"report");
 }
};
}