// SPDX-License-Identifier: AGPL-3.0-only
// Actual platform adapter SDK compile, not physical device qualification.
#include "../src/midi/PlatformMidiInputEndpoint.h"
#include <type_traits>
using namespace armix::midi;
static_assert(!std::is_copy_constructible_v<PlatformMidiInputEndpoint>);
#if defined(_WIN32)
static_assert(PlatformMidiInputEndpoint::supported);
#endif
void compileAdapter(const DeviceIdentity& device,std::shared_ptr<EndpointInbox> inbox){
    auto inputs=PlatformMidiInputEndpoint::enumerate();
    bool quarantined=false;
    auto port=PlatformMidiInputEndpoint::openExplicit(device,std::move(inbox),quarantined);
    if(port)(void)port->close();
    (void)inputs;
}
