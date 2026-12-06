// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/OpticProcessor.h"
#include <iostream>
int main(){
 juce::ScopedJuceInitialiser_GUI init;
 armix::builtin_fx::OpticProcessor p;
 p.setRateAndBufferSizeDetails(48000,128);p.prepareToPlay(48000,128);
 if(!p.isReady()||p.getLatencySamples()!=1536||!p.hasEditor())return 1;
 if(!p.port().recall(12)||p.stateSnapshotQuiescent())return 2;
 p.consumeRealtimeEdits();if(!p.stateSnapshotQuiescent())return 3;
 juce::MemoryBlock saved;p.getStateInformation(saved);if(saved.getSize()!=44)return 4;
 p.sealForRealtime();if(p.restoreUnpublishedState(saved.getData(),int(saved.getSize())))return 5;
 juce::AudioBuffer<float> buffer(2,128);juce::MidiBuffer midi;
 for(int i=0;i<64;++i){for(int n=0;n<128;++n){float v=float(.2*std::sin((i*128+n)*.025));buffer.setSample(0,n,v);buffer.setSample(1,n,v);}
  p.processBlock(buffer,midi);for(int c=0;c<2;++c)for(int n=0;n<128;++n)if(!std::isfinite(buffer.getSample(c,n)))return 6;}
 for(int i=0;i<2;++i){auto* editor=p.createEditorAndMakeActive();if(!editor||editor->getWidth()!=684||editor->getHeight()!=354)return 7;p.editorBeingDeleted(editor);delete editor;if(p.getActiveEditor())return 8;}
 std::cout<<"OPTIC JUCE native processor/state/editor lifecycle PASS\n";
 return 0;
}
