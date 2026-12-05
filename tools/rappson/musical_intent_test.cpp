// SPDX-License-Identifier: AGPL-3.0-only
#include "dsp/Engine.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>
using namespace rappson;
using namespace rappson::dsp;
static void req(bool b,const char* why){if(!b){std::cerr<<"M6B_FAIL "<<why<<'\n';std::exit(1);}}
static void model(){
    unsigned oldChanges=0,newChanges=0;
    for(float base:{45.f,57.f,69.f,81.f}){
        NoteDecision old;PhraseNoteDecision natural;natural.prepare(1000.);
        int a=-1,b=-1;
        for(unsigned i=0;i<1600;++i){
            const float m=base+(i<200?0.f:.70f*std::sin(2.f*pi*5.f*(i-200)/1000.f));
            const int p=nearestNote(m,0xfff);
            const int x=old.update(m,p,0xfff,.97f,6),y=natural.update(m,p,0xfff,.97f,6,1.f);
            if(i>=200){oldChanges+=x!=a;newChanges+=y!=b;}
            a=x;b=y;
        }
        req(b==static_cast<int>(base),"sustained wide vibrato intended centre");
        unsigned delay=0;
        for(;delay<30;++delay)if(natural.update(base+1,static_cast<int>(base)+1,0xfff,.97f,6,1.f)==base+1)break;
        req(delay<20,"centred semitone transition bounded");
        req(natural.update(base+5,static_cast<int>(base)+5,0xfff,.97f,6,1.f)==base+5,"large transition immediate");
        const unsigned mask=1u<<((static_cast<unsigned>(base)+6)%12);
        req(natural.update(base+6,static_cast<int>(base)+6,mask,.97f,6,1.f)==base+6,"excluded note replaced immediately");
        natural.interrupt();natural.reset();
        req(natural.update(base-2,static_cast<int>(base)-2,0xfff,.97f,6,1.f)==base-2,"new phrase acquires immediately");
    }
    req(oldChanges>0&&newChanges==0,"reduce wide-vibrato boundary chatter");
    std::cout<<"M6B_INTENT_MODEL old_switches="<<oldChanges<<" candidate_switches="<<newChanges<<'\n';
    NoteDecision old;PhraseNoteDecision hard;hard.prepare(1000.);
    for(unsigned i=0;i<10000;++i){
        const float m=60.f+3.f*std::sin(.013f*i)+.7f*std::sin(.05f*i);
        const unsigned mask=i<5000?0xfffu:0xab5u;const int p=nearestNote(m,mask);
        req(old.update(m,p,mask,.93f,6)==hard.update(m,p,mask,.93f,6,0.f),"hard policy exact decision parity");
    }
}
struct Result {std::vector<float> pcm;unsigned switches=0,voiced=0,wrong=0;int finalNote=-1;};
template<class E> static Result render(double rate,float base,float humanize,int block){
    auto e=std::make_unique<E>();req(e->prepare(rate,LatencyMode::balanced32,QualityMode::advanced),"prepare");
    PreviewPort p;p.write(Param::scale,2);p.write(Param::input,3);p.write(Param::fxOn,0);p.write(Param::play,0);
    p.write(Param::tune,1);p.write(Param::formant,1);p.write(Param::humanize,humanize);p.write(Param::retune,3);
    req(e->trySetParameters(p.capture()),"state");
    const unsigned n=static_cast<unsigned>(rate*2.4),hop=static_cast<unsigned>(rate*.001),lat=e->latencySamples();
    Result out;out.pcm.resize(n);double phase=0;
    for(unsigned i=0;i<n;++i){
        const double t=i/rate;
        const double midi=t<.25?base:t<1.7?base+.70*std::sin(2.*pi*5.*(t-.25)):base+1;
        phase+=2.*pi*440.*std::exp2((midi-69.)/12.)/rate;
        out.pcm[i]=static_cast<float>(.17*std::sin(phase)+.08*std::sin(2.*phase+.2)+.04*std::sin(3.*phase+.4));
    }
    int last=-1;
    for(unsigned at=0;at<n;){
        const unsigned end=std::min(n,((at/hop)+1)*hop);
        const unsigned take=std::min(static_cast<unsigned>(block),end-at);
        e->processPrepared(out.pcm.data()+at,nullptr,static_cast<int>(take));at+=take;
        if(at%hop)continue;
        const auto t=e->telemetry();
        if(at>lat+rate*.45&&at<lat+rate*1.65&&t.voiced){
            ++out.voiced;if(t.targetNote!=static_cast<int>(base))++out.wrong;
            if(last>=0&&last!=t.targetNote)++out.switches;
            last=t.targetNote;
        }
        if(at>lat+rate*2.1&&t.voiced)out.finalNote=t.targetNote;
    }
    for(float v:out.pcm)req(std::isfinite(v)&&std::abs(v)<=8.f,"bounded PCM");
    req(out.voiced>700,"actual detector voiced coverage");
    req(out.finalNote==static_cast<int>(base)+1,"actual detector follows sustained semitone");
    return out;
}
int main(){
    model();
    unsigned oldSwitch=0,newSwitch=0,oldWrong=0,newWrong=0;
    for(double rate:{32000.,48000.,96000.})for(float base:{45.f,57.f,69.f,81.f}){
        const auto a=render<FocusedEngine>(rate,base,100.f,64),b=render<MusicalFocusedEngine>(rate,base,100.f,64);
        const auto partition=render<MusicalFocusedEngine>(rate,base,100.f,257);
        req(b.pcm==partition.pcm,"focused musical partition parity");
        oldSwitch+=a.switches;newSwitch+=b.switches;oldWrong+=a.wrong;newWrong+=b.wrong;
        std::cout<<"M6B_INTENT_AUDIO rate="<<rate<<" midi="<<base<<" old_switches="<<a.switches<<" new_switches="<<b.switches<<" old_wrong="<<a.wrong<<" new_wrong="<<b.wrong<<'\n';
    }
    const auto a=render<FocusedEngine>(48000.,57.f,0.f,64),b=render<MusicalFocusedEngine>(48000.,57.f,0.f,64);
    req(a.pcm==b.pcm,"hard tuning PCM parity");
    req(oldSwitch>0&&newSwitch<oldSwitch&&newWrong<oldWrong,"aggregate intended-note improvement");
    std::cout<<"M6B_INTENT_PASS old_switches="<<oldSwitch<<" candidate_switches="<<newSwitch<<" old_wrong="<<oldWrong<<" candidate_wrong="<<newWrong<<'\n';
}
