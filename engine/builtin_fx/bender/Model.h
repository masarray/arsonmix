// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Core.h"
#include <array>
#include <atomic>
#include <cstring>
#include <cstdint>
namespace arsonmix::bender {
// All persisted sound and editing intent is owned by the CONTROL port.
// The AUDIO owner sees one coherent, validated transaction at a boundary.
struct Motion {
    float rate=1.f, beats=1.f, warp=1.f, phase=0.f, smooth=.25f;
    bool enabled=false, sequence=false, sync=false, bipolar=true;
    unsigned shape=0, count=8;
    std::array<float,16> steps{};
};
inline float motionWave(const Motion& m,float phase) noexcept {
    phase+=m.phase;phase-=std::floor(phase);phase=std::pow(phase,m.warp);
    float x=0;
    if(m.sequence)x=m.steps[std::min(m.count-1,unsigned(phase*m.count))];
    else switch(m.shape){case 1:x=1-4*std::abs(phase-.5f);break;case 2:x=2*phase-1;break;case 3:x=phase<.5f?1.f:-1.f;break;default:x=std::sin(6.283185307179586f*phase);break;}
    return m.bipolar?x:.5f*(x+1);
}
struct Settings {
    Parameters voice{};
    bool link=false;
    std::array<Motion,2> motion{};
    bool amEnabled=false,ptEnabled=false;
    float attackMs=10.f,releaseMs=80.f,amLevel=1.f,ptSmooth=.25f,ptReference=0.f,ptLevel=1.f,tempo=120.f;
    // Four source rows; pitch/formant semitones, mix normalized fraction.
    std::array<std::array<float,3>,4> routes{};
};
inline bool range(float v,float lo,float hi) noexcept {return std::isfinite(v)&&v>=lo&&v<=hi;}
inline bool valid(const Settings& s) noexcept {
    if(!s.voice.valid()||!range(s.tempo,20,300)||!range(s.attackMs,.1f,1000)||!range(s.releaseMs,.1f,1000)||!range(s.amLevel,0,2)||!range(s.ptSmooth,0,1)||!range(s.ptReference,-1,1)||!range(s.ptLevel,0,2))return false;
    for(const auto& m:s.motion){
        if(!range(m.rate,.06f,30)||!range(m.beats,.0625f,32)||!range(m.warp,.01f,100)||!range(m.phase,0,1)||!range(m.smooth,0,1)||m.shape>3||m.count<2||m.count>16)return false;
        for(float v:m.steps)if(!range(v,-1,1))return false;
    }
    for(const auto& r:s.routes)if(!range(r[0],-12,12)||!range(r[1],-12,12)||!range(r[2],-1,1))return false;
    return true;
}
inline std::uint32_t bits(float f) noexcept {std::uint32_t n;std::memcpy(&n,&f,4);return n;}
inline float number(std::uint32_t n) noexcept {float f;std::memcpy(&f,&n,4);return f;}
// Canonical portable wire format; no padding, native bool, endian dependence
// or accidental serialization of the audio timeline/GUI expansion state.
using Words=std::array<std::uint32_t,73>;
inline Words encodeWords(const Settings& s) noexcept {
    Words w{};std::size_t i=0;
    auto f=[&](float v){w[i++]=bits(v);};auto u=[&](unsigned v){w[i++]=v;};
    f(s.voice.pitch);f(s.voice.formant);f(s.voice.mix);u(unsigned(s.voice.flattenNote));u(unsigned(s.voice.flatten)|(unsigned(s.link)<<1));
    for(const auto& m:s.motion){f(m.rate);f(m.beats);f(m.warp);f(m.phase);f(m.smooth);u(unsigned(m.enabled)|(unsigned(m.sequence)<<1)|(unsigned(m.sync)<<2)|(unsigned(m.bipolar)<<3));u(m.shape);u(m.count);for(float v:m.steps)f(v);}
    u(unsigned(s.amEnabled)|(unsigned(s.ptEnabled)<<1));f(s.attackMs);f(s.releaseMs);f(s.amLevel);f(s.ptSmooth);f(s.ptReference);f(s.ptLevel);f(s.tempo);
    for(const auto& r:s.routes)for(float v:r)f(v);
    return w;
}
inline bool decodeWords(const Words& w,Settings& out) noexcept {
    Settings s;std::size_t i=0;auto f=[&]{return number(w[i++]);};auto u=[&]{return w[i++];};
    s.voice.pitch=f();s.voice.formant=f();s.voice.mix=f();const auto note=u();if(note<36||note>59)return false;s.voice.flattenNote=int(note);auto flags=u();if(flags>3)return false;s.voice.flatten=flags&1;s.link=flags&2;
    for(auto& m:s.motion){m.rate=f();m.beats=f();m.warp=f();m.phase=f();m.smooth=f();flags=u();if(flags>15)return false;m.enabled=flags&1;m.sequence=flags&2;m.sync=flags&4;m.bipolar=flags&8;m.shape=u();m.count=u();for(auto& v:m.steps)v=f();}
    flags=u();if(flags>3)return false;s.amEnabled=flags&1;s.ptEnabled=flags&2;s.attackMs=f();s.releaseMs=f();s.amLevel=f();s.ptSmooth=f();s.ptReference=f();s.ptLevel=f();s.tempo=f();
    for(auto& r:s.routes)for(auto& v:r)v=f();
    if(i!=w.size()||!valid(s))return false;
    out=s;return true;
}
inline constexpr std::array<const char*,8> presetNames{"Neutral","Warm Vocal","Deep Voice","Bright Voice","Demon","Chipmunk","Robot D3","Formant Motion"};
inline Settings preset(unsigned index) noexcept {
    Settings s;
    switch(index){case 1:s.voice.formant=-1.5f;break;case 2:s.voice.pitch=-5;s.voice.formant=-4;break;case 3:s.voice.pitch=3;s.voice.formant=4;break;case 4:s.voice.pitch=-12;s.voice.formant=-5;break;case 5:s.voice.pitch=12;s.voice.formant=8;break;case 6:s.voice.flatten=true;break;case 7:s.motion[0].enabled=true;s.routes[0][1]=2.4f;break;default:break;}
    return s;
}
class ControlPort final {
    static_assert(sizeof(float)==4&&std::atomic<std::uint32_t>::is_always_lock_free&&std::atomic<std::uint64_t>::is_always_lock_free);
    Settings requested_{};
    std::array<std::atomic<std::uint32_t>,Words{}.size()> words_{};
    std::atomic<std::uint64_t> revision_{0};
    void publish() noexcept {revision_.fetch_add(1);const auto w=encodeWords(requested_);for(std::size_t i=0;i<w.size();++i)words_[i].store(w[i]);revision_.fetch_add(1);}
public:
    using State=std::array<std::uint8_t,4+4*Words{}.size()>;
    ControlPort() noexcept {publish();}
    Settings requested() const noexcept {return requested_;} // CONTROL only
    std::uint64_t revision()const noexcept{return revision_.load();}
    bool submit(const Settings& s)noexcept{if(!valid(s))return false;if(encodeWords(s)!=encodeWords(requested_)){requested_=s;publish();}return true;}
    bool take(Settings& s,std::uint64_t& seen)const noexcept {
        const auto before=revision_.load();if(before==seen||(before&1))return false;
        Words w{};for(std::size_t i=0;i<w.size();++i)w[i]=words_[i].load();if(revision_.load()!=before||!decodeWords(w,s))return false;seen=before;return true;
    }
    State encode()const noexcept{State out{'F','L','X',1};const auto w=encodeWords(requested_);for(std::size_t i=0;i<w.size();++i)for(unsigned b=0;b<4;++b)out[4+4*i+b]=std::uint8_t(w[i]>>(8*b));return out;}
    bool decode(const void* data,std::size_t n)noexcept{if(!data||n!=State{}.size())return false;const auto* p=static_cast<const std::uint8_t*>(data);if(p[0]!='F'||p[1]!='L'||p[2]!='X'||p[3]!=1)return false;Words w{};for(std::size_t i=0;i<w.size();++i)for(unsigned b=0;b<4;++b)w[i]|=std::uint32_t(p[4+4*i+b])<<(8*b);Settings s;return decodeWords(w,s)&&submit(s);}
};
} // namespace arsonmix::bender
