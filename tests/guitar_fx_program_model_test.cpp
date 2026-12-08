// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/guitar/GuitarFactoryTones.h"
#include "../engine/builtin_fx/guitar/GuitarGearCatalog.h"
#include "../engine/builtin_fx/guitar/GuitarPedalTopology.h"
#include "../engine/builtin_fx/guitar/GuitarAuditionTransaction.h"
#include "../engine/builtin_fx/GuitarRigOpticalMeterPolicy.h"
#include <cassert>
#include <cstddef>
#include <limits>
#include <type_traits>

using namespace armix::guitarfx;
static_assert(maxBlocks==16);
static_assert(valuesPerBlock==8);
static_assert(std::is_trivially_copyable_v<Program>);
static_assert(validate(factoryCleanProgram())==ProgramError::none);
static_assert(factoryToneNames.size()==4);
static_assert(identifyFactoryTone(factoryTone(0))==1);
static_assert(identifyFactoryTone(factoryTone(1))==2);
static_assert(identifyFactoryTone(factoryTone(2))==3);
static_assert(identifyFactoryTone(factoryTone(3))==4);
static_assert(sameTone(factoryTone(2),factoryTone(2)));
static_assert(!sameTone(factoryTone(1),factoryTone(3)));

int main() {
    {
        auto p=factoryTone(2);Program next;
        assert(insertPedal(p,Module::compressor,5,3,next));p=next;
        assert(insertPedal(p,Module::tremolo,6,2,next));p=next;
        assert(p.count==6&&p.blocks[1].id==6&&p.blocks[3].id==5);
        assert(movePedalBefore(p,5,6,next));p=next;
        assert(p.blocks[1].id==5&&p.blocks[2].id==6);
        assert(removePedal(p,1,next));p=next;
        assert(removePedal(p,2,next));p=next;
        assert(gearId(p,GearCategory::drive)==gearModels&&supportsPedalTopology(p));
        assert(selectGear(p,GearCategory::amplifier,3,next));p=next;
        assert(gearId(p,GearCategory::amplifier)==3);
        assert(!removePedal(p,3,next)&&!movePedalBefore(p,5,4,next));
        assert(!insertPedal(p,Module::reverb,7,3,next)&&!insertPedal(p,Module::overdrive,4,3,next));
        for(std::uint32_t id=10;p.count<maxBlocks;++id){assert(insertPedal(p,Module::overdrive,id,3,next));p=next;}
        assert(!insertPedal(p,Module::gate,90,3,next));
    }
    {
        auto base=factoryTone(0);Program next;
        for(unsigned c=0;c<gearCategories;++c){const auto category=static_cast<GearCategory>(c);
            for(unsigned i=0;i<gearModels;++i){assert(selectGear(base,category,i,next));assert(gearId(next,category)==i);assert(validGear(next));assert((i==0)==sameTone(base,next));migrateLegacyGear(next);assert(sameTone(base,next));}
            assert(!selectGear(base,category,gearModels,next));
        }
        next=base;next.blocks[2].values[7]=.1f;assert(!validGear(next));
    }
    {
        using E=AuditionEdit;
        AuditionTransaction t;
        const auto base=factoryTone(0),candidate=factoryTone(3),other=factoryTone(2);
        assert(!t.begin(2,base));assert(t.begin(0,base));assert(!t.begin(1,other));
        assert(!t.reduce(E::preview,0,candidate,false,base));assert(sameTone(*t.target(E::compareCandidate,0),base));
        assert(!t.reduce(E::preview,0,candidate,true,base));assert(sameTone(*t.target(E::compareCandidate,0),candidate));
        assert(!t.target(E::compareOriginal,1));assert(!t.reduce(E::compareOriginal,0,base,true,base));assert(t.originalSelected());
        t.queued(E::keep);assert(t.ending()&&!t.target(E::compareCandidate,0));
        assert(!t.reduce(E::keep,0,candidate,false,base));assert(t.active()&&!t.ending());
        assert(t.reduce(E::keep,0,candidate,true,base));assert(!t.active()&&t.canUndo(0)&&!t.canUndo(1));
        assert(sameTone(*t.target(E::undo,0),base));assert(t.reduce(E::normal,1,other,true,other)&&t.canUndo(0));
        assert(!t.reduce(E::undo,0,base,false,candidate)&&t.canUndo(0));
        assert(t.reduce(E::undo,0,base,true,candidate)&&!t.canUndo(0));
        assert(t.begin(1,other));assert(!t.reduce(E::preview,1,candidate,true,other));t.queued(E::cancel);
        assert(!t.reduce(E::cancel,1,other,true,other)&&!t.active());
        assert(t.begin(0,base));t.resetTransient();assert(!t.active()&&!t.target(E::keep,0));
    }
    {
        using namespace armix::builtin_fx::forge82;
        AnalogNeedle needle;
        assert(AnalogNeedle::knobPointerOuter+.014<.34);
        needle.retarget(0.f,0.);
        assert(needle.position==0.&&needle.moving());
        needle.advance(16.);assert(needle.position>0.&&needle.position<.1);
        double previous=needle.position;
        for(int t=32;t<=1000;t+=16){needle.advance(double(t));assert(needle.position>=previous&&needle.position<=1.);previous=needle.position;}
        assert(needle.position>.99);
        needle.retarget(-60.f,1008.);const double old=needle.position;
        needle.advance(1024.);assert(needle.position<old&&needle.position>.9);
        for(int t=1040;t<=2400;t+=16)needle.advance(double(t));
        assert(!needle.moving()&&needle.position==0.);
        needle.retarget(0.f,2416.);needle.advance(2500.);const double mid=needle.position;
        needle.retarget(-30.f,2500.);assert(needle.position==mid);
        needle.advance(5000.);assert(!needle.moving()&&needle.position==.5);
        needle.retarget(std::numeric_limits<float>::quiet_NaN(),5010.);needle.advance(7000.);assert(needle.position==0.);
        MeterLane m;
        assert(amplitudeDb(0.f)==-120.f);
        assert(amplitudeDb(std::numeric_limits<float>::infinity())==-120.f);
        assert(amplitudeDb(2.f)==0.f);
        assert(m.observe(std::pow(10.f,-12.f/20.f),true,true,100.));
        assert(m.state.lit==24&&m.markerCell()==-1&&m.db==-12);
        assert(m.observe(std::pow(10.f,-36.f/20.f),true,true,200.));
        assert(m.state.lit==12&&m.markerCell()==23);
        assert(!m.observe(1.f,false,true,250.)); // unchanged serial cannot refresh level
        assert(m.observe(1.f,false,true,301.));
        assert(m.state.lit==0&&m.markerCell()==23&&m.db==-120);
        assert(m.observe(0.f,false,true,1300.));
        assert(m.state.peak==22&&m.markerCell()==21);
        assert(m.observe(1.f,true,true,1400.));
        assert(m.state.lit==30&&m.markerCell()==-1);
        assert(m.observe(0.f,true,true,1450.));
        assert(m.markerCell()==29);
        assert(m.observe(0.f,false,false,1500.));
        assert(m.state.lit==0&&m.markerCell()==-1&&m.db==-120);
    }
    constexpr auto base=factoryCleanProgram();
    for(std::size_t i=0;i<factoryToneNames.size();++i) {
        const auto tone=factoryTone(i);
        assert(validate(tone)==ProgramError::none);
        assert(identifyFactoryTone(tone)==static_cast<int>(i)+1);
        auto custom=tone;
        custom.blocks[0].enabled=!custom.blocks[0].enabled;
        assert(identifyFactoryTone(custom)==0);
        custom=tone;
        custom.blocks[2].values[1]=0.99f;
        assert(identifyFactoryTone(custom)==0);
        custom=tone;
        custom.blocks[3].enabled=false;
        assert(identifyFactoryTone(custom)==0);
    }
    Program output{};
    output.version=999; // Sentinel proves rejected mutation preserves output.
    assert(moveBefore(base,5,1,output));
    assert(output.blocks[0].id==5);
    assert(output.blocks[3].module==Module::amplifier);
    assert(output.blocks[4].module==Module::cabinet);
    assert(base.blocks[0].id==1); // Accepted program is immutable.
    assert(validate(output)==ProgramError::none);

    Program sentinel{};
    sentinel.version=777;
    assert(!moveBefore(base,3,1,sentinel)); // AMP is anchored.
    assert(!moveBefore(base,4,1,sentinel)); // CAB is anchored.
    assert(!moveBefore(base,1,4,sentinel)); // Cannot split AMP→CAB.
    assert(!moveBefore(base,42,1,sentinel));
    assert(!moveBefore(base,1,42,sentinel));
    assert(sentinel.version==777);

    assert(setEnabled(base,2,false,output));
    assert(!output.blocks[1].enabled);
    assert(base.blocks[1].enabled);
    assert(!setEnabled(base,500,false,sentinel));
    assert(sentinel.version==777);

    assert(setNormalizedValue(base,3,0,.74f,output));
    assert(output.blocks[2].values[0]==.74f);
    assert(!setNormalizedValue(base,3,valuesPerBlock,.4f,sentinel));
    assert(!setNormalizedValue(base,3,0,1.01f,sentinel));
    assert(!setNormalizedValue(base,3,0,-.01f,sentinel));
    assert(!setNormalizedValue(base,3,0,std::numeric_limits<float>::quiet_NaN(),sentinel));
    assert(sentinel.version==777);

    Program bad=base;
    bad.version=999;
    assert(validate(bad)==ProgramError::unsupportedSchema);
    bad=base;bad.count=0;
    assert(validate(bad)==ProgramError::invalidCount);
    bad=base;bad.count=17;
    assert(validate(bad)==ProgramError::invalidCount);
    bad=base;bad.blocks[0].id=0;
    assert(validate(bad)==ProgramError::invalidId);
    bad=base;bad.blocks[1].id=1;
    assert(validate(bad)==ProgramError::duplicateId);
    bad=base;bad.blocks[0].module=static_cast<Module>(255);
    assert(validate(bad)==ProgramError::invalidModule);
    bad=base;bad.blocks[2].values[0]=std::numeric_limits<float>::infinity();
    assert(validate(bad)==ProgramError::invalidParameter);
    bad=base;bad.blocks[2].module=Module::gate;
    assert(validate(bad)==ProgramError::missingAmplifier);
    bad=base;bad.blocks[3].module=Module::reverb;
    assert(validate(bad)==ProgramError::missingCabinet);
    bad=base;bad.blocks[0].module=Module::amplifier;
    assert(validate(bad)==ProgramError::duplicateAmplifier);
    bad=base;bad.blocks[1].module=Module::cabinet;
    assert(validate(bad)==ProgramError::duplicateCabinet);
    bad=base;bad.blocks[3].module=Module::reverb;
    bad.blocks[4].module=Module::cabinet;
    assert(validate(bad)==ProgramError::amplifierCabinetOrder);
}
