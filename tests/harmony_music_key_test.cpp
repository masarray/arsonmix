// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/HarmonyMusicKey.h"
#include "../engine/builtin_fx/HarmonyDsp.h"
#include "../engine/builtin_fx/harmony_v2/HarmonyChordPlan.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>
using namespace armix::harmony;
static void need(bool test,const char* reason){
    if(!test){std::cerr<<reason<<"\n";std::exit(2);}
}
static void sendChord(MusicKeyDetector& detector,double sampleRate,
                      const std::vector<double>& pitches,double seconds,int partition=127){
    const int size=static_cast<int>(seconds*sampleRate);
    std::vector<float> left(static_cast<std::size_t>(size));
    std::vector<float> right(static_cast<std::size_t>(size));
    for(int i=0;i<size;++i){
        double sample=0.;
        for(const auto pitch:pitches)
            sample+=.28*std::sin(6.283185307179586*pitch*i/sampleRate)/
                   static_cast<double>(pitches.size());
        left[static_cast<std::size_t>(i)]=static_cast<float>(sample);
        right[static_cast<std::size_t>(i)]=static_cast<float>(sample);
    }
    for(int pos=0;pos<size;pos+=partition)
        detector.process(left.data()+pos,right.data()+pos,
                         std::min(partition,size-pos));
}
static void chordVoicesFromRealMusic(){
    using namespace arsonmix::harmony_v2;
    constexpr int heldC=60;
    const auto isExactFallback=[](const auto& planned,const auto& old){
        return planned&&old&&planned->anchorMidi==old->anchorMidi&&planned->targetMidi==old->targetMidi;
    };
    const auto plain=planVoices(heldC,0,Scale::major);
    need(isExactFallback(planChordVoices(heldC,0,Scale::major,-1,-1),plain),
        "unknown chord did not preserve the exact Manual-key plan");
    std::array<std::optional<int>,3> reference{};
    for(int chunk:{64,127,256}){
        const double rate=48000.;
        MusicKeyDetector detector;
        need(detector.prepare(rate),"triad detector could not prepare");
        sendChord(detector,rate,{261.625565,329.627557,391.995436},.5,chunk);
        auto chord=detector.chordEstimate();
        need(chord.root==0&&chord.quality==0,"triad detector did not acquire C major");
        const auto first=planChordVoices(heldC,0,Scale::major,chord.root,chord.quality);
        need(first&&first->anchorMidi==heldC&&first->targetMidi[0]&&first->targetMidi[1]&&first->targetMidi[2],
            "C major did not keep the lead and three legal backing roles");
        need(*first->targetMidi[0]==64&&*first->targetMidi[1]==67,
            "C major upper roles are not the nearest E and G");
        std::array<int,3> previous{-1,-1,-1};
        for(std::size_t i=0;i<previous.size();++i)previous[i]=first->targetMidi[i].value_or(-1);

        sendChord(detector,rate,{220.,261.625565,329.627557},.5,chunk);
        chord=detector.chordEstimate();
        need(chord.root==9&&chord.quality==1,"triad detector did not switch to A minor");
        // Keep Manual C major and the lead C fixed, change only the actual chord.
        const auto next=planChordVoices(heldC,0,Scale::major,chord.root,chord.quality,previous);
        need(next&&next->anchorMidi==heldC&&next->targetMidi[0]==first->targetMidi[0]&&next->targetMidi[1]==69,
            "held C did not retain the common E and move G to the nearest legal A");
        for(const auto tone:next->targetMidi)
            need(tone&&chordContains(*tone,9,1),"new chord emitted a non-triad backing note");
        need(*next->targetMidi[1]-*next->targetMidi[0]>=2&&*next->targetMidi[2]<heldC,
            "backing voices crossed, collided or lost their high/higher/low roles");
        if(chunk==64)reference=next->targetMidi;
        else need(reference==next->targetMidi,"chord plan changed with callback partition");

        // No third: existing hysteresis must clear the old A minor, not retain it.
        sendChord(detector,rate,{261.625565,391.995436},.6,chunk);
        chord=detector.chordEstimate();
        need(!chord.valid()&&isExactFallback(
            planChordVoices(heldC,0,Scale::major,chord.root,chord.quality,previous),plain),
            "ambiguous open fifth retained old chord or replaced the key fallback");
        detector.reset();
        need(!detector.chordEstimate().valid(),"guide-source reset retained chord");
        const auto single=planChordVoices(heldC,0,Scale::major,0,0,previous,1);
        need(single&&single->targetMidi[0]&&!single->targetMidi[1]&&!single->targetMidi[2],
            "requested one-voice voicing still emitted additional roles");
    }
}
// Hold the tonic key across a fast I–V–vi–IV turn. The accompaniment
// changes voicing/inversion but not tonal center, like a live keyboard part.
static void fastProgressionDoesNotWaitForNewKey(){
    for(const auto rate:{44100.,48000.,96000.}){
        for(const int chunk:{64,257}){
            MusicKeyDetector detector;
            need(detector.prepare(rate),"fast progression prepare failed");
            sendChord(detector,rate,{261.625565,329.627557,391.995436},3.5,chunk);
            const auto key=detector.estimate();
            need(key.key==0&&key.scale==0,"fast progression lost initial C major");
            const auto step=[&](const std::vector<double>& notes,int root,int quality){
                sendChord(detector,rate,notes,.165,chunk);
                const auto chord=detector.chordEstimate();
                if(chord.root!=root||chord.quality!=quality)
                    std::cerr<<rate<<" Hz/"<<chunk<<": "<<chord.root<<"/"<<chord.quality
                             <<" expected "<<root<<"/"<<quality<<" within 165ms\n";
                need(chord.root==root&&chord.quality==quality,
                     "backing chord missed a fast progression step");
                need(detector.estimate().key==key.key&&detector.estimate().scale==key.scale,
                     "chord transition incorrectly changed the global key");
            };
            step({246.941651,293.664768,391.995436},7,0); // G/B
            step({261.625565,329.627557,440.0},9,1); // Am/C
            step({261.625565,349.228231,440.0},5,0); // F/C
            step({261.625565,329.627557,391.995436},0,0);
            sendChord(detector,rate,{261.625565,391.995436},.235,chunk);
            need(!detector.chordEstimate().valid(),"ambiguous fifth held an obsolete chord");
            need(detector.peakChordScoresPerSample()==2,"chord scoring exceeded its bounded work");
        }
    }
}
static void seventhEvidenceAndVoicing(){
    using namespace arsonmix::harmony_v2;
    for(const double rate:{44100.,48000.,96000.}){
        for(const int chunk:{64,257}){
            MusicKeyDetector detector;
            need(detector.prepare(rate),"seventh detector prepare");
            sendChord(detector,rate,{195.997718,246.941651,293.664768},.60,chunk);
            need(detector.chordEstimate().seventh==0,"plain triad invented a seventh");
            sendChord(detector,rate,{195.997718,246.941651,293.664768,349.228231},.02,chunk);
            sendChord(detector,rate,{195.997718,246.941651,293.664768},.06,chunk);
            need(detector.chordEstimate().seventh==0,"passing note mistaken for stable seventh");
            sendChord(detector,rate,{195.997718,246.941651,293.664768,349.228231},.48,chunk);
            const auto g=detector.chordEstimate();
            need(g.root==7&&g.quality==0&&g.seventh==10,"G7 lost its F guide tone");
            const auto p=planChordVoices(67,0,Scale::major,g.root,g.quality,{-1,-1,-1},3,g.seventh);
            need(p&&p->targetMidi[0]==71&&p->targetMidi[1]==74&&p->targetMidi[2]==65,
                 "G7 did not add F below the lead while retaining B and D above");
            sendChord(detector,rate,{261.625565,329.627557,391.995436,493.883301},.48,chunk);
            const auto c=detector.chordEstimate();
            need(c.root==0&&c.quality==0&&c.seventh==11,"Cmaj7 lost its B guide tone");
            sendChord(detector,rate,{220.,261.625565,329.627557,391.995436},.48,chunk);
            const auto a=detector.chordEstimate();
            need(a.root==9&&a.quality==1&&a.seventh==10,"Am7 lost its G guide tone");
            sendChord(detector,rate,{220.,261.625565,329.627557},.4,chunk);
            need(detector.chordEstimate().seventh==0,"Am held a stale seventh after the extension ended");
        }
    }
}
int main(){
    chordVoicesFromRealMusic();
    fastProgressionDoesNotWaitForNewKey();
    seventhEvidenceAndVoicing();
    // Previously candidateHold_ stopped at 12 while a replacement key needed
    // confidence > 0.10: valid 0.045..0.10 candidates could NEVER take over.
    // Exercise the exact policy independently of spectral fixture sensitivity.
    need(!acceptMusicKeyCandidate(true,false,.07f,7),
         "weak music key changed before required hold");
    need(!acceptMusicKeyCandidate(true,false,.07f,12),
         "moderate-confidence music key changed prematurely");
    need(!acceptMusicKeyCandidate(true,false,.07f,19),
         "moderate-confidence music key changed before stable hold");
    need(acceptMusicKeyCandidate(true,false,.07f,20),
         "stable moderately confident new music key stayed stuck forever");
    need(acceptMusicKeyCandidate(true,false,.12f,8),
         "strong new key did not switch after initial stable hold");
    need(acceptMusicKeyCandidate(false,false,.06f,8),
         "initial key was not acquired after stable hold");
    need(acceptMusicKeyCandidate(true,true,.06f,8),
         "accepted key confidence update incorrectly blocked");

    MusicKeyDetector bad;
    need(!bad.prepare(8000.)&&!bad.prepare(384000.),"unsafe sample rate accepted");
    for(const double rate:{48000.,96000.}){
        MusicKeyDetector c;need(c.prepare(rate),"C-major detector preparation failed");
        sendChord(c,rate,{261.625565,329.627557,391.995436},3.5);
        auto estimate=c.estimate();
        need(estimate.valid()&&estimate.key==0&&estimate.scale==0,
             "C-major music track did not produce stable C major");
        need(estimate.confidence>=.045f,"C-major confidence lower than acceptance");
        need(c.peakKeyScoresPerSample()>0 &&
             c.peakKeyScoresPerSample()<=MusicKeyDetector::maxKeyScoresPerDecimatedSample,
             "music key correlation burst exceeded bounded audio sample budget");
        need(c.peakRotorNormalizationsPerSample()>0 &&
             c.peakRotorNormalizationsPerSample()<=MusicKeyDetector::maxRotorNormalizationsPerDecimatedSample,
             "music rotor maintenance burst exceeded audio sample budget");
        // Source-channel silence invalidates old guidance; Manual is safe.
        sendChord(c,rate,{0.},1.4);
        need(!c.estimate().valid(),"silent music source kept stale key");
        MusicKeyDetector am;need(am.prepare(rate),"A-minor detector preparation failed");
        sendChord(am,rate,{220.,261.625565,329.627557},3.5);
        estimate=am.estimate();
        need(estimate.valid()&&estimate.key==9&&estimate.scale==1,
             "A-minor music track did not identify natural minor");
        am.reset();need(!am.estimate().valid(),"channel retarget retained stale key");
        // Extreme polarity-inverted stereo music still contains C-major PCM.
        MusicKeyDetector opposed;
        need(opposed.prepare(rate),"opposed music prepare failed");
        const int frames=static_cast<int>(rate*3.5);
        std::vector<float> invL(static_cast<std::size_t>(frames));
        std::vector<float> invR(static_cast<std::size_t>(frames));
        for(int i=0;i<frames;++i){
            const double t=static_cast<double>(i)/rate;
            const float v=static_cast<float>(.09*(
                std::sin(6.283185307179586*261.625565*t)+
                std::sin(6.283185307179586*329.627557*t)+
                std::sin(6.283185307179586*391.995436*t)));
            invL[static_cast<std::size_t>(i)]=v;
            invR[static_cast<std::size_t>(i)]=-v;
        }
        for(int i=0;i<frames;i+=64)
            opposed.process(invL.data()+i,invR.data()+i,
                            std::min(64,frames-i));
        estimate=opposed.estimate();
        need(estimate.valid()&&estimate.key==0&&estimate.scale==0,
             "opposed stereo music failed C-major evidence");
        sendChord(opposed,rate,{0.},1.4);
        need(!opposed.estimate().valid(),"opposed source retained stale key");

    }
    // Real chroma PCM across C major -> A minor -> disconnected guide -> C
    // major again, with alternate 64/127/256 ASIO-like partitions. This was
    // missing from the old one-key-per-detector tests and catches stale-key
    // revisions as well as callback-grain dependence.
    for(int chunk:{64,127,256}){
        MusicKeyDetector live;
        need(live.prepare(48000.),"transition music preparation failed");
        sendChord(live,48000.,{261.625565,329.627557,391.995436},4.5,chunk);
        const auto c=live.estimate();
        need(c.valid()&&c.key==0&&c.scale==0,
             "C major not acquired in live music transition sequence");
        sendChord(live,48000.,{220.,261.625565,329.627557},5.0,chunk);
        const auto a=live.estimate();
        need(a.valid()&&a.key==9&&a.scale==1,
             "new A minor key did not replace C major after stable evidence");
        sendChord(live,48000.,{0.},1.4,chunk);
        need(!live.estimate().valid(),"stopped guide retained an obsolete key");
        sendChord(live,48000.,{261.625565,329.627557,391.995436},3.5,chunk);
        const auto restarted=live.estimate();
        need(restarted.valid()&&restarted.key==0&&restarted.scale==0,
             "music restarted on a different key failed to reacquire");
        need(live.peakKeyScoresPerSample()==
                 MusicKeyDetector::maxKeyScoresPerDecimatedSample,
             "tiled tonal evaluation did not exercise its work budget");
    }
    // Manual Key stays unchanged when the music detector has no evidence;
    // selection is an audio-thread-only, valid other-ChannelId control packet.
    auto engine=std::make_unique<Engine>();
    need(engine->prepare(48000.),"vocal DSP prepare failed");
    Settings s;s.key=2;s.scale=1;s.guideMode=1;s.guideChannelId=777;
    need(engine->setSettings(s),"music guide settings rejected");
    need(engine->effectiveKey()==2&&engine->effectiveScale()==1,
         "ambiguous guide did not retain manual fallback");
    engine->setGuideKey(0,0);
    need(engine->effectiveKey()==0&&engine->effectiveScale()==0,
         "valid music channel guide not applied");
    engine->setGuideKey(-1,-1);
    need(engine->effectiveKey()==2&&engine->effectiveScale()==1,
         "lost music reverted to incorrect manual key");
    Settings invalid=s;invalid.guideMode=0;
    need(!valid(invalid),"manual mode accepted nonzero music channel");
    Settings manual=s;manual.guideMode=0;manual.guideChannelId=0;
    need(engine->setSettings(manual),"manual source switch failed");
    engine->setGuideKey(0,0);
    need(engine->effectiveKey()==2&&engine->effectiveScale()==1,
         "manual key was overridden by unsolicited music");
    std::cout<<"Harmony manual/music guide: real PCM chroma C/A minor, silence, "
                "stable fallback and source settings PASS\n";
}
