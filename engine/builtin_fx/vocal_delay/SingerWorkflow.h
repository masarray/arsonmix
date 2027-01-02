// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeSession.h"
#include <array>
#include <algorithm>
#include <limits>
namespace armix::builtin_fx::vocal_delay {
struct SingerPreset {const char* name;float time,feedback,echo,duck,hp,lp;StereoMode mode;const char* description;EchoStyle style=EchoStyle::classic;float attack=10.f,release=180.f;ThrowMode throwMode=ThrowMode::off;};
// Stage candidates: full voicing, not just a delay-time shortcut.
// Existing factory settings are retained below; saved parameter payloads are unchanged.
inline constexpr std::size_t stagePresetCount=12;
inline constexpr std::size_t concertPresetStart=25,concertPresetCount=8;
inline constexpr std::array<SingerPreset,33> singerPresets{{
 {"Smart Live",300,.24f,.23f,.92f,180,4800,StereoMode::stereo,"All-round clear vocal with warm stereo echoes",EchoStyle::dual,5,160},
 {"Sweet Pop",260,.24f,.22f,.83f,160,5800,StereoMode::stereo,"Modern clear wide pop",EchoStyle::dual,5,130},
 {"Romantic Ballad",480,.36f,.27f,.96f,190,4400,StereoMode::stereo,"Soft emotional phrase tails",EchoStyle::dual,5,210},
 {"Golden Dangdut",230,.23f,.22f,.90f,210,5100,StereoMode::stereo,"Warm rhythmic clarity for fast lyrics",EchoStyle::dual,4,125},
 {"Acoustic Soul",105,.08f,.16f,.48f,130,6500,StereoMode::stereo,"Intimate subtle stereo thickness",EchoStyle::dual,7,115},
 {"Rock Stage",190,.18f,.20f,.84f,220,4100,StereoMode::stereo,"Focused powerful vocal",EchoStyle::dual,4,125},
 {"Dance Bounce",280,.30f,.25f,.94f,230,5200,StereoMode::pingPong,"Rhythmic stereo movement",EchoStyle::voiced,4,140},
 {"Silky Ping Pong",380,.33f,.25f,1.f,190,5000,StereoMode::pingPong,"Soft alternating echoes",EchoStyle::voiced,5,175},
 {"Grand Concert",550,.38f,.27f,.98f,200,4200,StereoMode::stereo,"Large warm stage tails",EchoStyle::dual,5,220},
 {"Dreamy Space",750,.42f,.28f,.97f,250,3600,StereoMode::stereo,"Soft atmospheric depth",EchoStyle::dual,6,240},
 {"Vintage Slap",95,.04f,.18f,.30f,150,4300,StereoMode::mono,"Rounded short analog-style slap",EchoStyle::tape,8,110},
 {"Clear Speech",75,0.f,.045f,.95f,260,3500,StereoMode::mono,"Minimal ambience for spoken words",EchoStyle::voiced,3,90},
 {"Live Vocal",320,.30f,.22f,.20f,150,5500,StereoMode::stereo,"An easy everyday echo"},
 {"Classic Slap",100,0,.20f,.10f,120,6500,StereoMode::mono,"Short and thick"},
 {"Pop Echo",280,.35f,.22f,.25f,150,6000,StereoMode::stereo,"Bright rhythmic repeats"},
 {"Ballad",520,.45f,.25f,.30f,170,5000,StereoMode::stereo,"Soft, spacious repeats"},
 {"Concert",650,.50f,.25f,.35f,180,5000,StereoMode::stereo,"Longer stage-style echo"},
 {"Long Echo",850,.60f,.22f,.40f,200,4500,StereoMode::stereo,"Longer trailing phrases"},
 {"Ping Pong",380,.40f,.24f,.25f,150,6000,StereoMode::pingPong,"Alternating left and right"},
 {"Dreamy",1100,.65f,.28f,.45f,220,4200,StereoMode::stereo,"Soft and atmospheric"},
 {"Studio Clean",240,.24f,.18f,.16f,90,11000,StereoMode::stereo,"Clear, bright echoes",EchoStyle::voiced},
 {"Warm Vocal",360,.34f,.23f,.28f,180,4000,StereoMode::stereo,"Mellow, rounded repeats",EchoStyle::voiced},
 {"Vintage Tape",420,.42f,.22f,.30f,170,4300,StereoMode::stereo,"Soft saturated repeats",EchoStyle::tape},
 {"Wide Duet",480,.35f,.24f,.28f,150,6200,StereoMode::stereo,"Offset left and right echoes",EchoStyle::dual},
 {"Rhythm Trio",480,.32f,.26f,.32f,180,6500,StereoMode::stereo,"Three rhythmic echo taps",EchoStyle::multitap},
 {"Idol Concert",420,.42f,.46f,.98f,170,5300,StereoMode::pingPong,"Selective climax echo, ordinary lyrics stay dry",EchoStyle::voiced,4,100,ThrowMode::concert},
 {"Grand Ballad",560,.43f,.43f,.96f,180,4700,StereoMode::stereo,"Long emotional note endings",EchoStyle::dual,5,120,ThrowMode::ballad},
 {"Modern Pop",300,.31f,.36f,.96f,190,5700,StereoMode::pingPong,"Short selected accents",EchoStyle::voiced,4,85,ThrowMode::pop},
 {"Dangdut Throw",260,.27f,.32f,.98f,220,5100,StereoMode::stereo,"Conservative accents between fast lyrics",EchoStyle::dual,4,80,ThrowMode::dangdut},
 {"Power Rock",350,.36f,.44f,.98f,220,4300,StereoMode::pingPong,"Strong ending accents",EchoStyle::voiced,3,95,ThrowMode::rock},
 {"Ambient Throw",700,.52f,.46f,.96f,220,3900,StereoMode::stereo,"Wide long selected tails",EchoStyle::dual,6,140,ThrowMode::ambient},
 {"Intimate Throw",240,.20f,.25f,.94f,160,6100,StereoMode::stereo,"Rare subtle soft accents",EchoStyle::dual,5,90,ThrowMode::intimate},
 {"Manual Throw",420,.40f,.44f,.98f,170,5300,StereoMode::pingPong,"HIT captures the latest vocal moment once",EchoStyle::voiced,4,100,ThrowMode::manual}
}};
inline Parameters presetSettings(std::size_t index,bool enabled=true) noexcept{
    Parameters p{};p.enabled=enabled;if(index>=singerPresets.size())return p;
    const auto& v=singerPresets[index];p.timeMs=v.time;p.feedback=v.feedback;
    p.echo=v.echo;p.duck=v.duck;p.highPassHz=v.hp;p.lowPassHz=v.lp;p.mode=v.mode;p.style=v.style;p.duckAttackMs=v.attack;p.duckReleaseMs=v.release;p.adaptiveFocus=true;p.spillover=true;p.throwMode=v.throwMode;p.smartStage=index<stagePresetCount||p.throwMode!=ThrowMode::off;return p;
}
// Initial state of a new INSERT, not a migration or a tempo observation.
inline Parameters freshInsertSettings() noexcept{
    auto p=presetSettings(7); // Silky Ping Pong's filtered, adaptive stereo path
    p.echo=.33f;
    p.duck=.92f;
    (void)setTempo(p,120.,5); // 1/2 = two beats; replace with a measured/manual BPM when known
    return p;
}
inline bool sameParameters(const Parameters& a,const Parameters& b) noexcept{
    return a.timeMs==b.timeMs&&a.feedback==b.feedback&&a.echo==b.echo&&
       a.highPassHz==b.highPassHz&&a.lowPassHz==b.lowPassHz&&a.duck==b.duck&&
       a.duckAttackMs==b.duckAttackMs&&a.duckReleaseMs==b.duckReleaseMs&&
       a.mode==b.mode&&a.enabled==b.enabled&&a.style==b.style&&a.adaptiveFocus==b.adaptiveFocus&&a.spillover==b.spillover&&
       a.smartStage==b.smartStage&&a.throwMode==b.throwMode&&a.hit==b.hit&&a.bpmQuarter==b.bpmQuarter&&a.division==b.division;
}
// A style describes voicing, not the user's three performance knobs.
// Exact expert edits make the style Custom; editing Time/Repeats/Level
// keeps the selected style identifiable even after state restore.
inline bool sameVoicing(const Parameters& a,const Parameters& b) noexcept{
    return a.highPassHz==b.highPassHz&&a.lowPassHz==b.lowPassHz&&a.duck==b.duck&&
        a.duckAttackMs==b.duckAttackMs&&a.duckReleaseMs==b.duckReleaseMs&&a.mode==b.mode&&a.style==b.style&&a.smartStage==b.smartStage&&a.throwMode==b.throwMode&&
        (!a.smartStage||(a.adaptiveFocus==b.adaptiveFocus&&a.spillover==b.spillover));
}
inline int styleIndex(const Parameters& p) noexcept{
    for(std::size_t i=0;i<singerPresets.size();++i)
        if(sameVoicing(p,presetSettings(i,p.enabled)))return int(i);
    return -1;
}
// Explicit one-touch CONTROL-only voicing. No microphone analysis claim,
// no gain boost to dry, no modification of user's rhythmic/level intent.
// Longer/more intense echoes get more low-end cleanup and ducking;
// short low-feedback echoes stay open and articulate. Expert can undo
// every mapped field. Deterministic and idempotent.
inline Parameters smartVoicing(const Parameters& p) noexcept{
    if(!valid(p))return p;
    auto q=p;
    const float load=std::clamp(.45f*(p.feedback/.9f)+.35f*p.echo+
        .20f*std::min(p.timeMs/1200.f,1.f),0.f,1.f);
    q.highPassHz=std::round(100.f+140.f*load);
    q.lowPassHz=std::round(8500.f-4500.f*load);
    q.duck=std::max(p.duck,.60f+.39f*load);
    q.duckAttackMs=8.f+7.f*load;
    q.duckReleaseMs=100.f+180.f*load;
    q.adaptiveFocus=true;
    return q;
}
class TapTempo final{
public:
    // CONTROL only, monotonic milliseconds. Reject irregular sequences.
    bool tap(double now,double& bpm) noexcept{
        if(!std::isfinite(now))return false;
        if(!count_){last_=now;count_=1;return false;}
        const auto dt=now-last_;last_=now;
        if(dt<250||dt>1500){count_=1;return false;}
        if(count_<=4){intervals_[count_-1]=dt;++count_;}
        else{for(std::size_t i=1;i<4;++i)intervals_[i-1]=intervals_[i];intervals_[3]=dt;}
        if(count_<3)return false;
        auto ordered=intervals_;const auto n=std::min<std::size_t>(count_-1,ordered.size());
        // Four taps maximum; explicit bounded insertion sort avoids generic
        // std::sort's GCC 15 threshold warning on a four-element array.
        for(std::size_t i=1;i<n;++i){
            const auto value=ordered[i];auto j=i;
            while(j>0&&ordered[j-1]>value){ordered[j]=ordered[j-1];--j;}
            ordered[j]=value;
        }
        const double median=n%2?ordered[n/2]:(ordered[n/2-1]+ordered[n/2])*.5;
        if(ordered[n-1]-ordered[0]>median*.20)return false;
        bpm=60000./median;return true;
    }
    void reset() noexcept{count_=0;last_=0;}
private:std::array<double,4> intervals_{};std::size_t count_=0;double last_=0;
};
// CONTROL-only native editor intent owner. No callback or browser processing.
// One outstanding edit; newer desired settings survive delayed DSP receipts.
class SingerControl final{
public:
    void reset() noexcept{lease_={};flight_=0;dirty_=false;fault_=false;desired_={};}
    bool attach(const Snapshot& s) noexcept{
        if(lease_==s.lease)return s.lease.valid();
        if(!s.lease.valid()||!s.quiescent)return false;
        reset();lease_=s.lease;desired_=s.accepted;return true;
    }
    bool offer(const Snapshot& s,const Parameters& p) noexcept{
        if(!attach(s)||!valid(p)||fault_)return false;
        desired_=p;dirty_=true;return true;
    }
    void service(NativeSession& session) noexcept{
        const auto s=session.acceptedSnapshot();
        if(!attach(s))return;
        if(flight_){
            Receipt r{};if(!session.poll(r))return;
            if(!(r.lease==lease_)||r.revision!=flight_||!r.applied){fault_=true;flight_=0;return;}
            flight_=0;
        }
        if(fault_||!dirty_)return;
        const auto latest=session.acceptedSnapshot();
        if(!latest.quiescent)return;
        if(sameParameters(latest.accepted,desired_)){dirty_=false;return;}
        if(latest.lastSubmitted==std::numeric_limits<std::uint32_t>::max()){fault_=true;return;}
        const auto revision=latest.lastSubmitted+1;
        const auto result=session.submit({lease_,revision,desired_});
        if(result==Submit::queued){flight_=revision;dirty_=false;}
        else if(result!=Submit::busy)fault_=true;
    }
    // CONTROL-only project state at the Save request. Pending singer intent
    // was validated by offer(); a rejected/foreign lease is never serialized.
    // StateCodec excludes the ephemeral HIT cue.
    bool checkpoint(const Snapshot& s,StateCodec::Bytes& bytes)const noexcept {
        if(!s.lease.valid()||fault_||(lease_.valid()&&!(lease_==s.lease))||
           (!s.quiescent&&!pending()))return false;
        State state{};state.continuous=display(s);
        return StateCodec::encode(state,bytes);
    }
    bool pending() const noexcept{return flight_||dirty_;}
    bool fault() const noexcept{return fault_;}
    Parameters display(const Snapshot& s) const noexcept{
        return lease_==s.lease&&(pending()||fault_)?desired_:s.accepted;
    }
private:Lease lease_{};Parameters desired_{};std::uint32_t flight_=0;bool dirty_=false,fault_=false;
};
} // namespace armix::builtin_fx::vocal_delay
