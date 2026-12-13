// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/lms/PreparedSpeakerSystem.h"
#include <array>
#ifdef NDEBUG
#undef NDEBUG // Always execute PCM assertions, even in release CTest.
#endif
#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>
using namespace armix::lms;
constexpr double pi=3.14159265358979323846;
SpeakerSystemRequest base(int ways=2,bool stereo=true) {
    SpeakerSystemRequest r;
    r.deviceEpoch=71;r.graphRevision=14;
    r.sampleRate=48000.;r.maxFrames=256;r.activeOutputChannels=8;
    r.ways=ways;r.stereo=stereo;
    if(ways==2)r.crossoverHz={1000.};
    if(ways==3)r.crossoverHz={150.,2000.};
    if(ways==4)r.crossoverHz={80.,300.,2500.};
    r.verifiedPorts={{"ASIO#37/OUT-1",0},{"ASIO#37/OUT-3",2},
                     {"ASIO#37/OUT-4",3},{"ASIO#37/OUT-6",5},
                     {"ASIO#37/OUT-8",7}};
    return r;
}
OutputPatch patch(std::string id,std::string pin,int side,int way,double delay=0.) {
    OutputPatch p;
    p.outputId=std::move(id);p.portIdentity=std::move(pin);
    p.sourceSide=side;p.section=way;p.delayMs=delay;
    p.mute=false;p.limiterEnabled=true;p.ceilingDbfs=0.;
    p.confirmedSpeakerProfile=true;return p;
}
std::unique_ptr<PreparedSpeakerSystem> prepared(const SpeakerSystemRequest& r) {
    std::unique_ptr<PreparedSpeakerSystem> out;
    const auto result=PreparedSpeakerSystem::prepare(r,out);
    if(!result.ok()) {
        std::cerr<<"prepare fault="<<static_cast<int>(result.fault)<<"\n";
        throw std::runtime_error("prepare failed");
    }
    assert(out&&out->epoch()==r.deviceEpoch&&out->revision()==r.graphRevision);
    assert(out->sectionCount()==static_cast<std::size_t>(r.ways*(r.stereo?2:1)));
    assert(out->destinationCount()==r.outputs.size());
    assert(out->scratchBytes()==result.scratchBytes);
    return out;
}
struct Outputs {
    std::vector<std::vector<float>> data;
    std::vector<float*> raw;
    explicit Outputs(int n):data(n,std::vector<float>(256,0.f)){
        for(auto& d:data)raw.push_back(d.data());
    }
};
void validate() {
    auto r=base();
    auto kept=prepared(r);
    auto reject=[&](SpeakerPlanFault fault){
        auto report=PreparedSpeakerSystem::prepare(r,kept);
        assert(report.fault==fault);
        assert(kept&&kept->revision()==14);
    };
    r.deviceEpoch=0;reject(SpeakerPlanFault::invalidEpoch);r.deviceEpoch=71;
    r.crossoverHz={30000.};reject(SpeakerPlanFault::invalidCrossover);r.crossoverHz={1000.};
    r.verifiedPorts[0].identity="DEMO-01";reject(SpeakerPlanFault::invalidPort);
    r.verifiedPorts[0].identity="ASIO#37/OUT-1";
    r.outputs={patch("low","invalid",0,0)};reject(SpeakerPlanFault::invalidPort);
    r.outputs={patch("low","ASIO#37/OUT-1",0,5)};reject(SpeakerPlanFault::invalidRoute);
    r.outputs={patch("low","ASIO#37/OUT-1",0,0),patch("low2","ASIO#37/OUT-1",0,0)};
    reject(SpeakerPlanFault::duplicatePort);
    r.outputs={patch("low","ASIO#37/OUT-1",0,0)};
    r.outputs[0].limiterEnabled=false;reject(SpeakerPlanFault::unconfirmedSpeaker);
    r.outputs[0].mute=true;r.outputs[0].confirmedSpeakerProfile=false;
    assert(prepared(r)->sectionCount()==4);
    r.outputs[0].delayMs=600.;reject(SpeakerPlanFault::invalidOutputDsp);
    r.outputs[0].delayMs=500.;r.scratchBudgetBytes=512;
    reject(SpeakerPlanFault::scratchBudget);
    r=base();r.verifiedPorts[1].callbackOrdinal=0;
    reject(SpeakerPlanFault::invalidPort);
}
void frequency(double hz,double low,double high) {
    auto r=base();
    r.outputs={patch("low L","ASIO#37/OUT-1",0,0),
               patch("high L","ASIO#37/OUT-3",0,1),
               patch("low R","ASIO#37/OUT-4",1,0),
               patch("high R","ASIO#37/OUT-6",1,1)};
    auto system=prepared(r);
    std::array<float,256> left{},right{};
    Outputs output(8);
    double sumLo=0.,sumHi=0.,sumInput=0.,sumCombined=0.;
    for(int block=0;block<400;++block){
        for(int i=0;i<256;++i){
            const double t=static_cast<double>(block*256+i)/r.sampleRate;
            left[i]=static_cast<float>(.25*std::sin(2*pi*hz*t));
            right[i]=left[i]*.5f;
        }
        assert(system->process(71,14,left.data(),right.data(),output.raw.data(),8,256,true));
        if(block<15)continue;
        for(int i=0;i<256;++i){
            const double lo=output.data[0][i],hi=output.data[2][i];
            sumLo+=lo*lo;sumHi+=hi*hi;sumInput+=left[i]*left[i];
            sumCombined+=(lo+hi)*(lo+hi);
            assert(std::abs(output.data[3][i]-lo*.5)<.00001);
            assert(std::abs(output.data[5][i]-hi*.5)<.00001);
        }
    }
    const auto measuredLow=std::sqrt(sumLo/sumInput);
    const auto measuredHigh=std::sqrt(sumHi/sumInput);
    const auto summed=std::sqrt(sumCombined/sumInput);
    std::cout<<"LR4 "<<hz<<"Hz low="<<measuredLow<<" high="<<measuredHigh
             <<" combined="<<summed<<"\n";
    assert(std::abs(measuredLow-low)<.03);
    assert(std::abs(measuredHigh-high)<.03);
    assert(std::abs(summed-1.)<.035);
}
void hardware_guard_and_alias() {
    auto r=base(2,false);
    r.outputs={patch("low","ASIO#37/OUT-1",0,0),
               patch("high","ASIO#37/OUT-3",0,1)};
    auto system=prepared(r);
    Outputs out(8);
    std::array<float,256> source{};source.fill(.25f);
    assert(!system->process(72,14,source.data(),nullptr,out.raw.data(),8,256,true));
    assert(!system->process(71,15,source.data(),nullptr,out.raw.data(),8,256,true));
    assert(!system->process(71,14,source.data(),nullptr,out.raw.data(),8,257,true));
    assert(!system->process(71,14,source.data(),nullptr,out.raw.data(),8,256,false));
    for(const auto sample:out.data[0])assert(sample==0.f);
    std::fill(out.data[0].begin(),out.data[0].end(),.25f);
    assert(system->process(71,14,out.raw[0],nullptr,out.raw.data(),8,256,true));
    assert(std::abs(out.data[2][100])<.2f);
    for(const auto& lane:out.data)for(const auto sample:lane)assert(std::isfinite(sample));
}
void delay_fanout_and_mute() {
    auto r=base(1,false);
    r.outputs={patch("dry","ASIO#37/OUT-1",0,0),
               patch("delayed","ASIO#37/OUT-3",0,0,1.5/48.)};
    auto system=prepared(r);
    Outputs out(8);
    std::array<float,256> impulse{};impulse[0]=.5f;
    assert(system->process(71,14,impulse.data(),nullptr,out.raw.data(),8,256,true));
    assert(std::abs(out.data[0][0]-.5f)<1e-6f);
    assert(std::abs(out.data[2][0])<1e-6f);
    assert(std::abs(out.data[2][1]-.25f)<1e-6f);
    assert(std::abs(out.data[2][2]-.25f)<1e-6f);
    r.outputs[0].mute=true;r.outputs[0].limiterEnabled=false;
    auto muted=prepared(r);
    std::fill(out.data[0].begin(),out.data[0].end(),9.f);
    assert(muted->process(71,14,impulse.data(),nullptr,out.raw.data(),8,256,true));
    for(const auto sample:out.data[0])assert(sample==0.f);
}
void digital_ceiling() {
    auto r=base(1,false);
    r.outputs={patch("full","ASIO#37/OUT-1",0,0)};
    r.outputs[0].gainDb=6.;r.outputs[0].ceilingDbfs=-12.;
    auto system=prepared(r);
    Outputs out(8);
    std::array<float,256> in{};in.fill(1.f);
    assert(system->process(71,14,in.data(),nullptr,out.raw.data(),8,256,true));
    const float ceiling=static_cast<float>(std::pow(10.,-12./20.));
    for(const float sample:out.data[0])assert(sample<=ceiling+1.e-6f);
}
void per_output_peq() {
    auto r=base(1,false);
    r.outputs={patch("peq","ASIO#37/OUT-1",0,0)};
    r.outputs[0].peq.push_back({1000.,1.,6.});
    auto system=prepared(r);
    Outputs out(8);
    std::array<float,256> in{};
    double inPower=0.,outPower=0.;
    for(int block=0;block<200;++block){
        for(int i=0;i<256;++i){
            const double time=(block*256+i)/48000.;
            in[i]=static_cast<float>(.1*std::sin(2*pi*1000.*time));
        }
        assert(system->process(71,14,in.data(),nullptr,out.raw.data(),8,256,true));
        if(block<10)continue;
        for(int i=0;i<256;++i){
            inPower+=in[i]*in[i];
            outPower+=out.data[0][i]*out.data[0][i];
        }
    }
    const auto gain=std::sqrt(outPower/inPower);
    assert(gain>1.93&&gain<2.07); // 6 dB peaking EQ, true PCM
    r.outputs[0].peq[0].q=0.;
    std::unique_ptr<PreparedSpeakerSystem> rejected=std::move(system);
    const auto bad=PreparedSpeakerSystem::prepare(r,rejected);
    assert(bad.fault==SpeakerPlanFault::invalidOutputDsp);
    assert(rejected&&rejected->destinationCount()==1); // rollback
}

