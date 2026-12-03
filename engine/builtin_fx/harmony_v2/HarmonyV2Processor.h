// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyLiveRenderer.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>

namespace arsonmix::harmony_v2 {
class HarmonyV2Processor final : public juce::AudioProcessor {
public:
    static constexpr auto catalogIdentity = arsonmix::harmony_v2::catalogIdentity;
    HarmonyV2Processor() : AudioProcessor(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    {
        for (std::size_t i = 0; i < specs_.size(); ++i) {
            const auto& s = specs_[i];
            auto param = std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID{s.id,1},s.label,
                juce::NormalisableRange<float>{s.low,s.high,s.step},s.initial);
            parameters_[i] = param.get();
            addParameter(param.release());
        }
    }

    const juce::String getName() const override { return "Harmony V2"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return .12; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Current"; }
    void changeProgramName(int,const juce::String&) override {}
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() &&
               layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }
    bool isReady() const noexcept { return ready_; }
    // UI may read the latest complete frame only, never the renderer state.
    HarmonyMeter::Frame meterFrame() const noexcept { return meterFrame_.load(std::memory_order_relaxed); }

    void prepareToPlay(double rate,int frames) override
    {
        meterFrame_.store(0,std::memory_order_relaxed);
        ready_ = renderer_.prepare(rate);
        if (ready_) {
            setRateAndBufferSizeDetails(rate,frames);
            last_.fill(-1000.f);
            updateControls();
        }
        setLatencySamples(ready_ ? renderer_.latencySamples() : 0);
    }
    void releaseResources() override {
        ready_ = false;
        meterFrame_.store(0,std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& buffer,juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals disableDenormals;
        if (!ready_ || buffer.getNumChannels() < 2)
            return;
        updateControls();
        renderer_.process(buffer.getWritePointer(0),buffer.getWritePointer(1),buffer.getNumSamples());
        meterFrame_.store(renderer_.meterFrame(),std::memory_order_relaxed);
    }
    using juce::AudioProcessor::processBlock;

    void getStateInformation(juce::MemoryBlock& data) override
    {
        juce::MemoryOutputStream stream(data,false);
        stream.writeInt(0x31563248);
        for (const auto* p : parameters_)
            stream.writeFloat(p->get());
    }
    void setStateInformation(const void* data,int bytes) override
    {
        (void)restoreUnpublishedState(data,bytes);
    }
    bool restoreUnpublishedState(const void* data,int bytes)
    {
        if (!data || bytes != static_cast<int>(4+4*specs_.size())) return false;
        juce::MemoryInputStream stream(data,static_cast<std::size_t>(bytes),false);
        if (stream.readInt() != 0x31563248) return false;
        std::array<float,specs_.size()> state{};
        for (std::size_t i = 0; i < state.size(); ++i) {
            state[i] = stream.readFloat();
            const auto& s = specs_[i];
            if (!std::isfinite(state[i]) || state[i] < s.low || state[i] > s.high ||
                (s.step == 1.f && state[i] != std::round(state[i])))
                return false;
        }
        if (state[7] >= state[8]) return false;
        for (std::size_t i = 0; i < state.size(); ++i)
            parameters_[i]->setValueNotifyingHost(parameters_[i]->convertTo0to1(state[i]));
        return true;
    }

private:
    struct Spec { const char* id; const char* label; float low,high,step,initial; };
    static constexpr std::array<Spec,11> specs_{{
        {"key","Key",0,11,1,2},{"scale","Scale",0,1,1,1},{"voices","Voices",0,3,1,3},
        {"pitch","Pitch",-12,12,.01f,0},{"formant","Formant",-1,1,.001f,0},
        {"drive","Drive",0,1,.001f,0},{"widener","Widener",0,1,.001f,.55f},
        {"hp","High pass",0,2000,0,80},{"lp","Low pass",2100,15000,0,12000},
        {"mix","Mix",0,1,.001f,.38f},{"output","Output Gain",-24,12,.01f,0}
    }};
    bool updateControls() noexcept
    {
        std::array<float,specs_.size()> v{};
        for (std::size_t i=0;i<v.size();++i) v[i]=parameters_[i]->get();
        if (v==last_) return false;
        const Controls desired{int(v[0]),v[1] == 0.f ? Scale::major : Scale::naturalMinor,
            unsigned(v[2]),v[3],v[4],v[5],v[6],v[7],v[8],v[9],v[10]};
        if (!renderer_.setControls(desired))
            return false;
        last_=v;
        return true;
    }
    std::array<juce::AudioParameterFloat*,specs_.size()> parameters_{};
    std::array<float,specs_.size()> last_{};
    HarmonyLiveRenderer renderer_;
    static_assert(std::atomic<HarmonyMeter::Frame>::is_always_lock_free);
    std::atomic<HarmonyMeter::Frame> meterFrame_{0};
    bool ready_ = false;
};
}
