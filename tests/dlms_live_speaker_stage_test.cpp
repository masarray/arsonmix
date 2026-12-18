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
    auto render=[&](std::uint64_t epoch=7,bool allow=true){
        // Distinct live MAIN samples must survive every DLMS topology, gain,
        // mute, collision and epoch transition bit-for-bit, not just the peak.
        for(int i=0;i<256;++i){buf[0][i]=.31f+i*.001f;buf[1][i]=-.27f-i*.001f;}
        const auto mainL=buf[0],mainR=buf[1];
        LiveSpeakerOutputStage::Render lease(stage,epoch,allow);
        lease.process(l.data(),r.data(),hw.data(),4,256,occupied);
        assert(buf[0]==mainL&&buf[1]==mainR);
    };
    for(int i=0;i<40;++i)render();
    assert(std::abs(buf[2].back()-.2f)<.001f);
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
    // Real source PEQ, one-way stereo, before AFS/crossover. The MAIN input
    // arrays must remain unchanged and bypass must recover exact dry PCM.
    auto source=OfflineSpeakerEditor::newStereoFourWay();source.ways=1;source.crossoverHz.clear();source.outputs.resize(2);
    source.outputs[0].section=source.outputs[1].section=0;
    std::vector<LiveSpeakerOutputStage::Route> stereo{{"OUT-1","test:sourceL",2,false},{"OUT-2","test:sourceR",3,false}};
    assert(stage.submit(8,48000.,256,4,source,stereo));stage.poll(8);
    int clock=0;auto tone=[&]{
        for(int i=0;i<256;++i){l[i]=.2f*float(std::sin(2.*3.14159265358979323846*1000.*double(clock++)/48000.));r[i]=-.5f*l[i];}
        const auto original=l,originalR=r;render(8);assert(l==original&&r==originalR);
    };
    for(int i=0;i<20;++i)tone();
    for(int i=0;i<256;++i)assert(std::abs(buf[2][i]-l[i])<.00001f&&std::abs(buf[3][i]-r[i])<.00001f);
    source.inputPeq={{1000.,1.,-12.,true}};assert(stage.updateDesign(source));stage.poll(8);
    for(int i=0;i<80;++i)tone();
    const float scale=std::pow(10.f,-12.f/20.f);
    for(int i=0;i<256;++i){assert(std::abs(buf[2][i]-l[i]*scale)<.0001f);assert(std::abs(buf[3][i]-r[i]*scale)<.0001f);}
    source.outputs[0].limiterEnabled=true;source.outputs[0].ceilingDbfs=-30.;stage.setLimiterTap(2);assert(stage.updateDesign(source));stage.poll(8);
    for(int i=0;i<40;++i)tone();
    const auto limit=LimiterHistory::decode(stage.readback(8).limiterMeter[2]);
    assert(limit.valid&&limit.gr>3.5f&&limit.gr<4.5f&&std::abs(limit.out+30.f)<.06f);
    stage.setLimiterTap(-1);assert(stage.readback(8).limiterMeter[2]==0);source.outputs[0].limiterEnabled=false;
    source.inputPeq.clear();assert(stage.updateDesign(source));stage.poll(8);
    for(int i=0;i<8;++i)tone();
    for(int i=0;i<256;++i)assert(std::abs(buf[2][i]-l[i])<.00001f&&std::abs(buf[3][i]-r[i])<.00001f);
    // A single post-DLMS render simultaneously addresses verified native
    // pins and two isolated buffers for an independently clocked sink.
    auto aux=source;aux.outputs[0].gainDb=-6.;
    std::vector<LiveSpeakerOutputStage::Route> mixed{{"OUT-1","wasapi|endpoint|L",4,false},{"OUT-2","test:sourceR",3,false}};
    assert(stage.submit(8,48000.,256,4,aux,mixed,true));stage.poll(8);
    std::array<float,256> extraL{},extraR{};
    l.fill(.2f);r.fill(-.1f);
    for(int i=0;i<40;++i){
        const auto mainL=buf[0],mainR=buf[1],unused=buf[2];
        LiveSpeakerOutputStage::Render lease(stage,8,true);
        lease.process(l.data(),r.data(),hw.data(),4,256,occupied,{{extraL.data(),extraR.data()}});
        assert(buf[0]==mainL&&buf[1]==mainR&&buf[2]==unused);
    }
    assert(std::abs(extraL.back()-.2f*std::pow(10.f,-6.f/20.f))<.0001f);
    assert(extraR.back()==0.f&&std::abs(buf[3].back()+.1f)<.0001f);
    render(8);assert(stage.readback(8).status[4]==LiveSpeakerOutputStage::Status::missing);
    assert(stage.readback(8).status[3]==LiveSpeakerOutputStage::Status::live);
    {
        // Matching total channel count isn't sufficient: aux ordinal 4
        // MUST NOT turn into physical channel 4 if the device map changes.
        std::array<float*,6> wrong{{hw[0],hw[1],hw[2],hw[3],extraL.data(),extraR.data()}};
        extraL.fill(.77f);
        LiveSpeakerOutputStage::Render lease(stage,8,true);
        lease.process(l.data(),r.data(),wrong.data(),6,256,occupied);
        assert(extraL.back()==.77f);
    }
    // Renderer consumes the actual borrowed EXT hardware slice before its
    // final writes. MAIN and the unrelated speaker remain independent.
    for(bool dlmsAfterExt:{false,true}){
        constexpr std::uint64_t ep=11;
        LiveSpeakerOutputStage sharedStage;
        auto config=source;
        config.outputs[0].limiterEnabled=true;config.outputs[0].ceilingDbfs=-12.;
        config.outputs[1].limiterEnabled=false;
        auto busy=occupied;busy.set(2);
        if(dlmsAfterExt){
            // Old EXT is already writing this pin. A nonexistent or AUX
            // destination may not accidentally arm or suppress its output.
            assert(!sharedStage.submit(ep,48000.,256,4,config,stereo,true,1));
            assert(!sharedStage.submit(ep,48000.,256,4,config,stereo,true,4));
            assert(!sharedStage.externalPinProtected(ep,2));
            assert(sharedStage.submit(ep,48000.,256,4,config,stereo,true,2));
            // Between the accepted patch and the first compiled speaker
            // plan no raw EXT may reach the newly designated speaker.
            const auto guarded=sharedStage.sharedExternalPins(ep,4,busy);
            buf[2].fill(.8f);buf[3].fill(.7f);
            LiveSpeakerOutputStage::suppressUnprocessedExternal(hw.data(),4,256,guarded,{});
            assert(guarded.count()==1&&guarded.test(2)&&buf[2].back()==0.f&&buf[3].back()==.7f);
        }else{
            assert(sharedStage.submit(ep,48000.,256,4,config,stereo));
            sharedStage.protectExternalPin(ep,2);
        }
        sharedStage.poll(ep);
        const auto pinMask=sharedStage.sharedExternalPins(ep,4,busy);
        assert(pinMask.count()==1&&pinMask.test(2));
        assert(sharedStage.sharedExternalPins(ep+1,4,busy).none());
        l.fill(.1f);r.fill(-.1f);buf[0].fill(.12f);buf[1].fill(-.2f);
        const auto main0=buf[0],main1=buf[1];
        const auto renderShared=[&](float ext,bool allow=true) {
            buf[2].fill(ext);
            LiveSpeakerOutputStage::Render lease(sharedStage,ep,allow);
            const auto applied=lease.process(l.data(),r.data(),hw.data(),4,256,busy&~pinMask,{},
                sharedStage.authorizedExternalFeed(ep,4,pinMask));
            LiveSpeakerOutputStage::suppressUnprocessedExternal(hw.data(),4,256,pinMask,applied);
            assert(buf[0]==main0&&buf[1]==main1);
        };
        for(int i=0;i<12;++i)renderShared(.08f);
        assert(std::abs(buf[2].back()-.18f)<.0001f&&std::abs(buf[3].back()+.1f)<.0001f);
        for(int i=0;i<12;++i)renderShared(.75f);
        assert(std::abs(buf[2].back()-std::pow(10.f,-12.f/20.f))<.0001f);
        renderShared(.9f,false);
        assert(std::all_of(buf[2].cbegin(),buf[2].cend(),[](float x){return x==0.f;}));
        auto muted=stereo;muted[0].mute=true;
        assert(sharedStage.updateRoutes(config,muted));
        renderShared(.9f);
        assert(buf[2].back()==0.f); // silence immediately, even before polling
        auto replaced=stereo;replaced[0].identity="test:newSpeaker";
        assert(sharedStage.updateRoutes(config,replaced));
        assert(!sharedStage.externalShareAuthorized(ep,2));
        sharedStage.poll(ep);
        for(int i=0;i<12;++i)renderShared(.9f);
        assert(std::abs(buf[2].back()-.1f)<.0001f); // own DLMS audio, no stale EXT to new speaker
        sharedStage.clear();
        renderShared(.9f);
        assert(buf[2].back()==0.f); // never sends raw EXT when DLMS disappears
    }
    std::puts("PASS DLMS primary/aux sink and protected EXT: both patch orders, limiting, MAIN isolation and route revocation");
}