void polarity_and_eq_band_bypass() {
    auto req=base(1,false);
    req.outputs={patch("polarity","ASIO#37/OUT-1",0,0),
                 patch("eq-bypass","ASIO#37/OUT-3",0,0)};
    req.outputs[0].polarityInverted=true;
    req.outputs[1].peq.push_back({1000.,1.,6.,false});
    auto system=prepared(req);
    Outputs out(8);
    std::array<float,256> input{};
    input.fill(.2f);
    assert(system->process(71,14,input.data(),nullptr,out.raw.data(),8,256,true));
    for(int i=0;i<256;++i) {
        assert(std::abs(out.data[0][i]+.2f)<.00001f);
        assert(std::abs(out.data[2][i]-.2f)<.00001f);
    }
    assert(out.data[0][255]<0.f&&out.data[2][255]>0.f);
    // A bypassed 6 dB EQ must not retain DSP state or affect any channel.
    // Verify enabled band peak is about +6 dB after the biquad settles.
    req.outputs[0].peq.clear();
    req.outputs[1].peq[0].enabled=true;
    system=prepared(req);
    double energyIn=0.,energyOut=0.;
    for(int block=0;block<100;++block) {
        for(int i=0;i<256;++i) {
            const double time=static_cast<double>(block*256+i)/req.sampleRate;
            input[i]=static_cast<float>(.05*std::sin(2*pi*1000.*time));
        }
        assert(system->process(71,14,input.data(),nullptr,out.raw.data(),8,256,true));
        if(block>10)for(int i=0;i<256;++i) {
            energyIn+=input[i]*input[i];
            energyOut+=out.data[2][i]*out.data[2][i];
        }
    }
    const auto measured=std::sqrt(energyOut/energyIn);
    assert(measured>1.93&&measured<2.07);
}

