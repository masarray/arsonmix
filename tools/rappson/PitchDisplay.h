// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MeterMailbox.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
namespace rappson {
// Message-thread only. Absolute MIDI register, separate from the canonical
// 12-pitch-class scale mask. Never changes the detector or DSP target.
struct RegisterLayout {
    static constexpr int trayX=162,trayWidth=682,keyX=165,keyWidth=676,keyY=451;
    static constexpr int whiteHeight=43,blackHeight=27,blackWidth=34;
    static constexpr int boundary(int i)noexcept{return keyX+(i*keyWidth+7)/14;}
};
class PitchRegister final {
public:
    static constexpr int keys=24,initialBase=48;
    int base() const noexcept{return base_;}
    bool follow(int note) noexcept {
        if(note<0||note>127)return false;
        int next=base_;
        if(note<base_)next=(note/12)*12;
        else if(note>=base_+keys)next=(note/12)*12-12;
        next=std::clamp(next,0,108);
        const bool changed=next!=base_;base_=next;return changed;
    }
    int slot(int note) const noexcept{return note>=base_&&note<base_+keys&&note<=127?note-base_:-1;}
    static float continuousMidi(float hz) noexcept {
        if(!std::isfinite(hz)||hz<=0)return -1.f;
        const float p=69.f+12.f*std::log2(hz/440.f);
        return std::isfinite(p)&&p>=-.5f&&p<127.5f?p:-1.f;
    }
    static int midi(float hz) noexcept {
        const float p=continuousMidi(hz);return p>=-.5f?static_cast<int>(std::lround(p)):-1;
    }
private:
    int base_=initialBase;
};
// Bounded history at the existing meter publication cadence. A short,
// energetic confidence gap may be bridged for display only, dimmed and never
// treated as measured pitch. Silence and gaps longer than four frames are not bridged.
class PitchDisplay final {
public:
    static constexpr std::size_t capacity=MeterCadence::hz*12/5; // 2.4 seconds
    struct Point {
        float input=0,target=0,command=0,activity=0;
        bool valid=false,targetValid=false,bridgeable=false,correcting=false,commandEnabled=false;
    };
    void push(const MeterFrame& f) noexcept {
        if(!f.active){next_=count_=quiet_=0;lo_=48.f;hi_=60.f;return;}
        Point p{};p.bridgeable=std::isfinite(f.input)&&f.input>.002f;
        p.activity=std::isfinite(f.input)?std::clamp((20.f*std::log10(std::max(.001f,f.input))+60.f)/60.f,0.f,1.f):0.f;
        const float pitch=f.voiced?PitchRegister::continuousMidi(f.hz):-1.f;
        if(pitch>=-.5f){
            p.valid=true;p.input=pitch;
            p.targetValid=f.note>=0&&f.note<=127;
            if(p.targetValid)p.target=static_cast<float>(f.note);
            const float c=std::isfinite(f.correction)?std::clamp(f.correction,-1200.f,1200.f):0.f;
            p.commandEnabled=p.targetValid&&f.correctionEnabled&&std::isfinite(f.correction);
            p.command=p.input+(p.commandEnabled?c*.01f:0.f);
            p.correcting=p.commandEnabled&&std::abs(c)>=3.f;
        }
        ring_[next_]=p;next_=(next_+1)%capacity;count_=std::min(count_+1,capacity);
        updateRange();
    }
    std::size_t size()const noexcept{return count_;}
    const Point& at(std::size_t i) const noexcept{return ring_[(next_+capacity-count_+i)%capacity];}
    // Up to four energetic missing 60Hz frames; same duration limit as before. The
    // interpolant is cosmetic, dim and never shown as a command or target.
    std::size_t bridgeEnd(std::size_t start)const noexcept{
        if(start>=count_||!at(start).valid)return count_;
        for(std::size_t missing=1;missing<=static_cast<std::size_t>(MeterCadence::hz/15);++missing){
            const auto i=start+missing;
            if(i+1>=count_||at(i).valid||!at(i).bridgeable)return count_;
            if(at(i+1).valid){
                const auto& a=at(start);const auto& b=at(i+1);
                return std::abs(a.input-b.input)<=1.5f&&(!a.targetValid||!b.targetValid||std::abs(a.target-b.target)<=1.f)?i+1:count_;
            }
        }
        return count_;
    }
    bool bridges(std::size_t i) const noexcept {
        return i>0&&bridgeEnd(i-1)<count_;
    }
    enum class Trace {input,target,command};
    struct Cubic {float from,c1,c2,to;};
    static float tangent(float a,float b) noexcept {
        // Equal-step monotone Hermite: no overshoot, zero at extrema.
        return (a>0.f&&b>0.f)||(a<0.f&&b<0.f)?2.f*a*b/(a+b):0.f;
    }
    bool valid(std::size_t i,Trace t)const noexcept {
        return i<count_&&at(i).valid&&(t==Trace::input||(t==Trace::target?at(i).targetValid:at(i).commandEnabled));
    }
    float value(std::size_t i,Trace t)const noexcept {
        const auto& p=at(i);return t==Trace::input?p.input:t==Trace::target?p.target:p.command;
    }
    // The caller only asks for adjacent valid observations. Endpoint slopes
    // vanish at discontinuities; adjacent cubics have identical derivatives.
    Cubic curve(std::size_t i,Trace t)const noexcept {
        const float a=value(i,t),b=value(i+1,t),d=b-a;
        const float m0=i>0&&valid(i-1,t)?tangent(a-value(i-1,t),d):0.f;
        const float m1=valid(i+2,t)?tangent(d,value(i+2,t)-b):0.f;
        return {a,a+m0/3.f,b-m1/3.f,b};
    }
    float low()const noexcept{return lo_;}
    float high()const noexcept{return hi_;}
private:
    void updateRange() noexcept {
        float lo=128.f,hi=-1.f;
        for(std::size_t i=0;i<count_;++i){const auto& p=at(i);if(!p.valid)continue;
            lo=std::min(lo,p.input);hi=std::max(hi,p.input);
            if(p.targetValid){lo=std::min(lo,p.target);hi=std::max(hi,p.target);}
            if(p.commandEnabled){lo=std::min(lo,p.command);hi=std::max(hi,p.command);}}
        if(hi<lo)return;
        const float span=std::max(8.f,std::ceil(hi-lo+2.f));
        const float centre=std::round((lo+hi)*.5f);
        // Reframe only when needed; shrink only after a sustained narrow range.
        if(lo<lo_+.5f||hi>hi_-.5f||(hi_-lo_>span+4.f&&++quiet_>=static_cast<unsigned>(MeterCadence::hz*4/5))){
            lo_=centre-span*.5f;hi_=centre+span*.5f;quiet_=0;
        }else if(hi_-lo_<=span+4.f)quiet_=0;
    }
    std::array<Point,capacity> ring_{};
    std::size_t next_=0,count_=0;unsigned quiet_=0;float lo_=48.f,hi_=60.f;
};
}
