// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rappson {
enum class Param : unsigned {
    retune, humanize, output, mix, input, key, scale, tune, formant, bypass, learn,
    trigger, fxOn, solo, fx0, fx1, fx2, fx3, fx4, fx5, fx6,
    mix0, mix1, mix2, mix3, rate, gate, motionMix, sync, play, scaleLock,
    step0, step1, step2, step3, step4, step5, step6, step7,
    note0, note1, note2, note3, note4, note5, note6, note7, note8, note9, note10, note11,
    fxOrder, fxSelected, fxX0, fxX1, fxX2, fxX3, fxX4, fxX5, fxX6,
    fxY0, fxY1, fxY2, fxY3, fxY4, fxY5, fxY6, motionLoop, count
};
constexpr auto index(Param p) { return static_cast<std::size_t>(p); }
constexpr Param offset(Param p, unsigned n) { return static_cast<Param>(index(p)+n); }
struct Range { float lo, hi, initial, step; };
struct FxSpec { std::string_view name,xName,yName,xUnit,yUnit; Range x,y; };
// Provisional physical units for native UX; DSP must explicitly adopt or migrate them.
inline constexpr std::array<FxSpec,7> fxSpecs{{
    {"Pitch & Throat","Pitch","Throat","st","%",{-12,12,0,1},{50,150,100,1}},
    {"Breath","Amount","Tone","%","%",{0,100,35,1},{0,100,50,1}},
    {"Duet","Detune","Width","ct","%",{0,50,12,1},{0,100,70,1}},
    {"Tube","Drive","Tone","%","%",{0,100,35,1},{0,100,50,1}},
    {"Compress","Amount","Attack","%","ms",{0,100,50,1},{1,100,20,1}},
    {"Echo","Time","Feedback","ms","%",{20,1000,250,1},{0,95,35,1}},
    {"Mutate","Rate","Depth","Hz","%",{1,20,4,1},{0,100,40,1}}
}};
using FxOrder=std::array<unsigned,4>;
// One canonical integer (lexicographic permutation rank), so topology is never
// partially updated by a sequence of slot writes. Automation identity stays fixed.
inline constexpr auto fxPermutations=[]{
    std::array<FxOrder,24> result{};
    FxOrder order{0,1,2,3};
    for(auto& row:result){row=order;std::next_permutation(order.begin(),order.end());}
    return result;
}();
constexpr FxOrder decodeOrder(unsigned rank) noexcept {return fxPermutations[rank<384?rank%24:0];}
constexpr unsigned encodeOrder(FxOrder order) noexcept {
    for(unsigned r=0;r<fxPermutations.size();++r)if(fxPermutations[r]==order)return r;
    return 24; // invalid permutation
}
constexpr FxOrder moveFx(FxOrder order,unsigned from,unsigned to) noexcept {
    if(from>=4||to>=4)return order;
    auto value=order[from];
    if(from<to)for(unsigned i=from;i<to;++i)order[i]=order[i+1];
    else for(unsigned i=from;i>to;--i)order[i]=order[i-1];
    order[to]=value;return order;
}
// Topology is one atomic, host-visible integer. Low permutation rank is
// backward compatible with the original 0..23 format; upper bits encode
// absent algorithms. Removing a module does not destroy its parameter bank.
inline constexpr unsigned fxTopologyCount=24*16;
constexpr unsigned absentFx(unsigned topology) noexcept {return topology<fxTopologyCount?topology/24:0;}
constexpr bool fxPresent(unsigned topology,unsigned algorithm) noexcept {
    return algorithm<4&&!(absentFx(topology)&(1u<<algorithm));
}
constexpr unsigned withFxOrder(unsigned topology,FxOrder order) noexcept {
    const auto rank=encodeOrder(order);return rank<24?24*absentFx(topology)+rank:topology;
}
constexpr unsigned removeFx(unsigned topology,unsigned algorithm) noexcept {
    return algorithm<4?24*(absentFx(topology)|(1u<<algorithm))+topology%24:topology;
}
// One instance of each supported algorithm. Installing an existing algorithm
// swaps positions; installing a removed algorithm reactivates its own bank.
// A displaced algorithm becomes absent only when the requested one was absent.
constexpr unsigned replaceFx(unsigned topology,unsigned slot,unsigned algorithm) noexcept {
    if(slot>=4||algorithm>=4)return topology;
    auto order=decodeOrder(topology);
    const auto other=std::find(order.begin(),order.end(),algorithm);
    if(other==order.end())return topology;
    const auto displaced=order[slot];
    *other=displaced;order[slot]=algorithm;
    auto mask=absentFx(topology);
    if(mask&(1u<<algorithm)){mask&=~(1u<<algorithm);if(displaced!=algorithm)mask|=1u<<displaced;}
    return 24*mask+encodeOrder(order);
}
inline constexpr Range range(Param p) {
    if(index(p)>=index(Param::fxX0)&&index(p)<=index(Param::fxX6))return fxSpecs[index(p)-index(Param::fxX0)].x;
    if(index(p)>=index(Param::fxY0)&&index(p)<=index(Param::fxY6))return fxSpecs[index(p)-index(Param::fxY0)].y;
    switch (p) {
        case Param::fxOrder: return {0,383,0,1};
        case Param::fxSelected: return {0,6,0,1};
        case Param::motionLoop: return {0,1,1,1};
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
using Snapshot=std::array<float,index(Param::count)>;
inline bool validSnapshot(const Snapshot& s) noexcept {
    unsigned notes=0;
    for(std::size_t i=0;i<s.size();++i){
        if(!std::isfinite(s[i])||std::abs(sanitize(static_cast<Param>(i),s[i])-s[i])>.0001f)return false;
        if(i>=index(Param::note0)&&i<=index(Param::note11)&&s[i]>0)++notes;
    }
    return notes>0;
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
    Snapshot capture() const noexcept {Snapshot s{};for(std::size_t i=0;i<s.size();++i)s[i]=read(static_cast<Param>(i));return s;}
    // Compound restore is optional until a real processor supplies a transaction.
    virtual std::uint64_t externalStateRevision() const noexcept {return 0;}
    virtual bool canRestore() const noexcept {return false;}
    virtual bool restore(const Snapshot&) {return false;}
};
// Preview-only state. Not a DSP store or an audio-thread shared object.
class PreviewPort final : public ParameterPort {
public:
    PreviewPort() { for(unsigned i=0;i<index(Param::count);++i) values[i]=range(static_cast<Param>(i)).initial; rebuild(); }
    float read(Param p) const noexcept override { return values[index(p)]; }
    bool canRestore() const noexcept override {return true;}
    bool restore(const Snapshot& s) override {if(!validSnapshot(s))return false;values=s;return true;}
    void write(Param p,float v) override {
        v=sanitize(p,v);
        if (index(p)>=index(Param::note0) && index(p)<=index(Param::note11) && v==0 && read(p)>0) {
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