DriverVoltageModel measuredExample() {
    DriverVoltageModel m;
    m.profileId="TEST-ONLY-NOT-A-CERTIFIED-SPEAKER";
    m.dacFullScaleVrms=2.;m.amplifierVoltageGain=30.;
    m.continuousDriverVrms=10.;m.driverPeakVolts=18.;
    m.rmsWindowMs=80.;m.releaseMs=40.;
    return m;
}
void voltage_model_profile_validation_and_rollback() {
    auto request=base(1,false);
    request.outputs={patch("tested","ASIO#37/OUT-1",0,0)};
    request.outputs[0].voltageModel=measuredExample();
    auto kept=prepared(request);
    auto reject=[&](DriverVoltageModel candidate) {
        request.outputs[0].voltageModel=std::move(candidate);
        const auto bad=PreparedSpeakerSystem::prepare(request,kept);
        assert(bad.fault==SpeakerPlanFault::invalidVoltageModel);
        assert(kept&&kept->destinationCount()==1); // prior graph intact
    };
    auto model=measuredExample();
    model.dacFullScaleVrms=0.;reject(model);
    model=measuredExample();model.amplifierVoltageGain=-1.;reject(model);
    model=measuredExample();model.driverPeakVolts=2.;reject(model);
    model=measuredExample();model.minimumHighpassHz=23000.;reject(model);
    model=measuredExample();model.rmsWindowMs=0.;reject(model);
    model=measuredExample();model.releaseMs=std::nan("");reject(model);
    model=measuredExample();model.profileId.clear();reject(model);
    request.outputs[0].voltageModel=measuredExample();
    request.scratchBudgetBytes=250;
    const auto budget=PreparedSpeakerSystem::prepare(request,kept);
    assert(budget.fault==SpeakerPlanFault::scratchBudget);
    PreparedSpeakerSystem::OutputProtectionReadback reading{};
    assert(kept->outputProtectionReadback(0,reading)&&
           reading.voltageModelPrepared);
    assert(!kept->outputProtectionReadback(1,reading));
}
void voltage_peak_rms_recovery_and_channel_isolation() {
    auto req=base(1,false);
    req.outputs={patch("modelled","ASIO#37/OUT-1",0,0),
                 patch("legacy","ASIO#37/OUT-3",0,0)};
    req.outputs[0].voltageModel=measuredExample();
    req.outputs[1].ceilingDbfs=0.;
    auto system=prepared(req);
    Outputs out(8);
    std::array<float,256> in{};
    in.fill(.8f);
    // Real repeated float PCM; not a unit test of source string existence.
    for(int block=0;block<500;++block) {
        assert(system->process(71,14,in.data(),nullptr,out.raw.data(),8,256,true));
        for(int i=0;i<256;++i) {
            assert(std::isfinite(out.data[0][i]));
            assert(std::abs(out.data[0][i])<.213f); // modelled peak voltage
            assert(std::abs(out.data[2][i]-.8f)<1.e-5f); // independent output
        }
    }
    PreparedSpeakerSystem::OutputProtectionReadback status{};
    assert(system->outputProtectionReadback(0,status));
    assert(status.voltageModelPrepared);
    assert(status.gainReductionDb>12.f); // thermal-oriented detector actually active
    assert(status.preLimitRmsDigital>.7f);
    assert(status.outputPeakDigital<.125f);
    assert(system->outputProtectionReadback(1,status));
    assert(!status.voltageModelPrepared&&status.gainReductionDb==0.f);
    assert(std::abs(status.outputPeakDigital-.8f)<1.e-5f);
    // Recover smoothly toward unity with a low level input.
    in.fill(.02f);
    const float firstBefore=out.data[0][255];
    assert(system->process(71,14,in.data(),nullptr,out.raw.data(),8,256,true));
    const float shortlyAfter=out.data[0][255];
    assert(shortlyAfter<.02f&&shortlyAfter<firstBefore);
    for(int block=0;block<250;++block)
        assert(system->process(71,14,in.data(),nullptr,out.raw.data(),8,256,true));
    assert(out.data[0][255]>.019f&&out.data[0][255]<=.020001f);
    assert(system->outputProtectionReadback(0,status)&&status.gainReductionDb<.1f);
    // Stale callback cannot write to the isolated destination.
    out.data[0][0]=.123f;
    assert(!system->process(72,14,in.data(),nullptr,out.raw.data(),8,256,true));
    assert(out.data[0][0]==.123f);
}
void voltage_profile_safety_hpf_frequency() {
    auto req=base(1,false);
    req.outputs={patch("hp","ASIO#37/OUT-1",0,0)};
    auto model=measuredExample();
    model.minimumHighpassHz=120.;
    req.outputs[0].voltageModel=model;
    auto measure=[&](double hz) {
        auto graph=prepared(req);
        Outputs out(8);
        std::array<float,256> sine{};
        double inputPower=0.,outputPower=0.;
        for(int block=0;block<180;++block) {
            for(int i=0;i<256;++i) {
                const auto t=static_cast<double>(block*256+i)/req.sampleRate;
                sine[i]=static_cast<float>(.04*std::sin(2*pi*hz*t));
            }
            assert(graph->process(71,14,sine.data(),nullptr,
                                  out.raw.data(),8,256,true));
            if(block<30)continue;
            for(int i=0;i<256;++i) {
                inputPower+=sine[i]*sine[i];
                outputPower+=out.data[0][i]*out.data[0][i];
            }
        }
        return std::sqrt(outputPower/inputPower);
    };
    const auto low=measure(30.),high=measure(1200.);
    assert(low<.01); // genuine LR4 24dB/oct safety HPF
    assert(high>.97&&high<1.03);
}


