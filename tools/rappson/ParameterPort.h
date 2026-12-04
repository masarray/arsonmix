// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace rappson {
enum class Param : unsigned {
    retune, humanize, output, mix, input, key, scale, tune, formant, bypass, learn,
    trigger, fxOn, solo, fx0, fx1, fx2, fx3, fx4, fx5, fx6,
    mix0, mix1, mix2, mix3, rate, gate, motionMix, sync, play, scaleLock,
    step0, step1, step2, step3, step4, step5, step6, step7,
    note0, note1, note2, note3, note4, note5, note6, note7, note8, note9, note10, note11, count
};
constexpr auto index(Param p) { return static_cast<std::size_t>(p); }
constexpr Param offset(Param p, unsigned n) { return static_cast<Param>(index(p)+n); }
struct Range { float lo, hi, initial, step; };
inline constexpr Range range(Param p) {
    switch (p) {
        case Param::retune: return {0,100,3,1};
        case Param::humanize: return {0,100,24,1};
        case Param::output: return {-24,12,0,.1f};
        case Param::mix: case Param::motionMix: return {0,100,100,1};
        case Param::input: return {0,4,1,1};
        case Param::key: return {0,11,3,1};
        case Param::scale: return {0,4,0,1};
        case Param::trigger: return {0,2,0,1};
        case Param::rate: return {0,4,2,1};
        case Param::gate: return {0,100,75,1};
        case Param::mix0: return {0,100,75,1};
        case Param::mix1: return {0,100,100,1};
        case Param::mix2: return {0,100,25,1};
        case Param::mix3: return {0,100,20,1};
        case Param::tune: case Param::formant: case Param::fxOn: case Param::sync:
        case Param::scaleLock: case Param::fx0: case Param::fx2: case Param::fx3:
        case Param::fx4: case Param::fx5: case Param::fx6: return {0,1,1,1};
        default: break;
    }
    if (index(p)>=index(Param::step0) && index(p)<=index(Param::step7)) {
        constexpr float values[]{0,0,3,7,0,3,10,7};
        return {-12,12,values[index(p)-index(Param::step0)],1};
    }
    return {0,1,0,1};
}
inline float sanitize(Param p, float v) noexcept {
    const auto r=range(p);
    if (!std::isfinite(v)) return r.initial;
    return std::clamp(r.lo+std::round((std::clamp(v,r.lo,r.hi)-r.lo)/r.step)*r.step,r.lo,r.hi);
}
inline float normalized(Param p,float v) noexcept {
    const auto r=range(p); return (sanitize(p,v)-r.lo)/(r.hi-r.lo);
}
inline constexpr unsigned scaleMask(unsigned key,unsigned scale) noexcept {
    constexpr unsigned masks[]{0xAB5,0x5AD,0xFFF,0x295,0x4A9};
    const unsigned mask=masks[scale<5?scale:0], k=key%12;
    return ((mask<<k)|(mask>>(12-k)))&0xFFF;
}
// UI coordinates in the 168px optical assembly. The entire readout rectangle
// lies inside the 51px glass radius, not merely inside its bounding box.
struct Readout { static constexpr float x=45,y=54,w=78,h=32,cx=84,cy=84,r=51; };
inline bool readoutSafe() noexcept {
    const float dx=std::max(std::abs(Readout::x-Readout::cx),std::abs(Readout::x+Readout::w-Readout::cx));
    const float dy=std::max(std::abs(Readout::y-Readout::cy),std::abs(Readout::y+Readout::h-Readout::cy));
    return dx*dx+dy*dy<Readout::r*Readout::r;
}
// Message-thread UI contract. Engine adapters must expose non-blocking reads,
// route writes through the canonical parameter/host automation API, and
// implement gesture lifetime. Never call the UI from the audio callback.
class ParameterPort {
public:
    virtual ~ParameterPort()=default;
    virtual float read(Param) const noexcept=0;
    virtual void write(Param,float)=0;
    virtual void begin(Param) {}
    virtual void end(Param) {}
};
// Preview-only state. Not a DSP store or an audio-thread shared object.
class PreviewPort final : public ParameterPort {
public:
    PreviewPort() { for(unsigned i=0;i<index(Param::count);++i) values[i]=range(static_cast<Param>(i)).initial; rebuild(); }
    float read(Param p) const noexcept override { return values[index(p)]; }
    void write(Param p,float v) override {
        v=sanitize(p,v);
        if (index(p)>=index(Param::note0) && v==0 && read(p)>0) {
            unsigned enabled=0; for(unsigned i=0;i<12;++i) enabled+=read(offset(Param::note0,i))>0;
            if(enabled<=1) return;
        }
        values[index(p)]=v;
        if(p==Param::key||p==Param::scale) rebuild();
    }
private:
    void rebuild() { auto mask=scaleMask(static_cast<unsigned>(read(Param::key)),static_cast<unsigned>(read(Param::scale)));
        for(unsigned i=0;i<12;++i) values[index(offset(Param::note0,i))]=static_cast<float>((mask>>i)&1u); }
    std::array<float,index(Param::count)> values{};
};
}
