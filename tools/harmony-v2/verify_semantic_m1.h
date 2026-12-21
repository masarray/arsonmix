// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/builtin_fx/harmony_v2/HarmonyLiveRenderer.h"
#include "../../engine/builtin_fx/harmony_v2/HarmonyMusicGuide.h"
#include <vector>
#include <cstdio>
#include "verify_musical_m3.h"
namespace arsonmix::harmony_v2 {
inline bool verifySemanticM1(){
    constexpr double pi=3.14159265358979323846;
    constexpr double rate=48000.,source=146.8324;
    const auto tone=[&](bool pure=false){std::vector<float> x(96000);for(std::size_t i=0;i<x.size();++i)x[i]=float(.23*std::sin(2*pi*source*i/rate)+(pure?0.:.12*std::sin(4*pi*source*i/rate)+.05*std::sin(6*pi*source*i/rate)));return x;};
    const auto amp=[&](const auto& x,double hz){double a=0,b=0;for(std::size_t i=x.size()/2;i<x.size();++i){const auto p=2*pi*hz*i/rate;a+=x[i]*std::cos(p);b+=x[i]*std::sin(p);}return 4*std::hypot(a,b)/x.size();};
    HarmonyLiveRenderer r;
    HarmonyVoiceCore core;
    if(!core.prepare(rate))return false;
    // Read-only music input, guarded by accepted identity and a bounded timeout.
    HarmonyMusicGuide guide;guide.prepare(rate);guide.select(41);
    auto guideTrack=tone(); // overwrite with three stable C major pitch classes
    for(std::size_t i=0;i<guideTrack.size();++i){
        const auto t=double(i)/rate;
        guideTrack[i]=float(.09*(std::sin(2*pi*261.625565*t)+
            std::sin(2*pi*329.627557*t)+std::sin(2*pi*391.995436*t)));
    }
    const auto unchangedGuide=guideTrack;
    guide.observe(99,guideTrack.data(),guideTrack.data(),int(guideTrack.size()));
    if(guide.estimate().valid())return false;
    for(int i=0;i<2;++i)guide.observe(41,guideTrack.data(),guideTrack.data(),int(guideTrack.size()));
    const auto learned=guide.estimate();
    if(!learned.valid()||learned.key!=0||learned.scale!=0||guideTrack!=unchangedGuide)return false;
    Controls manual;manual.key=2;manual.scale=Scale::naturalMinor;manual.mode=Mode::harmony;manual.mix=0.f;
    if(!r.prepare(rate)||r.latencySamples()!=0||!r.setControls(manual))return false;
    r.setMusicKey(learned.key,Scale::major);
    auto dry=tone(),dryR=dry;const auto mixZeroReference=dry;
    r.process(dry.data(),dryR.data(),int(dry.size()));
    if(dry!=mixZeroReference||dryR!=mixZeroReference)return false; // dry path stays sample-exact
    // Exercise the real per-frame voicing twice with identical lead PCM.
    // The manual/key-follow switch must change the backing target, not the dry samples.
    manual.mix=.35f;if(!r.setControls(manual))return false;
    auto eLead=mixZeroReference;
    for(std::size_t i=0;i<eLead.size();++i){
        const double phase=2*pi*329.62756*i/rate;
        eLead[i]=float(.23*std::sin(phase)+.12*std::sin(2*phase)+.05*std::sin(3*phase));
    }
    dry=eLead;dryR=dry;r.process(dry.data(),dryR.data(),int(dry.size()));
    const auto guidedRatios=r.voiceRatios();
    r.setMusicKey(-1);
    dry=eLead;dryR=dry;r.process(dry.data(),dryR.data(),int(dry.size()));
    const auto manualRatios=r.voiceRatios();
    bool changed=false;
    for(std::size_t i=0;i<guidedRatios.size();++i)
        changed|=guidedRatios[i]>0.f&&manualRatios[i]>0.f&&
                 std::abs(guidedRatios[i]-manualRatios[i])>.03f;
    if(!changed)return false;
    guide.advance(72000);
    if(guide.estimate().valid())return false;
    guide.observe(41,guideTrack.data(),guideTrack.data(),128);
    if(guide.estimate().valid())return false; // still Manual until new evidence arrives
    guide.select(42);guide.observe(41,guideTrack.data(),guideTrack.data(),int(guideTrack.size()));
    if(guide.estimate().valid())return false;
    std::puts("Harmony V2 guide identity, Manual fallback, relative harmony and dry PCM PASS");

    for(float semitones:{-12.f,-7.f,0.f,7.f,12.f}){
        Controls c; c.mode=Mode::harmony;c.pitchSemitones=semitones;c.voices=3;
        PreparedControls p;if(!core.prepareControls(c,p))return false;
        for(int key=0;key<12;++key)for(auto scale:{Scale::major,Scale::naturalMinor}){
            c.key=key;c.scale=scale;if(!core.prepareControls(c,p))return false;
            for(int note=36;note<=81;++note){
                const float hz=440.f*std::exp2(float(note-69)/12.f);
                auto v=prepareVoicing(hz,p,rate);
                for(auto ratio:v.ratios)if(!(ratio>=.5f&&ratio<=2.f))return false;
            }
        }
        c.mode=Mode::shift;c.mix=1.f;c.voices=0;c.lowCutHz=0;c.highCutHz=15000;c.widener=0;
        if(!r.prepare(rate,false)||!r.setControls(c))return false;
        // Pure input excludes the octave-up false positive from an existing
        // source harmonic. Downshift must create real subharmonic energy.
        auto left=tone(true),right=left,split=left,splitR=right;
        r.process(left.data(),right.data(),int(left.size()));
        const double target=source*std::exp2(semitones/12.);
        const double magnitude=amp(left,target);
        std::printf("M1 shift %.1f st -> %.2f Hz magnitude %.5f\n",double(semitones),target,magnitude);
        const double residual=amp(left,source);
        std::printf("M1 source residual %.5f\n",residual);
        if(magnitude<.035||(semitones!=0.f&&magnitude<2.*residual)||!std::all_of(left.begin(),left.end(),[](float v){return std::isfinite(v);}))return false;
        if(!r.prepare(rate,false)||!r.setControls(c))return false;
        for(int i=0;i<int(split.size());i+=127)r.process(split.data()+i,splitR.data()+i,std::min(127,int(split.size())-i));
        if(split!=left||splitR!=right)return false;
    }
    Controls c;c.mode=Mode::harmony;c.voices=0;c.mix=1.f;
    if(!r.prepare(rate,false)||!r.setControls(c))return false;
    auto x=tone(),y=x,original=x;r.process(x.data(),y.data(),int(x.size()));
    for(std::size_t i=1920;i<x.size();++i)if(x[i]!=original[i-1920]||y[i]!=original[i-1920])return false;
    // Live voice-count edit must converge to the same delayed dry path.
    c.voices=3;if(!r.setControls(c))return false;
    x=original;y=original;r.process(x.data(),y.data(),int(x.size()));
    c.voices=0;if(!r.setControls(c))return false;
    x=original;y=original;r.process(x.data(),y.data(),int(x.size()));
    for(std::size_t i=x.size()/2;i<x.size();++i)if(x[i]!=original[i-1920]||y[i]!=original[i-1920])return false;
    // Legacy zero-role fully wet remains silent: compatibility, not a new mode.
    c.mode=Mode::legacy;
    if(!r.prepare(rate,false)||!r.setControls(c))return false;
    x=original;y=original;r.process(x.data(),y.data(),int(x.size()));
    if(amp(x,source)>.00001)return false;
    // Continuous mode changes, no non-finite output and no zero-energy tail.
    c.mode=Mode::shift;c.pitchSemitones=12;c.lowCutHz=0;c.highCutHz=15000;
    if(!r.setControls(c))return false;
    x=tone(true);y=x;r.process(x.data(),y.data(),int(x.size()));
    if(amp(x,source*2)<.035||amp(x,source*2)<2.*amp(x,source)||!std::all_of(x.begin(),x.end(),[](float v){return std::isfinite(v);}))return false;
    // Shift with unvoiced audio must not become a wet-only mute.
    if(!r.prepare(rate,false)||!r.setControls(c))return false;
    std::uint32_t random=123u;for(auto& sample:x){random=random*1664525u+1013904223u;sample=(float(random>>8)/16777216.f-.5f)*.2f;}
    y=x;const auto input=x;r.process(x.data(),y.data(),int(x.size()));
    double power=0.,inputPower=0.;for(std::size_t i=x.size()/2;i<x.size();++i){power+=double(x[i])*x[i];inputPower+=double(input[i-1920])*input[i-1920];}
    if(power<inputPower*.25||r.trackedHz()!=0.f)return false;
    std::puts("M1 semantic PCM and exhaustive register planning PASS");return verifyMusicalM3();
}
}