// This verifies routing math and protection, not a Windows driver/port activation.
static void additional_destination_input(){
    auto r=base(2,false);
    r.verifiedPorts={{"ASIO high 3",2},{"ASIO high 4",3}};
    r.outputs.clear();
    OutputPatch a;a.outputId="high";a.portIdentity="ASIO high 3";a.section=1;
    a.mute=false;a.limiterEnabled=true;a.ceilingDbfs=-12.;a.confirmedSpeakerProfile=true;
    a.delayMs=.125;a.peq={{2500.,1.,2.}};
    auto b=a;b.outputId="other";b.portIdentity="ASIO high 4";
    r.outputs={a,b};
    auto reference=prepared(r),unrelated=prepared(r);
    r.outputs[0].prepareAdditionalInput=true;
    auto mixed=prepared(r);
    assert(mixed->scratchBytes()>reference->scratchBytes());
    constexpr int frames=128;
    using Pcm=std::array<float,frames>;
    Pcm main{},extra{},sum{},left{},right{},refA{},refB{},controlA{},controlB{};
    std::array<float*,8> mapped{nullptr,nullptr,left.data(),right.data()},
        ref{nullptr,nullptr,refA.data(),refB.data()},control{nullptr,nullptr,controlA.data(),controlB.data()};
    std::array<const float*,2> feed{extra.data(),nullptr};
    float maxChange=0.f,maxPeak=0.f;
    for(int block=0;block<50;++block){
        for(int i=0;i<frames;++i){
            const auto t=double(block*frames+i)/r.sampleRate;
            main[i]=float(.08*std::sin(2*pi*3000*t));
            extra[i]=block<30?float(.95*std::sin(2*pi*80*t)+.52*std::sin(2*pi*5000*t)):0.f;
            sum[i]=main[i]+extra[i];
        }
        if(block==3){extra[30]=std::numeric_limits<float>::quiet_NaN();sum[30]=main[30];}
        feed[0]=block<30?extra.data():nullptr;
        assert(mixed->process(r.deviceEpoch,r.graphRevision,main.data(),nullptr,mapped.data(),8,frames,true,-1,nullptr,-1,feed));
        assert(reference->process(r.deviceEpoch,r.graphRevision,sum.data(),nullptr,ref.data(),8,frames,true));
        assert(unrelated->process(r.deviceEpoch,r.graphRevision,main.data(),nullptr,control.data(),8,frames,true));
        for(int i=0;i<frames;++i){
            assert(std::abs(left[i]-refA[i])<2.e-5f); // equivalent to pre-crossover addition
            assert(right[i]==controlB[i]); // no sibling bleed
            maxPeak=std::max(maxPeak,std::abs(left[i]));
            maxChange=std::max(maxChange,std::abs(left[i]-right[i]));
        }
    }
    assert(maxChange>.15f&&maxPeak>.24f&&maxPeak<=float(std::pow(10.,-12./20.)));
    left.fill(.123f);right.fill(.456f);
    const auto untouched=[&]{return left.front()==.123f&&right.front()==.456f;};
    feed={nullptr,extra.data()}; // unprepared route
    assert(!mixed->process(r.deviceEpoch,r.graphRevision,main.data(),nullptr,mapped.data(),8,frames,true,-1,nullptr,-1,feed)&&untouched());
    feed={left.data(),nullptr}; // driver-plane alias
    assert(!mixed->process(r.deviceEpoch,r.graphRevision,main.data(),nullptr,mapped.data(),8,frames,true,-1,nullptr,-1,feed)&&untouched());
    feed={extra.data(),nullptr};
    assert(!mixed->process(r.deviceEpoch,r.graphRevision+1,main.data(),nullptr,mapped.data(),8,frames,true,-1,nullptr,-1,feed)&&untouched());
}

int main(){
    additional_destination_input();

    validate();
    frequency(100.,1.,0.);
    frequency(1000.,.5,.5);
    frequency(10000.,0.,1.);
    hardware_guard_and_alias();delay_fanout_and_mute();digital_ceiling();per_output_peq();polarity_and_eq_band_bypass();
    voltage_model_profile_validation_and_rollback();
    voltage_peak_rms_recovery_and_channel_isolation();
    voltage_profile_safety_hpf_frequency();
    for(int ways=1;ways<=4;++ways)
        assert(prepared(base(ways))->sectionCount()==static_cast<std::size_t>(2*ways));
    std::cout<<"PASS LMS prepared PCM: LR4, routing, epoch, DSP and delay\n";
}
