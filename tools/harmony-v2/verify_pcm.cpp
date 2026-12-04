// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyVoiceCore.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <utility>

using namespace arsonmix::harmony_v2;
constexpr double pi = 3.141592653589793;

static double amplitude(const std::vector<float>& data, double rate, double hz)
{
    double re = 0., im = 0.;
    for (std::size_t i = data.size()/2; i < data.size(); ++i) {
        const double angle = 2.*pi*hz*i/rate;
        re += data[i]*std::cos(angle);
        im += data[i]*std::sin(angle);
    }
    return 4.*std::hypot(re,im)/data.size();
}

int main()
{
    HarmonyVoiceCore core;
    PreparedControls settings;
    assert(!core.prepare(0.));
    assert(core.prepare(48000.));
    assert(core.latencySamples() == 1920);
    assert(!core.prepareControls(Controls{.key=12},settings));
    assert(core.prepareControls(Controls{.mix=0.f},settings));
    std::vector<float> left(96000), right(left.size());
    left[0] = .5f;
    right[0] = -.25f;
    core.process(left.data(),right.data(),left.size(),settings,{});
    assert(left[1919] == 0.f && left[1920] == .5f && right[1920] == -.25f && left[1921] == 0.f);

    constexpr float source = 146.8324f;
    for (const auto scale : {Scale::naturalMinor, Scale::major}) {
        assert(core.prepare(48000.));
        assert(core.prepareControls(Controls{.scale=scale,.voices=1,.mix=1.f},settings));
        const auto voice = prepareVoicing(source,settings,48000.);
        assert(voice.ratios[0] > 1.f && voice.ratios[1] == 0.f);
        for (std::size_t i = 0; i < left.size(); ++i)
            left[i] = right[i] = .3f*static_cast<float>(std::sin(2.*pi*source*i/48000.));
        for (std::size_t offset = 0; offset < left.size(); offset += 63)
            core.process(left.data()+offset,right.data()+offset,
                         std::min<std::size_t>(63,left.size()-offset),settings,voice);
        const double hz = source*voice.ratios[0];
        const double atTarget = amplitude(left,48000.,hz);
        const double atDry = amplitude(left,48000.,source);
        std::printf("Rendered %.2f Hz: target %.5f, dry %.5f\n",hz,atTarget,atDry);
        assert(atTarget > .006 && atTarget > atDry*2);
        assert(amplitude(left,48000.,hz) > amplitude(right,48000.,hz));
        std::fill(left.begin(),left.end(),0.f);
        std::fill(right.begin(),right.end(),0.f);
        core.process(left.data(),right.data(),left.size(),settings,{});
        assert(std::abs(left.back())<1e-5f && std::abs(right.back())<1e-5f);
    }
    assert(core.prepare(48000.));
    assert(core.prepareControls(Controls{.voices=3,.mix=1.f},settings));
    const auto full = prepareVoicing(source,settings,48000.);
    assert(full.ratios[0] > 1.f && full.ratios[1] > full.ratios[0] && full.ratios[2] < 1.f);
    for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = right[i] = .3f*static_cast<float>(std::sin(2.*pi*source*i/48000.));
    auto splitLeft = left, splitRight = right;
    core.process(left.data(),right.data(),left.size(),settings,full);
    for (const auto ratio : full.ratios)
        assert(amplitude(left,48000.,source*ratio) > .006);
    assert(core.prepare(48000.));
    for (std::size_t offset = 0; offset < left.size(); offset += 127)
        core.process(splitLeft.data()+offset,splitRight.data()+offset,
                     std::min<std::size_t>(127,left.size()-offset),settings,full);
    assert(left == splitLeft && right == splitRight);
    std::puts("Three PCM roles and exact block partition parity passed.");
    // Isolate wet controls from pitch detection with a neutral Shift path.
    // The fixture measures actual frequency response, not just setControls().
    const auto wetTone=[&](Controls c,double hz){
        assert(core.prepare(48000.));PreparedControls p;
        assert(core.prepareControls(c,p));
        std::vector<float> l(48000),r(l.size());
        for(std::size_t i=0;i<l.size();++i)l[i]=r[i]=float(.2*std::sin(2*pi*hz*i/48000.));
        core.process(l.data(),r.data(),l.size(),p,{});
        return amplitude(l,48000.,hz);
    };
    Controls shift;shift.mode=Mode::shift;shift.mix=1;shift.lowCutHz=0;shift.highCutHz=15000;shift.widener=0;
    const auto low=wetTone(shift,150.);
    auto edited=shift;edited.lowCutHz=2000;
    assert(wetTone(edited,150.)<low*.15);
    const auto high=wetTone(shift,7000.);
    edited=shift;edited.highCutHz=2100;
    assert(wetTone(edited,7000.)<high*.5);
    edited=shift;edited.drive=.7f;
    assert(wetTone(edited,150.)>low*1.5);
    edited=shift;edited.outputDb=-6.f;
    assert(std::abs(wetTone(edited,150.)/low-std::pow(10.,-6./20.))<.001);
    edited=shift;edited.lowCutHz=2000;edited.mix=0;
    assert(std::abs(wetTone(edited,150.)-.2)<.001);
    edited.mix=.5f;
    const auto mixed=wetTone(edited,150.);
    assert(mixed>.07&&mixed<.14);
    const auto stereoDifference=[&](float width,float formant,bool vowel=false){
        Controls h;h.mode=Mode::harmony;h.voices=1;h.mix=1;h.widener=width;h.formant=formant;
        assert(core.prepare(48000.));PreparedControls p;assert(core.prepareControls(h,p));
        const auto v=prepareVoicing(source,p,48000.);
        std::vector<float> l(48000),r(l.size());
        for(std::size_t i=0;i<l.size();++i){
            double sample=.25*std::sin(2*pi*source*i/48000.)+.08*std::sin(6*pi*source*i/48000.);
            if(vowel)for(int h=2;h*source<4200.;++h){
                const double f=h*source, f1=(f-700.)/180.,f2=(f-1900.)/300.;
                const double a=.02+.035/(1+f1*f1)+.025/(1+f2*f2);
                sample+=a*std::sin(2*pi*f*i/48000.);
            }
            l[i]=r[i]=float(sample);
        }
        core.process(l.data(),r.data(),l.size(),p,v);
        return std::make_pair(std::move(l),std::move(r));
    };
    const auto mono=stereoDifference(0,0),wide=stereoDifference(1,0);
    assert(mono.first==mono.second);
    const auto target=source*std::exp2(3.f/12.f);
    assert(amplitude(wide.first,48000.,target)>amplitude(wide.second,48000.,target)*2);
    // Use a vowel-like multi-harmonic excitation for the independent
    // spectral control. A two-tone signal cannot define a vocal envelope.
    const auto vowel=stereoDifference(0,0,true),colour=stereoDifference(0,1,true);
    double delta=0;for(std::size_t i=24000;i<48000;++i)delta+=std::abs(vowel.first[i]-colour.first[i]);
    assert(delta/24000.>1e-5);
    std::puts("Wet HP/LP, drive, output gain, mix, width and spectral target PCM response PASS.");
    // Verify 2-pole cutoff and approximate 12dB/oct slope far below HP.
    auto hp=shift;hp.lowCutHz=1000;
    const auto atCut=wetTone(hp,1000.)/wetTone(shift,1000.);
    const auto slope=wetTone(hp,200.)/wetTone(hp,100.);
    std::printf("M2 HP cutoff %.4f slope %.2f dB/oct\\n",atCut,20*std::log10(slope));
    assert(atCut>.69&&atCut<.73&&slope>3.8&&slope<4.2);
    auto lp=shift;lp.highCutHz=3000;
    const auto lpCut=wetTone(lp,3000.)/wetTone(shift,3000.);
    assert(lpCut>.69&&lpCut<.74);
    const auto renderWidth=[&](float width){
        auto c=shift;c.widener=width;assert(core.prepare(48000.));PreparedControls p;assert(core.prepareControls(c,p));
        std::vector<float> l(48000),r(l.size());for(std::size_t i=0;i<l.size();++i)l[i]=r[i]=float(.2*std::sin(2*pi*1000*i/48000.));
        core.process(l.data(),r.data(),l.size(),p,{});
        return std::make_pair(std::move(l),std::move(r));
    };
    const auto narrow=renderWidth(0),spread=renderWidth(1);double sideEnergy=0;
    for(std::size_t i=24000;i<48000;++i){
        assert(std::abs(.5f*(spread.first[i]+spread.second[i])-narrow.first[i])<1e-6f);
        sideEnergy+=std::abs(spread.first[i]-spread.second[i]);
    }
    assert(narrow.first==narrow.second&&sideEnergy>10.);
    std::puts("M2 Shift Widener mono-fold invariance PASS.");
    assert(core.prepare(192000.));
    assert(core.latencySamples()==7680);
}
