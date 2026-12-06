// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cmath>

namespace armix::native_mixer {
// Read the same accepted device snapshot as WebView. No device enumeration,
// cached hardware claim, callback, or buffer apply is owned by this face.
class NativeAudioRibbonReadback final:public juce::Component {
public:
    using Values=std::array<juce::String,4>;
    static Values read(const juce::var& snapshot) {
        const auto blank=juce::String::fromUTF8("\xe2\x80\x94");
        const Values unavailable{"No device",blank,blank,blank};
        if(snapshot.getProperty("schemaVersion",{})!=juce::var(6)||
           snapshot.getProperty("driverReadbackStale",{})!=juce::var(false))return unavailable;
        const auto device=snapshot.getProperty("device",{});
        const auto backend=device.getProperty("backend",{});
        const auto endpoint=device.getProperty("playbackDevice",{});
        const auto rate=device.getProperty("sampleRate",{});
        const auto frames=device.getProperty("bufferFrames",{});
        const auto outputs=device.getProperty("enabledOutputs",{});
        if(!backend.isString()||backend.toString().trim().isEmpty()||
           (!rate.isInt()&&!rate.isInt64()&&!rate.isDouble())||
           !std::isfinite(double(rate))||double(rate)<=0.||double(rate)>768000.||
           !outputs.isArray()||outputs.getArray()->size()<2)return unavailable;
        const auto output=endpoint.isString()?endpoint.toString().trim().substring(0,144):juce::String{};
        const auto size=(frames.isInt()||frames.isInt64())?static_cast<juce::int64>(frames):juce::int64{};
        auto rateLabel=juce::String(double(rate)/1000.,3).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        return {backend.toString().trim().substring(0,96),output.isNotEmpty()?output:blank,
            rateLabel+" kHz",size>0&&size<=262144?juce::String(size)+" samples":blank};
    }
    NativeAudioRibbonReadback(){
        setTitle("Current verified audio configuration");
        setInterceptsMouseClicks(false,false);
        accept({});
    }
    void accept(const juce::var& snapshot){
        auto next=read(snapshot);
        if(next==values)return;
        values=std::move(next);
        setDescription("Driver "+values[0]+", Output "+values[1]+", Rate "+values[2]+", Buffer "+values[3]);
        repaint();
    }
    void paint(juce::Graphics& g)override{
        static constexpr const char* labels[]{"Driver","Output","Rate","Buffer"};
        constexpr int x[]{13,169,294,387},labelWidth[]{32,38,24,34},valueWidth[]{113,77,60,99};
        g.setFont(juce::FontOptions(11.f));
        for(int i=0;i<4;++i){
            g.setColour(juce::Colour(0xffafc5ce));
            g.drawFittedText(labels[i],{x[i],6,labelWidth[i],27},juce::Justification::centredLeft,1,1.f);
            const juce::Rectangle<int> face{x[i]+labelWidth[i]+5,8,valueWidth[i],23};
            const auto r=face.toFloat();
            g.setColour(juce::Colour(0xff0c1920));g.fillRoundedRectangle(r,9.f);
            g.setColour(juce::Colour(0xff2c4855));g.drawRoundedRectangle(r.reduced(.5f),9.f,.75f);
            g.setColour(juce::Colour(0xffd8e9f0));
            g.drawFittedText(values[std::size_t(i)],face.reduced(5,0),juce::Justification::centred,1,1.f);
        }
    }
private:
    Values values;
};
}
