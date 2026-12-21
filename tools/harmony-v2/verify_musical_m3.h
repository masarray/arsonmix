// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/builtin_fx/harmony_v2/HarmonyLiveRenderer.h"
#include <vector>
#include <cstdio>
#include <memory>
namespace arsonmix::harmony_v2 {
inline bool verifyFreshHarmonyTransition(){
    constexpr double rate=48000.,turn=6.2831853071795864769;
    constexpr int change=19200,readback=20992;
    std::vector<float> dry(24000);
    double phase=0.;
    for(std::size_t i=0;i<dry.size();++i){
        phase+=turn*(i<change?330.:294.)/rate;
        dry[i]=float(.125*(std::sin(phase)+.25*std::sin(2.*phase+.3)+.16*std::sin(3.*phase-.5)));
    }
    auto a=std::make_unique<HarmonyLiveRenderer>();
    auto b=std::make_unique<HarmonyLiveRenderer>();
    Controls c;c.mode=Mode::harmony;c.voices=3;c.mix=.5f;
    if(!a->prepare(rate)||!b->prepare(rate)||!a->setControls(c)||!b->setControls(c)
       ||a->latencySamples()!=0||b->latencySamples()!=0) return false;
    auto l=dry,r=dry,p=dry,q=dry;
    a->process(l.data(),r.data(),readback);
    // The old detector still held about 329 Hz here. The recent period
    // must corroborate the roughly 294 Hz step before accepting it.
    if(std::abs(a->trackedHz()-294.f)>1.f||a->musicalAnchor()!=62) return false;
    a->process(l.data()+readback,r.data()+readback,int(dry.size())-readback);
    for(int i=0;i<int(dry.size());i+=73)
        b->process(p.data()+i,q.data()+i,std::min(73,int(dry.size())-i));
    return l==p&&r==q;
}
inline bool verifyOneInconclusiveFrameKeepsBacking(){
    // Roughly 20 ms of weak, noisy vowel between stable voiced sections.
    // This deliberately exercises one missing pitch observation, not
    // silence detection and not a forced F0 or an injected target.
    constexpr int rate=48000, onset=18816, duration=960, count=32000;
    auto h=std::make_unique<HarmonyLiveRenderer>();
    Controls c;c.mode=Mode::harmony;c.mix=1.f;c.voices=3;
    if(!h->prepare(rate)||!h->setControls(c)||h->latencySamples()!=0)return false;
    LivePitch witness;witness.prepare(rate);witness.setExpressive(true);
    double phase=0.;std::uint32_t seed=123u;
    int heldSpans=0;
    for(int i=0;i<count;i+=32){
        std::array<float,32> l{},r{};
        for(int k=0;k<32;++k){
            phase+=6.283185307179586*(262.+2.3*std::sin((i+k)*.0007))/rate;
            seed=seed*1664525u+1013904223u;
            float voiced=float(.15*std::sin(phase)+.05*std::sin(phase*2)+.025*std::sin(phase*3));
            if(i+k>=onset&&i+k<onset+duration)
                voiced=.02f*voiced+.015f*(float(seed>>8)/16777216.f-.5f);
            l[k]=r[k]=voiced;witness.push(voiced);
        }
        h->process(l.data(),r.data(),32);
        if(i>=onset&&i<onset+duration+4000&&witness.hz()>0.f&&witness.confidence()==0.f){
            ++heldSpans;
            if(h->musicalAnchor()!=60)return false;
            for(const auto ratio:h->voiceRatios())if(ratio<.5f||ratio>2.f)return false;
        }
    }
    if(heldSpans<2)return false;
    std::array<float,4096> l{},r{};
    for(int i=0;i<8;++i){l.fill(0.f);r.fill(0.f);h->process(l.data(),r.data(),int(l.size()));}
    return h->trackedHz()==0.f&&h->musicalAnchor()==-1
        &&h->voiceRatios()==std::array<float,3>{}
        &&std::all_of(l.begin(),l.end(),[](float x){return std::abs(x)<1.e-6f;});
}
inline bool verifyMusicalM3(){
    if(!verifyOneInconclusiveFrameKeepsBacking()){
        std::fputs("Harmony V2 backing continuity after a single weak frame\n",stderr);
        return false;
    }
    if(!verifyFreshHarmonyTransition()){
        std::fputs("Harmony V2 fresh note transition regression\n",stderr);
        return false;
    }
    constexpr double pi=3.14159265358979323846;
    const auto hz=[](float note){return 440.f*std::exp2((note-69.f)/12.f);};
    HarmonyMusicalGesture g;g.observe(hz(60.f),.95f);
    for(int i=0;i<80;++i){g.observe(hz(60.f+.62f*std::sin(float(i)*.5f)),.95f);if(g.anchor()!=60)return false;}
    // A clean adjacent step commits after one confirming frame.
    g.observe(hz(60.f),.98f);
    g.observe(hz(61.f),.98f);if(g.anchor()!=60)return false;
    g.observe(hz(61.f),.98f);if(g.anchor()!=61)return false;
    g.observe(hz(62.8f),.95f);if(g.anchor()!=63)return false;
    g.observe(0,0);if(g.anchor()!=-1)return false;
    // Wide vibrato has legitimate extrema past the old retarget boundary.
    // It must not select a new scale step or erase the modulation.
    for(const float speed:{3.f,3.5f,4.5f,5.6f,7.f}){
        for(int phase=0;phase<24;++phase){
            g.reset();g.observe(hz(60.f),.99f);
            float lo=0.f,hi=0.f;
            for(int i=1;i<=189;++i){
                const double n=.9*std::min(1.,i/16.)*
                    std::sin(2*pi*(speed*i*.0145+phase/24.));
                g.observe(hz(float(60.+n)),.98f);
                if(g.anchor()!=60){
                    std::fprintf(stderr,"False anchor: %.1f Hz vibrato phase %d frame %d\n",speed,phase,i);
                    return false;
                }
                lo=std::min(lo,g.expression());hi=std::max(hi,g.expression());
            }
            if(lo>-.70f||hi<.70f)return false;
        }
    }
    // A straight note and a one-way slide must not create modulation.
    HarmonyBackingExpression roleMotion;
    for(int i=0;i<140;++i){
        const float straightOrBend=i<70?.09f:.09f+.004f*(i-70);
        roleMotion.observe(straightOrBend,.0145f);
        for(std::size_t role=0;role<3;++role)
            if(roleMotion.contour(straightOrBend,role)!=straightOrBend)return false;
    }
    // Backing roles follow established vibrato unequally; their deviations
    // stay zero-centred, bounded, and do not outlast the phrase.
    roleMotion.reset();
    std::array<double,3> sum{},sq{};
    for(int i=0;i<280;++i){
        const float residual=.42f*std::sin(float(2*pi)*5.4f*i*.0145f);
        roleMotion.observe(residual,.0145f);
        if(i<80)continue;
        for(std::size_t role=0;role<3;++role){
            const float v=roleMotion.contour(residual,role);
            if(!std::isfinite(v)||std::abs(v)>.50f)return false;
            sum[role]+=v;sq[role]+=v*v;
        }
    }
    if(!(sq[0]>sq[1]*1.10&&sq[1]>sq[2]*1.10))return false;
    for(double bias:sum)if(std::abs(bias/200.)>.02)return false;
    for(int i=0;i<20;++i)roleMotion.observe(0.f,.0145f);
    for(std::size_t role=0;role<3;++role)
        if(roleMotion.contour(0.f,role)!=0.f)return false;
    // An intentional semitone slide retains its shape until the singer
    // settles; certainty from one large detector jump may not cross a gap.
    for(float sign:{-1.f,1.f}){
        g.reset();g.observe(hz(60.f),.99f);
        for(float step:{.20f,.45f,.68f,.84f,.96f,1.f,1.f,1.f,1.f}){
            g.observe(hz(60.f+sign*step),.98f);
            if(g.anchor()!=60||g.expression()*sign<=0.f)return false;
        }
        g.observe(hz(60.f+sign),.98f);
        if(g.anchor()!=int(60+sign)||std::abs(g.expression())>.01f)return false;
        g.reset();g.observe(hz(60.f),.99f);
        g.observe(hz(60.f+sign),.99f);g.observe(hz(60.f+sign),.6f);
        g.observe(hz(60.f+sign),.99f);if(g.anchor()!=60)return false;
        g.observe(0.f,0.f);g.observe(hz(60.f+sign),.99f);
        if(g.anchor()!=int(60+sign))return false;
    }
    auto core=std::make_unique<HarmonyVoiceCore>();if(!core->prepare(48000.))return false;
    PreparedControls p;Controls c;c.mode=Mode::harmony;c.key=0;c.scale=Scale::major;c.mix=1.f;c.widener=0;
    if(!core->prepareControls(c,p))return false;
    // Nearest register alone can put both upper parts under the lead
    // after C4 -> G4, and the lower part above the reverse leap.
    HarmonyMusicalGesture roles;
    auto settled=[&](int note,const PreparedControls& cfg){
        Voicing v{};
        for(int i=0;i<12;++i){
            roles.observe(hz(float(note)),.98f,.0145f);
            v=roles.plan(hz(float(note)),cfg,48000.);
        }
        return v;
    };
    roles.reset();(void)settled(60,p);
    const auto cToG=settled(67,p);
    roles.reset();(void)settled(67,p);
    const auto gToC=settled(60,p);
    const auto exactPart=[](float ratio,int semitones){
        return ratio>0.f&&std::abs(12.f*std::log2(ratio)-float(semitones))<.01f;
    };
    if(!exactPart(cToG.ratios[0],4)||!exactPart(cToG.ratios[1],7)||!exactPart(cToG.ratios[2],-3)||
       !exactPart(gToC.ratios[0],4)||!exactPart(gToC.ratios[1],7)||!exactPart(gToC.ratios[2],-3))return false;
    for(const auto scale:{Scale::major,Scale::naturalMinor})for(int key=0;key<12;++key)
        for(const float shift:{-12.f,-6.f,0.f,6.f,12.f}){
            auto transposed=c;transposed.key=key;transposed.scale=scale;transposed.pitchSemitones=shift;
            PreparedControls cfg{};if(!core->prepareControls(transposed,cfg))return false;
            const int tonic=48+key;
            roles.reset();
            for(const int n:{tonic,tonic+7,tonic-5,tonic+12,tonic}){
                const auto v=settled(n,cfg);
                const auto nominal=planVoices(n,key,scale);
                if(!nominal||roles.anchor()!=n)return false;
                for(std::size_t role=0;role<3;++role){
                    if(!nominal->targetMidi[role]||v.ratios[role]<.5f||v.ratios[role]>2.f)return false;
                    const float intended=float(*nominal->targetMidi[role]-n)+shift;
                    const float rendered=12.f*std::log2(v.ratios[role]);
                    if(std::abs(std::remainder(rendered-intended,12.f))>.16f)return false;
                    if((intended>.05f&&rendered<-.05f)||(intended<-.05f&&rendered>.05f))return false;
                }
            }
        }
    g.observe(hz(60.f),.99f);auto neutral=g.plan(hz(60.f),p,48000.);
    g.observe(hz(60.4f),.99f);auto vibrato=g.plan(hz(60.4f),p,48000.);
    for(std::size_t role=0;role<3;++role){
        const float cents=1200.f*std::log2(hz(60.4f)*vibrato.ratios[role]/(hz(60.f)*neutral.ratios[role]));
        if(cents<20.f||cents>40.f)return false;
    }
    // On a C->D lead leap, a ratio slew alone can overshoot F4.
    // Absolute target motion must stay between E4 and F4.
    const float e=hz(64.f),f=hz(65.f),newLead=hz(62.f);
    const float first=stepHarmonyTargetHz(e,f,.5f*newLead,2.f*newLead,.1f);
    if(first<e||first>f)return false;
    float motion=first;for(int i=0;i<100;++i){const float next=stepHarmonyTargetHz(motion,f,.5f*newLead,2.f*newLead,.1f);if(next<motion||next>f)return false;motion=next;}
    if(std::abs(motion-f)>.01f)return false;
    // A +/-0.35 st vibrato must not flip a transposed role by an octave
    // when the legal ratio is very near 2.0.
    auto edge=c;edge.pitchSemitones=8.f;
    if(!core->prepareControls(edge,p))return false;
    g.reset();g.observe(hz(60.2f),.99f);
    if(g.plan(hz(60.2f),p,48000.).ratios[0]<1.95f)return false;
    for(int i=0;i<80;++i){const float v=hz(60.f+.35f*std::sin(float(i)*.35f));g.observe(v,.99f);const auto q=g.plan(v,p,48000.);if(q.ratios[0]<1.9f||q.ratios[0]>2.f)return false;}
    core.reset();
    for(double rate:{32000.,44100.,48000.,96000.,192000.}){
        LivePitch detector;detector.prepare(rate);detector.setExpressive(true);
        double phase=0.;
        for(int i=0;i<int(rate*.5);++i){phase+=2*pi*130./rate;detector.push(float(.2*std::sin(phase)+.08*std::sin(2*phase)));}
        if(std::abs(detector.hz()-130.f)>2.f)return false;
        for(int i=0;i<int(rate*.5);++i){phase+=2*pi*260./rate;detector.push(float(.2*std::sin(phase)+.08*std::sin(2*phase)));}
        if(std::abs(detector.hz()-260.f)>3.f)return false;
        for(int i=0;i<int(rate*.2);++i)detector.push(0.f);
        if(detector.hz()!=0.f||detector.confidence()!=0.f)return false;
        auto a=std::make_unique<HarmonyLiveRenderer>(),b=std::make_unique<HarmonyLiveRenderer>();
        if(!a->prepare(rate)||!b->prepare(rate)||a->latencySamples()!=0||a->backingLookbackSamples()!=std::lround(rate*.04))return false;
        if(!a->setControls(c)||!b->setControls(c))return false;
        // Full renderer, not just direct F0 input: ramp a slow ±90-cent
        // vibrato in after acquisition and check it over several cycles.
        double wetSquare=0.;
        int measured=0;
        float roleContrast=0.f;
        phase=0.;
        const int sweepSamples=int(rate*3.2);
        for(int i=0;i<sweepSamples;i+=32){
            std::array<float,32> lead{},left{},right{};
            const int span=std::min(32,sweepSamples-i);
            for(int k=0;k<span;++k){
                const double t=(i+k)/rate-.35;
                const double n=60.+.9*std::clamp(t/.232,0.,1.)*std::sin(2*pi*3.5*t);
                phase+=2*pi*hz(float(n))/rate;
                lead[k]=left[k]=right[k]=float(.17*std::sin(phase)+.075*std::sin(2*phase)+.035*std::sin(3*phase));
            }
            a->process(left.data(),right.data(),span);
            if(i/rate>.70){
                if(a->musicalAnchor()!=60){
                    std::fprintf(stderr,"Full renderer false anchor: %.0f Hz sample %d\n",rate,i);
                    return false;
                }
                const auto ratios=a->voiceRatios();
                if(i/rate>1.4&&ratios[0]>0.f&&ratios[2]>0.f)
                    roleContrast=std::max(roleContrast,std::abs(12.f*std::log2(
                        (ratios[0]/ratios[2])/(hz(64.f)/hz(57.f)))));
                for(int k=0;k<span;++k){
                    const double wet=left[k]-lead[k];
                    if(!std::isfinite(wet))return false;
                    wetSquare+=wet*wet;++measured;
                }
            }
        }
        if(measured==0||wetSquare/measured<1.e-4||roleContrast<.085f||roleContrast>.45f){
            std::fprintf(stderr,"Wet expression contrast: %.0f Hz %.4f semitones\n",rate,roleContrast);
            return false;
        }
        if(!a->prepare(rate)||!a->setControls(c))return false;
        // At full send a pure side transient must remain at sample zero.
        std::vector<float> l(257),r(257);l[0]=.75f;r[0]=-.75f;auto dl=l,dr=r;
        a->process(l.data(),r.data(),int(l.size()));if(l!=dl||r!=dr)return false;
        if(!a->prepare(rate)||!a->setControls(c))return false;
        const int count=int(rate*1.25);l.resize(count);r.resize(count);phase=0;
        for(int i=0;i<count;++i){
            const double t=i/rate,n=t<.10?60.:t<.45?60.+.90*std::sin(2*pi*5.6*(t-.10)):t<.8?62.:64.;
            phase+=2*pi*hz(float(n))/rate;
            l[i]=r[i]=float(.17*std::sin(phase)+.075*std::sin(phase*2)+.035*std::sin(phase*3));
        }
        auto dry=l,split=l,sr=r;
        a->process(l.data(),r.data(),count);
        int unstable=0,observed=0;
        for(int i=0;i<count;i+=73){
            b->process(split.data()+i,sr.data()+i,std::min(73,count-i));
            if(i>int(rate*.20)&&i<int(rate*.40)){++observed;if(b->musicalAnchor()!=60)++unstable;}
        }
        if(observed==0||unstable>observed/20||b->musicalAnchor()!=64)return false;
        const auto actual=b->voiceRatios();
        const std::array<int,3> notes{67,71,60};
        for(std::size_t role=0;role<3;++role){
            const double f=b->trackedHz()*actual[role],expected=hz(float(notes[role]));
            if(f<=0||std::abs(1200.*std::log2(f/expected))>35.)return false;
            // Measure actual new backing PCM, subtracting the direct dry.
            double re=0.,im=0.;const int begin=int(rate*1.0);
            for(int i=begin;i<count;++i){const double v=l[i]-dry[i],angle=2*pi*expected*i/rate;re+=v*std::cos(angle);im+=v*std::sin(angle);}
            if(2.*std::hypot(re,im)/(count-begin)<.003)return false;
        }
        if(l!=split||r!=sr)return false;
        double backing=0;for(int i=count/2;i<count;++i){if(!std::isfinite(l[i])||std::abs(l[i])>2.f)return false;backing+=std::abs(l[i]-dry[i]);}
        if(backing/count<.003)return false;
        // Actual active backing must not move/attenuate the stereo lead.
        if(!a->prepare(rate)||!a->setControls(c))return false;
        auto sl=dry,rr=dry;
        for(int i=0;i<count;i+=997){sl[i]+=.125f;rr[i]-=.125f;}
        const auto expectedL=sl,expectedR=rr;
        a->process(sl.data(),rr.data(),count);
        for(int i=0;i<count;++i)if(std::abs((sl[i]-rr[i])-(expectedL[i]-expectedR[i]))>2.e-6f)return false;
        // Real-time edits must never alter lead timing, even when the wet
        // send, key, register or role count changes during a held phrase.
        if(!a->prepare(rate)||!a->setControls(c))return false;
        sl=expectedL;rr=expectedR;
        for(int i=0;i<count;){
            const int boundary=std::min(count,i+int(rate*.125));
            auto edit=c;edit.mix=(i/int(rate*.125))%2?0.f:1.f;
            edit.voices=unsigned((i/int(rate*.125))%4);edit.key=(i/int(rate*.125))%12;
            edit.pitchSemitones=float((i/int(rate*.125))%5-2);
            if(!a->setControls(edit))return false;
            a->process(sl.data()+i,rr.data()+i,boundary-i);i=boundary;
        }
        for(int i=0;i<count;++i)if(std::abs((sl[i]-rr[i])-(expectedL[i]-expectedR[i]))>2.e-6f)return false;
        for(bool zeroRoles:{false,true}){
            auto off=c;off.mix=zeroRoles?1.f:0.f;off.voices=zeroRoles?0u:3u;
            if(!a->prepare(rate)||!a->setControls(off))return false;
            sl=expectedL;rr=expectedR;a->process(sl.data(),rr.data(),count);
            if(sl!=expectedL||rr!=expectedR)return false;
        }
        std::printf("M3 %.0f Hz: octave recovery, stable anchor, three backing frequencies, zero lead/PDC, live edits, stereo side and partition PASS\n",rate);
    }
    return true;
}
}
