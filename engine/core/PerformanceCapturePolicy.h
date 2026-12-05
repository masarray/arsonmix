// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>

namespace armix::diagnostics {
// CONTROL-only evidence classification. Background persistence/backup busy
// flags are intentionally not render identity; real device/graph/output
// changes and unverified render remain fail-closed.
struct PerformanceCaptureScope final {
    bool workspaceCurrent=true,deviceCurrent=true,topologyCurrent=true,
         outputCurrent=true,routeAuthorized=true,callbackStalled=false,
         exclusiveTransaction=false,loopback=false,windowAvailable=true;
    constexpr const char* interruption() const noexcept {
        if(!windowAvailable)return "WINDOW_UNAVAILABLE";
        if(exclusiveTransaction)return "CONTROL_TRANSACTION";
        if(!workspaceCurrent)return "WORKSPACE_CHANGED";
        if(!deviceCurrent)return "DEVICE_CHANGED";
        if(!routeAuthorized)return "ROUTE_REVOKED";
        if(!topologyCurrent)return "GRAPH_CHANGED";
        if(!outputCurrent)return "OUTPUT_STATE_CHANGED";
        if(callbackStalled)return "RENDER_STALLED";
        if(loopback)return "DIAGNOSTIC_ROUTE";
        return nullptr;
    }
};
constexpr std::uint32_t performanceCaptureDurationMs(bool benchmark) noexcept {
    return benchmark?10000u:60000u;
}
} // namespace armix::diagnostics
