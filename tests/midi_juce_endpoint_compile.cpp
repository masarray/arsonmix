// SPDX-License-Identifier: AGPL-3.0-only
// Syntax-only check against the repository's exact JUCE SDK pin.
// No driver opening, JUCE module linking, hardware or app build.
#include "../src/midi/JuceMidiInputEndpoint.h"
#include <type_traits>
static_assert(!std::is_copy_constructible_v<armix::midi::JuceMidiInputEndpoint>);
void compileAdapter(const juce::MidiDeviceInfo& device,
                    std::shared_ptr<armix::midi::EndpointInbox> inbox){
    auto inputs=armix::midi::JuceMidiInputEndpoint::enumerate();
    auto port=armix::midi::JuceMidiInputEndpoint::openExplicit(device,std::move(inbox));
    if(port)port->close();
    (void)inputs;
}
