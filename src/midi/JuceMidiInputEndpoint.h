// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include "../../engine/midi/MidiEndpointPump.h"

namespace armix::midi {
// Real JUCE 8.0.15 MIDI input adapter, separate from AudioDeviceManager.
// All enumeration, open, start, stop and destruction MUST run on the
// endpoint I/O owner, never GUI CONTROL or PCM. The worker owns the driver
// and callback lifetime; the mixer sees only the shared EndpointInbox.
// Deliberately no name-only auto-reconnect or implicit device open.
class JuceMidiInputEndpoint final : private juce::MidiInputCallback {
    std::shared_ptr<EndpointInbox> inbox_;
    std::unique_ptr<juce::MidiInput> input_;
    explicit JuceMidiInputEndpoint(std::shared_ptr<EndpointInbox> inbox)
        :inbox_(std::move(inbox)){}
    void handleIncomingMidiMessage(juce::MidiInput*,const juce::MidiMessage& message) override {
        // Fixed-size CC/Note packets only; no MidiMessage copy, refcount
        // traffic, allocation, JUCE dispatch or hardware enumeration.
        (void)inbox_->capture(message.getRawData(),message.getRawDataSize());
    }
public:
    JuceMidiInputEndpoint(const JuceMidiInputEndpoint&)=delete;
    JuceMidiInputEndpoint& operator=(const JuceMidiInputEndpoint&)=delete;
    ~JuceMidiInputEndpoint(){close();}
    static juce::Array<juce::MidiDeviceInfo> enumerate(){return juce::MidiInput::getAvailableDevices();}
    static std::unique_ptr<JuceMidiInputEndpoint> openExplicit(
        const juce::MidiDeviceInfo& chosen,std::shared_ptr<EndpointInbox> inbox){
        if(!inbox||!inbox->ready()||chosen.identifier.isEmpty()||chosen.name.isEmpty())return {};
        int matches=0;
        for(const auto& device:enumerate())
            if(device.identifier==chosen.identifier&&device.name==chosen.name)++matches;
        if(matches!=1)return {};
        auto endpoint=std::unique_ptr<JuceMidiInputEndpoint>(new JuceMidiInputEndpoint(std::move(inbox)));
        endpoint->input_=juce::MidiInput::openDevice(chosen.identifier,endpoint.get());
        if(!endpoint->input_)return {};
        // Recheck opened port identity before admitting callbacks.
        const auto info=endpoint->input_->getDeviceInfo();
        if(info.identifier!=chosen.identifier||info.name!=chosen.name)return {};
        endpoint->input_->start();return endpoint;
    }
    void close() noexcept {
        if(inbox_)inbox_->closeAdmission();
        // Close admission first. Keep this callback object and inbox alive
        // while JUCE stops and destroys the OS MIDI handle. Backend hangs
        // remain an I/O-owner containment issue; never detach this object.
        if(input_){input_->stop();input_.reset();}
    }
};
} // namespace armix::midi
