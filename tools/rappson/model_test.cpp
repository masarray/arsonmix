// SPDX-License-Identifier: AGPL-3.0-only
#include "ParameterIds.h"
#include "PitchDisplay.h"
#include <iostream>
#include <limits>
using namespace rappson;
int main() {
    unsigned failures=0;
    auto check=[&](bool x){if(!x)++failures;};
    PreviewPort p;
    check(readoutSafe());
    check(uniqueParameterIds());
    check(parameterId(Param::humanize)=="tune.humanize" && parameterId(Param::note11)=="scale.b");
    check(p.read(Param::retune)==3 && p.read(Param::humanize)==24);
    for(unsigned i=0;i<index(Param::count);++i) {
        auto id=static_cast<Param>(i);auto r=range(id);
        check(sanitize(id,-1000)==r.lo);
        check(sanitize(id,1000)==r.hi);
        check(sanitize(id,std::numeric_limits<float>::quiet_NaN())==r.initial);
        check(normalized(id,r.lo)==0 && normalized(id,r.hi)==1);
    }
    check(scaleMask(0,0)==0xAB5 && scaleMask(3,0)==0x5AD);
    p.write(Param::key,0);p.write(Param::scale,2);
    for(unsigned i=0;i<12;++i)check(p.read(offset(Param::note0,i))==1);
    for(unsigned i=0;i<12;++i)p.write(offset(Param::note0,i),0);
    unsigned enabled=0;for(unsigned i=0;i<12;++i)enabled+=p.read(offset(Param::note0,i))>0;
    check(enabled==1);
    p.write(Param::humanize,100);check(p.read(Param::humanize)==100);
    p.write(Param::output,3.04f);check(std::abs(p.read(Param::output)-3)<.001f);
    check(RegisterLayout::boundary(0)==RegisterLayout::keyX);
    check(RegisterLayout::boundary(14)==RegisterLayout::keyX+RegisterLayout::keyWidth);
    check(RegisterLayout::keyX+RegisterLayout::keyWidth<=RegisterLayout::trayX+RegisterLayout::trayWidth);
    for(int i=0;i<14;++i){const int w=RegisterLayout::boundary(i+1)-RegisterLayout::boundary(i);check(w==48||w==49);}
    PitchRegister reg;
    check(reg.base()==48&&reg.slot(57)==9&&reg.slot(69)==21&&reg.slot(81)==-1);
    check(reg.follow(45)&&reg.base()==36&&reg.slot(45)==9);
    check(reg.follow(81)&&reg.base()==60&&reg.slot(81)==21&&!reg.follow(75));
    check(PitchRegister::midi(110.f)==45&&PitchRegister::midi(880.f)==81&&PitchRegister::midi(0.f)==-1);
    PitchDisplay trace;
    MeterFrame a{440.f,20.f,.2f,.2f,69,0,true,false,true,true};
    trace.push(a);check(trace.size()==1&&trace.at(0).valid&&trace.at(0).correcting&&std::abs(trace.at(0).command-69.2f)<.001f);
    const float axis=trace.low();a.hz=442.f;trace.push(a);check(trace.low()==axis);
    auto gap=a;gap.voiced=false;gap.hz=0;trace.push(gap);trace.push(a);check(trace.bridges(2));
    gap.input=0;trace.push(gap);trace.push(a);check(!trace.bridges(4));
    gap.input=.2f;trace.push(gap);trace.push(gap);trace.push(a);check(trace.bridges(6)&&trace.bridgeEnd(5)==8&&!trace.bridges(7));
    check(trace.at(6).bridgeable&&!trace.at(4).bridgeable);
    PitchDisplay longGap;longGap.push(a);for(int i=0;i<5;++i)longGap.push(gap);longGap.push(a);check(!longGap.bridges(1));
    a.correctionEnabled=false;trace.push(a);check(!trace.at(trace.size()-1).correcting&&trace.at(trace.size()-1).command==trace.at(trace.size()-1).input);
    for(std::size_t i=0;i<PitchDisplay::capacity+10;++i)trace.push(a);
    check(trace.size()==PitchDisplay::capacity);trace.push({});check(trace.size()==0);
    // Shape preservation, endpoints and C1 continuity, including extrema
    // and discrete target changes. The renderer never extrapolates pitch.
    // A valid detected F0 is still rendered when no musical target exists.
    PitchDisplay acquisition;auto unlocked=a;unlocked.note=-1;unlocked.correctionEnabled=true;
    acquisition.push(unlocked);acquisition.push(a);
    check(acquisition.valid(0,PitchDisplay::Trace::input)&&!acquisition.valid(0,PitchDisplay::Trace::target)&&!acquisition.valid(0,PitchDisplay::Trace::command));
    check(acquisition.low()>60.f&&acquisition.high()<80.f&&acquisition.curve(0,PitchDisplay::Trace::input).from==acquisition.at(0).input);
    // A correction command must not alter the scale of the single measured contour.
    PitchDisplay single;auto far=a;far.note=100;far.correction=1200;far.correctionEnabled=true;
    single.push(far);check(single.low()>60.f&&single.high()<80.f);
    const auto sample=[](PitchDisplay::Cubic c,float t){
        const float u=1.f-t;return u*u*u*c.from+3.f*u*u*t*c.c1+3.f*u*t*t*c.c2+t*t*t*c.to;
    };
    using T=PitchDisplay::Trace;
    for(float base:{36.f,60.f,84.f}){
        PitchDisplay curve;
        for(float x:{0.f,.15f,.45f,.45f,-.6f,-.3f,2.f,2.1f,0.f}){
            const float midi=base+x;
            curve.push({440.f*std::exp2((midi-69.f)/12.f),25.f,.2f,.2f,static_cast<int>(std::lround(midi)),0,true,false,true,true});
        }
        for(auto type:{T::input,T::target,T::command})for(std::size_t i=0;i+1<curve.size();++i){
            const auto c=curve.curve(i,type);check(c.from==curve.value(i,type)&&c.to==curve.value(i+1,type));
            float previous=c.from;
            for(int j=1;j<=64;++j){
                const float v=sample(c,j/64.f);
                check(v>=std::min(c.from,c.to)-.0001f&&v<=std::max(c.from,c.to)+.0001f);
                check(c.to>=c.from?v>=previous-.0001f:v<=previous+.0001f);previous=v;
            }
            if(i+2<curve.size())check(std::abs((c.to-c.c2)-(curve.curve(i+1,type).c1-c.to))<.00002f);
        }
    }
    check(PitchDisplay::tangent(1.f,-1.f)==0.f&&PitchDisplay::tangent(1.f,1.f)==1.f);
    MeterMailbox mail;MeterFrame observed{};std::uint32_t revision=0;a.correctionEnabled=true;
    mail.publish(a);check(mail.read(observed,revision)&&observed.correctionEnabled&&!mail.read(observed,revision));
    // A slow reader receives every distinct frame, bounded overwrite and
    // explicit discontinuity; latest readers still get only the newest.
    MeterMailbox queued;std::uint32_t cursor=0;bool lost=false;
    for(unsigned i=1;i<=5;++i){a.step=i;queued.publish(a);}
    for(unsigned i=1;i<=5;++i)check(queued.readNext(observed,cursor,lost)&&!lost&&observed.step==i);
    check(!queued.readNext(observed,cursor,lost));
    constexpr auto last=MeterMailbox::capacity+16u;
    for(unsigned i=6;i<=last;++i){a.step=i;queued.publish(a);}
    check(queued.readNext(observed,cursor,lost)&&lost&&observed.step==17);
    for(unsigned i=18;i<=last;++i)check(queued.readNext(observed,cursor,lost)&&!lost&&observed.step==i);
    queued.publish({});check(queued.readNext(observed,cursor,lost)&&!observed.active);
    unsigned cadenceCases=0;
    for(int rate:{8000,32000,44100,48000,88200,96000,176400,192000})
        for(int block:{1,64,127,257,1024,4096,8192}){
            MeterCadence cadence;cadence.prepare(rate);int at=0,ticks=0;
            while(at<rate*2){
                int remain=std::min(block,rate*2-at);
                while(remain){
                    const int n=cadence.span(remain);check(n>0&&n<=remain);
                    at+=n;remain-=n;
                    if(cadence.advance(n)){++ticks;check(at==ticks*rate/MeterCadence::hz);}
                }
            }
            check(ticks==120);cadence.reset();check(cadence.span(rate)==rate/MeterCadence::hz);++cadenceCases;
        }
    std::cout<<"RAPPSON_METER_CADENCE cases="<<cadenceCases<<" ticks_per_second="<<MeterCadence::hz<<"\n";
    std::cout<<"RappSon model failures: "<<failures<<"\n";return failures?1:0;
}
