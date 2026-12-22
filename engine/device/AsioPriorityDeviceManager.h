// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_audio_devices/juce_audio_devices.h>

namespace armix::device
{
// Keep JUCE's native backend ordering. A same-named ASIO duplex class
// proves neither physical hardware nor a speaker route. Dedicated first-run
// ASIO is selected explicitly only by the verified PnP/package + pin owner.
using AsioPriorityDeviceManager = juce::AudioDeviceManager;
} // namespace armix::device
