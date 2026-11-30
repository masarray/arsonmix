// SPDX-License-Identifier: AGPL-3.0-only
#include "engine/builtin_fx/LimiterProcessor.h"
#include "engine/core/LiveChannelFxGraph.h"
#include <cstdlib>
#include <iostream>
#include <thread>
using armix::builtin_fx::LimiterProcessor;
using armix::builtin_fx::limiter::Prepared;
using armix::builtin_fx::limiter::Core;
using armix::builtin_fx::LimiterEditor;
static void check(bool ok,const char* msg){if(!ok){std::cerr<<"FAIL "<<msg<<'\n';std::abort();}}
static void process(LimiterProcessor& p,juce::AudioBuffer<float>& pcm){
    juce::MidiBuffer midi;
    for(int i=0;i<pcm.getNumSamples();++i){pcm.setSample(0,i,1.5f);pcm.setSample(1,i,-.75f);}
    p.processBlock(pcm,midi);
}
int main(){
    juce::ScopedJuceInitialiser_GUI init;
    LimiterProcessor p;juce::AudioBuffer<float> pcm(2,128);
    p.prepareToPlay(48000,128);check(p.isReady()&&p.getLatencySamples()==0,"prepared zero latency");
    p.sealForRealtime();
    auto s=p.accepted();s.preset=-1;s.settings.ceilingDb=-6;
    check(p.submit(s,true)==LimiterProcessor::Submit::queued,"first edit");
    for(int i=0;i<1000;++i){s.settings.gainDb=float(i%31-12);const auto result=p.submit(s,true);
        check(result==LimiterProcessor::Submit::coalesced||result==LimiterProcessor::Submit::unchanged,"gesture coalesced");}
    check(p.selectPreset(1)==LimiterProcessor::Submit::busy,"discrete barrier");
    check(!p.stateSnapshotQuiescent(),"inflight prevents snapshot");
    process(p,pcm);p.serviceControl();check(p.pending(),"final pending queued");
    process(p,pcm);p.serviceControl();check(p.stateSnapshotQuiescent()&&p.accepted()==s,"final value ACK");
    for(int i=0;i<128;++i)check(std::abs(pcm.getSample(0,i))<=Prepared::make(s.settings,48000)->ceiling(),"active ceiling");
    s.settings.ceilingDb=-12;check(p.submit(s,false)==LimiterProcessor::Submit::queued,"before restart edit");
    process(p,pcm); // ACK deliberately not polled
    p.releaseResources();p.prepareToPlay(96000,128);
    process(p,pcm);check(std::abs(pcm.getSample(0,0))<=Prepared::make(s.settings,96000)->ceiling(),"applied state survived restart");
    p.serviceControl();check(p.accepted()==s,"unpolled ACK accepted");
    auto stale=s;stale.settings.ceilingDb=-24;
    check(p.submit(stale,false)==LimiterProcessor::Submit::queued,"old-rate packet");
    p.releaseResources();p.prepareToPlay(48000,128);process(p,pcm);p.serviceControl();
    check(p.rejected()&&p.accepted()==s,"stale rate rejected");
    check(p.submit(stale,false)==LimiterProcessor::Submit::queued,"timeout packet");
    std::this_thread::sleep_for(std::chrono::milliseconds(1550));p.serviceControl();check(p.timedOut(),"callback timeout");
    process(p,pcm);p.serviceControl();check(p.rejected()&&p.accepted()==s&&p.stateSnapshotQuiescent(),"timeout cancelled before callback");
    auto d=p.delivery();d.profile=5;d.customLufs=-18;d.customDbtp=-2;d.outputLock=true;check(p.setDelivery(d),"delivery");
    check(p.selectPreset(3)==LimiterProcessor::Submit::queued,"preset output lock");
    process(p,pcm);p.serviceControl();
    const auto locked=p.accepted();
    check(locked.preset==3&&locked.settings.gainDb==s.settings.gainDb&&locked.settings.ceilingDb==s.settings.ceilingDb,"locked gain and ceiling");
    check(p.target().lufs==-18&&p.target().dbtp==-2,"advisory target independent");
    juce::MemoryBlock bytes;p.getStateInformation(bytes);check(bytes.getSize()==48,"versioned state");
    LimiterProcessor restored;check(restored.restoreUnpublishedState(bytes.getData(),48),"cold Show restore");
    restored.prepareToPlay(44100,128);check(restored.accepted()==locked&&restored.target().lufs==-18,"state roundtrip");
    check(!restored.restoreUnpublishedState(bytes.getData(),47),"invalid bytes rejected");
    p.onRealtimeBypass(true,true);
    auto bypassEdit=locked;bypassEdit.settings.ceilingDb=-3;
    check(p.submit(bypassEdit,false)==LimiterProcessor::Submit::queued,"bypassed edit");
    p.consumeRealtimeEdits();p.serviceControl();check(p.accepted()==bypassEdit,"bypassed ACK");
    p.onRealtimeBypass(false,false);process(p,pcm);
    check(std::abs(pcm.getSample(0,0))<=Prepared::make(bypassEdit.settings,48000)->ceiling(),"bypass reentry bound");
    auto slot=std::make_shared<LimiterProcessor::Analysis>();slot->setWorkerAvailable(true);slot->prepare(48000);
    p.bindAnalysis(slot);check(p.openAnalysis()&&p.pinAnalysis(true),"pin");
    p.closeAnalysis();check(slot->active(),"pinned after close");check(p.pinAnalysis(false),"unpin");p.closeAnalysis();check(!slot->active(),"released unpinned");
    // Actual host lease render, including active and bypassed mailbox ownership.
    auto owned=std::make_unique<LimiterProcessor>();
    owned->setRateAndBufferSizeDetails(48000,128);owned->prepareToPlay(48000,128);
    auto* host=owned.get();
    armix::mixer::LiveChannelFxGraph::FxInstance fx(std::move(owned),LimiterProcessor::catalogIdentity,"Limiter",128);
    std::array<float,128> l{},r{};
    auto render=[&]{l.fill(1.5f);r.fill(-.75f);fx.render(l.data(),r.data(),128);};
    auto edit=host->accepted();edit.settings.ceilingDb=-9;
    check(host->submit(edit,false)==LimiterProcessor::Submit::queued,"host active submit");
    render();host->serviceControl();check(host->accepted()==edit,"host active ACK");
    check(std::abs(l.back())<=Prepared::make(edit.settings,48000)->ceiling(),"host active ceiling");
    fx.bypassRequested.store(true);
    for(int i=0;i<64;++i)render();
    edit.settings.ceilingDb=-12;
    check(host->submit(edit,false)==LimiterProcessor::Submit::queued,"host bypass submit");
    render();host->serviceControl();check(host->accepted()==edit&&l.back()==1.5f,"host bypass ACK and dry");
    fx.bypassRequested.store(false);for(int i=0;i<64;++i)render();
    check(std::abs(l.back())<=Prepared::make(edit.settings,48000)->ceiling(),"host wet reentry");
    // Real JUCE editor construction/destruction, no mock UI or new DSP.
    for(unsigned i=0;i<200;++i){auto* editor=restored.createEditorIfNeeded();check(editor&&editor->getWidth()==640&&editor->getHeight()==384,"editor geometry");
        restored.editorBeingDeleted(editor);delete editor;}
    std::cout<<"PASS native processor ACK/coalescing/barriers/restart/cancel/Show/bypass/pin + 200 actual JUCE editor cycles\n";
}
