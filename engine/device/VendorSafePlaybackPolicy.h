// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
namespace armix::device {
// Pure evidence-based admission of a new source-none graph. No authority
// to restore old vendor state or select a device.
struct VendorPlaybackEvidence {
    bool journal=false,route=false,bound=false,disarmed=false,pristine=false,retained=false,fxFault=false;
    bool explicitApply=false,automaticIdentity=false,checkpoint=false,verifiedCheckpoint=false;
    bool savedMute=false,savedResume=true,operatorMute=false;
};
enum class VendorPlaybackDecision { reject, held, ready };
constexpr bool vendorSafePlaybackCandidate(VendorPlaybackEvidence e) noexcept {
    return e.journal&&e.route&&e.bound&&e.disarmed&&e.pristine&&!e.retained&&!e.fxFault;
}
constexpr VendorPlaybackDecision vendorSafePlaybackDecision(VendorPlaybackEvidence e) noexcept {
    if(!vendorSafePlaybackCandidate(e)||(!e.explicitApply&&!e.automaticIdentity))return VendorPlaybackDecision::reject;
    return (e.operatorMute||(e.checkpoint&&(!e.verifiedCheckpoint||e.savedMute||!e.savedResume)))
      ?VendorPlaybackDecision::held:VendorPlaybackDecision::ready;
}
}
