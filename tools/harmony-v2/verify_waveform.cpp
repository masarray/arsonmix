// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyWaveformModel.h"
#include "HarmonyPianoModel.h"
#include "HarmonyVisualFormat.h"
#include "HarmonyV2Parameters.h"
#include "HarmonyScalePlan.h"
#include "HarmonyControlUX.h"
#include <cassert>
#include <limits>
using namespace arsonmix::harmony_v2;
int main(){
    HarmonyWaveformModel m;
    const auto frame=HarmonyMeter::Frame{20000}|(HarmonyMeter::Frame{10000}<<16)|
        (HarmonyMeter::Frame{5000}<<32)|(HarmonyMeter::Frame{3000}<<48);
    const std::array<float,3> ratios{1.19f,1.5f,.8f};
    assert(!m.active());
    for(std::size_t lane=0;lane<4;++lane)for(std::size_t j=0;j<m.points;++j)assert(m.y(lane,j)==0.f);
    m.advance(frame,ratios,146.83f,true,.034);
    assert(m.active()&&m.lanes()[0].level>.3f&&m.lanes()[0].level<.8f);
    for(int i=0;i<60;++i)m.advance(frame,ratios,146.83f,true,1./60.);
    const auto steady=m.lanes();
    assert(steady[0].level>steady[1].level&&steady[1].level>steady[2].level);
    assert(steady[2].cycles>steady[1].cycles&&steady[3].cycles<steady[0].cycles);
    std::array<float,4> prior{};
    for(std::size_t i=0;i<4;++i)prior[i]=m.y(i,83);
    m.advance(frame,ratios,146.83f,true,1./60.);
    for(std::size_t i=0;i<4;++i)assert(m.lanes()[i].phase!=steady[i].phase&&std::abs(m.y(i,83)-prior[i])>1e-5f);
    for(int i=0;i<60;++i)m.advance(frame,ratios,293.66f,true,1./60.);
    for(std::size_t i=0;i<4;++i)assert(m.lanes()[i].cycles>steady[i].cycles*1.3f);
    for(std::size_t n=0;n<m.points;++n)for(std::size_t i=0;i<4;++i)
        assert(std::isfinite(m.y(i,n))&&std::abs(m.y(i,n))<=1.f);
    const float level=m.lanes()[0].level;
    m.advance(0,ratios,293.66f,true,.03);
    assert(std::abs(m.lanes()[0].level-level)<.001f);
    for(int i=0;i<30;++i)m.advance(0,ratios,0.f,true,1./60.);
    assert(!m.active());
    for(const auto& l:m.lanes())assert(l.level==0.f);
    m.advance(frame,ratios,146.83f,true,.1);m.advance(frame,ratios,146.83f,false,.016);
    assert(!m.active());
    m.advance(frame,{0,0,0},0.f,true,.1);
    assert(m.lanes()[0].level>0.f&&m.lanes()[1].level==0.f);
    assert(fixedDial(-.000000047,1)=="0.0");
    assert(fixedDial(4.74975e-06,0)=="0");
    assert(fixedDial(-12.34,1)=="-12.3"&&fixedDial(55.,0)=="55");
    assert(fixedDial(std::numeric_limits<double>::quiet_NaN(),1)=="--");
    for(int key=0;key<12;++key)for(auto scale:{Scale::major,Scale::naturalMinor}){
        int count=0;for(int pc=0;pc<12;++pc)count+=scaleContains(pc,key,scale)?1:0;
        assert(count==7&&scaleContains(key,key,scale));
    }
    assert(scaleContains(10,2,Scale::naturalMinor)&&!scaleContains(11,2,Scale::naturalMinor));
    assert(displayMidi(146.83f)==50&&noteName(50)=="D3"&&noteName(46)=="Bb2");
    assert(displayMidi(0.f)==-1&&displayMidi(std::numeric_limits<float>::quiet_NaN())==-1);
    m.advance(frame,ratios,146.83f,true,.1);
    for(std::size_t lane=0;lane<4;++lane)for(std::size_t j=0;j<m.points;++j)
        for(int trail=0;trail<=4;++trail)assert(std::isfinite(m.y(lane,j,float(trail)*.09f))&&std::abs(m.y(lane,j,float(trail)*.09f))<=1.f);
    assert(fixedDial(7.25,2)=="7.25"&&fixedDial(-6.01,2)=="-6.01"&&fixedDial(-.001,2)=="0.00");
    assert(parseControlValue(3,"+7.25 st")&&std::abs(*parseControlValue(3,"+7.25 st")-7.25f)<.001f);
    assert(parseControlValue(4,"-25 %")&&std::abs(*parseControlValue(4,"-25 %")+.25f)<.001f);
    assert(parseControlValue(8,"5.55 kHz")&&std::abs(*parseControlValue(8,"5.55 kHz")-5550.f)<.001f);
    assert(parseControlValue(7,"Off")==0.f);
    for(auto invalid:{"","NaN","inf","1junk","13","-13","1 st junk"})assert(!parseControlValue(3,invalid));
    assert(!parseControlValue(8,"Off")&&!parseControlValue(7,"3 kHz"));
    for(std::size_t i=0;i<parameterSpecs.size();++i){
        assert(editableParameter(i,Mode::harmony)&&editableParameter(i,Mode::legacy));
        assert(editableParameter(i,Mode::shift)==(i!=0&&i!=1&&i!=2));
    }
    assert(validValues(defaultValues()));
    for(const auto& p:factoryPresets)assert(validValues(p.values));
    PianoNotes keys;
    const auto hz=[](double n){return float(440.*std::exp2((n-69.)/12.));};
    keys.update(frame,{1.f,1.5f,.75f},hz(57),true,3);
    assert((keys.midi==std::array<int,4>{57,57,64,52})&&keys.roles(57)==3u);
    assert(keys.first==48&&keys.roles(60)==0);
    keys.update(frame,{1.f,1.5f,.75f},hz(57.54),true,3);
    assert(keys.midi[0]==57);
    keys.update(frame,{1.f,1.5f,.75f},hz(57.8),true,1);
    assert((keys.midi==std::array<int,4>{58,58,-1,-1}));
    keys.update(frame,{2.f,0.f,0.f},hz(80),true,1);
    assert(keys.first==72&&keys.midi[1]==92);
    keys.update(frame,{2.f,0.f,0.f},hz(80),false,1);
    assert((keys.midi==std::array<int,4>{-1,-1,-1,-1}));
    keys.update(frame,{std::numeric_limits<float>::quiet_NaN(),1.f,1.f},hz(68),true,3);
    assert((keys.midi==std::array<int,4>{68,-1,68,68}));
    keys.update(0,{1.f,1.f,1.f},hz(68),true,3);
    assert(keys.roles(68)==0u);
    auto invalid=defaultValues();invalid[2]=1.5f;assert(!validValues(invalid));
    invalid=defaultValues();invalid[5]=std::numeric_limits<float>::quiet_NaN();assert(!validValues(invalid));
}
