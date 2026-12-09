// SPDX-License-Identifier: AGPL-3.0-only
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../engine/lms/LiveSpeakerOutputStage.h"
#include "../engine/lms/OfflineSpeakerEditor.h"
#include <cassert>
#include <cstdio>
using namespace armix::lms;
int main(){
    LiveSpeakerOutputStage stage;auto d=OfflineSpeakerEditor::newStereoFourWay();
    std::vector<LiveSpeakerOutputStage::Route> routes{{"OUT-1","device:physical4",2,false},{"OUT-8","device:physical9",3,false}};
    assert(stage.submit(7,48000.,256,4,d,routes));stage.poll(7);
    std::array<float,256> l{},r{};l.fill(.2f);r.fill(.1f);
    std::array<std::array<float,256>,4> buf{};std::array<float*,4> hw{};
    for(int i=0;i<4;++i){buf[i].fill(.77f);hw[i]=buf[i].data();}
    LiveSpeakerOutputStage::Occupied occupied;occupied.set(0);occupied.set(1);
    auto render=[&](std::uint64_t epoch=7,bool allow=true){LiveSpeakerOutputStage::Render lease(stage,epoch,allow);lease.process(l.data(),r.data(),hw.data(),4,256,occupied);};
    for(int i=0;i<40;++i)render();
    assert(buf[0].back()==.77f&&buf[1].back()==.77f&&std::abs(buf[2].back()-.2f)<.001f);
    assert(stage.readback(7).frames>0&&!stage.readback(7).pending&&!stage.readback(7).failed);
    occupied.set(2);buf[2].fill(.42f);render();
    assert(buf[2].back()==.42f&&stage.readback(7).status[2]==LiveSpeakerOutputStage::Status::occupied);
    occupied.reset(2);render();assert(std::abs(buf[2].back()-.2f)<.001f);
    // A hot trim must retain a live delay ring, not allocate a new cold
    // crossover/PEQ/delay graph. Warm 100 ms of history first.
    d.outputs[0].delayMs=100.;assert(stage.updateDesign(d));stage.poll(7);
    for(int i=0;i<50;++i)render();
    assert(std::abs(buf[2].back()-.2f)<.001f);
    const auto prepared=stage.readback(7).preparedRevision;
    const auto afsScope=stage.afsScope();
    d.outputs[0].gainDb=-6.;assert(stage.updateDesign(d));
    d.outputs[0].gainDb=-12.;assert(stage.updateDesign(d));stage.poll(7);
    assert(stage.readback(7).preparedRevision==prepared&&stage.readback(7).pending);
    render();assert(buf[2].front()>.15f&&stage.readback(7).preparedRevision==prepared);
    assert(stage.readback(7).appliedRevision==stage.readback(7).revision&&!stage.readback(7).pending);
    for(int i=0;i<40;++i)render();
    assert(std::abs(buf[2].back()-.2f*std::pow(10.f,-12.f/20.f))<.001f);
    assert(stage.afsScope()==afsScope); // hot trim retained AFS runtime
    // Adding a muted destination must not fade an unchanged delayed
    // output into an empty delay ring. Assert continuity sample by sample.
    routes.push_back({"OUT-2","device:physical2",1,true});
    assert(stage.updateRoutes(d,routes));stage.poll(7);
    const float expected=.2f*std::pow(10.f,-12.f/20.f);
    for(int block=0;block<40;++block){
        render();
        for(float sample:buf[2])assert(std::abs(sample-expected)<.001f);
    }
    assert(!stage.readback(7).pending);
    // Actual reused compressor operates on the DLMS destination before its limiter.
    d.outputs[0].compressor.enabled=true;d.outputs[0].compressor.settings.thresholdDb=-50.f;d.outputs[0].compressor.settings.ratio=4.f;
    assert(stage.updateDesign(d));stage.poll(7);
    for(int i=0;i<160;++i)render();
    assert(std::abs(buf[2].back())<expected*.95f);
    const auto gr=stage.readback(7).compressorGr[2];
    assert(compressorGrSequence(gr)>0&&compressorGrValue(gr)>0.f);
    assert(stage.readback(7).compressorGr[1]==0);
    d.outputs[0].compressor.enabled=false;assert(stage.updateDesign(d));stage.poll(7);
    for(int i=0;i<80;++i)render();
    assert(std::abs(buf[2].back()-expected)<.001f);
    assert(compressorGrSequence(stage.readback(7).compressorGr[2])>0&&compressorGrValue(stage.readback(7).compressorGr[2])==0.f);
    d.outputs[0].section=3;assert(stage.updateDesign(d));
    buf[2].fill(0.f);render();assert(buf[2].back()==0.f);
    stage.poll(7);render();
    buf[2].fill(.31f);render(8);assert(buf[2].back()==.31f);
    stage.poll(8);assert(stage.routes().empty());
    buf[2].fill(.25f);render();assert(buf[2].back()==.25f);
    std::puts("PASS DLMS primary sink: occupied pin isolation, coalesced gain, route and epoch revocation");
}
