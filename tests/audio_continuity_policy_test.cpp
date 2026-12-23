// SPDX-License-Identifier: AGPL-3.0-only
// Release CTest must execute assertions (including side-effecting begin()).
#ifdef NDEBUG
 #undef NDEBUG
#endif
#include "../engine/device/MixerAssistantNoticePolicy.h"
#include "../engine/device/AudioContinuityPolicy.h"
#include "../engine/device/VendorSafePlaybackPolicy.h"
#include "../engine/device/DirectRouteFence.h"
#include "../engine/device/EndpointIdentityPolicy.h"
#include "../engine/core/BusPatchEnvelope.h"
#include "../engine/core/PerformanceCapturePolicy.h"
#include "../engine/core/PrimaryRenderClock.h"
#include "../engine/device/StandbyPlaybackPolicy.h"
#include <limits>
#include <cstring>
#include <array>
#include <cassert>
#include <cstdint>

static void verifySingleClockHandoff(){
    using Clock=armix::rt::PrimaryRenderClock;
    Clock clock;
    assert(!clock.stoppedProof()&&!clock.tryStandby(0));
    {
        Clock::Lease hardware(clock);
        assert(hardware&&clock.hardwareInFlight());
        clock.hardwareStopped(); // even STOP cannot erase in-flight ownership
        assert(clock.hardwareInFlight()&&!clock.stoppedProof());
        assert(!Clock::Lease(clock));
    }
    const auto stale=clock.stoppedProof();
    clock.hardwareStarting(); // automatic restart before the controller acts
    assert(!clock.tryStandby(stale));
    {Clock::Lease hardware(clock);assert(hardware);}
    clock.hardwareStopped();
    const auto first=clock.tryStandby(clock.stoppedProof());
    assert(first&&!clock.hardwareInFlight());
    assert(!Clock::Lease(clock));
    {
        Clock::Lease standIn(clock,first);
        assert(standIn&&!clock.hardwareInFlight());
        clock.hardwareStarting(); // returns immediately; no join or stolen lease
        assert(!clock.standbyCurrent(first));
        assert(!Clock::Lease(clock));
        assert(!Clock::Lease(clock,first));
    }
    {Clock::Lease hardware(clock);assert(hardware&&clock.hardwareInFlight());}
    clock.hardwareStopped();
    {Clock::Lease retirement(clock,Clock::Role::quiescentControl);assert(retirement&&!clock.stoppedProof());}
    const auto next=clock.tryStandby(clock.stoppedProof());
    assert(next&&next!=first);
    clock.cancelStandby(first);
    assert(clock.standbyCurrent(next));
    {Clock::Lease software(clock,next);assert(software);clock.cancelStandby(next);assert(!clock.stoppedProof());}
    assert(!Clock::Lease(clock,next)&&clock.stoppedProof()&&!Clock::Lease(clock));
}

static void verifyStandbyPlaybackPolicy(){
    using namespace armix::device;
    StandbyPlaybackAttempt attempt;
    assert(!attempt.begin(0,1,1));
    assert(attempt.begin(20,7,1000));
    assert(!attempt.begin(20,8,5000)); // still opening
    attempt.finish(19,true); // late completion cannot authorize this episode
    assert(!attempt.begin(20,8,5000));
    attempt.finish(20,false);
    assert(!attempt.begin(20,7,4000)); // no topology change
    assert(!attempt.begin(20,8,2900)); // no retry storm
    assert(attempt.begin(20,8,3000));
    attempt.finish(20,false);
    assert(!attempt.begin(20,9,8000));
    assert(attempt.begin(36,9,8000));
    attempt.finish(36,true);
    assert(!attempt.begin(36,10,12000)); // do not replace a verified active sink
    attempt.lost(35);
    assert(!attempt.begin(36,10,12000)); // stale sink STOP
    attempt.lost(36);
    assert(!attempt.begin(36,9,12000));
    assert(attempt.begin(36,10,12000)); // exact sink can reappear once

    StandbyPlaybackEnvelope envelope;
    std::array<float,256> l{},r{};
    l.fill(4.f);r.fill(-4.f);
    envelope.process(20,41,48000,2.f,false,l.data(),r.data(),256);
    assert(l.front()>0.f&&l.front()<.001f&&l.back()>l.front()&&l.back()<.125f);
    for(int j=0;j<9;++j){
        l.fill(5.f);r.fill(-5.f);
        envelope.process(20,41,48000,2.f,false,l.data(),r.data(),256);
        for(std::size_t i=0;i<l.size();++i)assert(l[i]<=.125f&&l[i]==-r[i]);
    }
    assert(l.back()==.125f);
    l.fill(.2f);r.fill(-.1f);
    envelope.process(20,41,48000,0.f,false,l.data(),r.data(),256);
    assert(l[80]==0.f&&r[80]==0.f); // MAIN fader zero is not undone
    l.fill(.6f);r.fill(.2f);
    r[10]=std::numeric_limits<float>::infinity();
    envelope.process(36,42,48000,1.f,true,l.data(),r.data(),256);
    assert(l.front()>0.f&&l.front()<.001f&&l[42]==r[42]);
    assert(l[10]==0.f&&r[10]==0.f);
}
static void verifyVendorSafePlayback(){
    using namespace armix::device;
    constexpr VendorWorkspaceEvidence clean{true,true,true,true,true,true,false};
    static_assert(vendorSafeWorkspaceCanEdit(clean));
    static_assert(vendorSafeAutoArmReceiptCurrent(vendorSafeWorkspaceCanEdit(clean),true,true));
    static_assert(!vendorSafeAutoArmReceiptCurrent(vendorSafeWorkspaceCanEdit(clean),false,true));
    static_assert(!vendorSafeAutoArmReceiptCurrent(vendorSafeWorkspaceCanEdit(clean),true,false));
    static_assert(!vendorSafeWorkspaceCanEdit({true,true,false,true,true,true,false}));
    static_assert(!vendorSafeWorkspaceCanEdit({true,true,true,false,true,true,false}));
    static_assert(!vendorSafeWorkspaceCanEdit({true,true,true,true,false,true,false}));
    static_assert(!vendorSafeWorkspaceCanEdit({true,true,true,true,true,true,true}));
    static_assert(!vendorSafeWorkspaceCanEdit({true,false,true,true,true,true,false}));
    static_assert(!vendorSafeAutoArmReceiptCurrent(false,true,true));


    VendorPlaybackEvidence e;e.journal=e.route=e.bound=e.disarmed=e.pristine=e.explicitApply=true;
    assert(vendorSafePlaybackDecision(e)==VendorPlaybackDecision::ready);
    e.checkpoint=true;assert(vendorSafePlaybackDecision(e)==VendorPlaybackDecision::held);
    e.verifiedCheckpoint=true;e.savedResume=true;assert(vendorSafePlaybackDecision(e)==VendorPlaybackDecision::ready);
    e.savedMute=true;assert(vendorSafePlaybackDecision(e)==VendorPlaybackDecision::held);e.savedMute=false;
    e.savedResume=false;assert(vendorSafePlaybackDecision(e)==VendorPlaybackDecision::held);e.savedResume=true;
    e.operatorMute=true;assert(vendorSafePlaybackDecision(e)==VendorPlaybackDecision::held);e.operatorMute=false;
    for(auto field:{&VendorPlaybackEvidence::journal,&VendorPlaybackEvidence::route,&VendorPlaybackEvidence::bound,&VendorPlaybackEvidence::disarmed,&VendorPlaybackEvidence::pristine}){
        auto bad=e;bad.*field=false;assert(vendorSafePlaybackDecision(bad)==VendorPlaybackDecision::reject);
    }
    for(auto field:{&VendorPlaybackEvidence::retained,&VendorPlaybackEvidence::fxFault}){
        auto bad=e;bad.*field=true;assert(vendorSafePlaybackDecision(bad)==VendorPlaybackDecision::reject);
    }
    e.explicitApply=false;assert(vendorSafePlaybackDecision(e)==VendorPlaybackDecision::reject);
    e.automaticIdentity=true;assert(vendorSafePlaybackDecision(e)==VendorPlaybackDecision::ready);

}
static void verifyCheckpointMediaAndMeasuredSignalRecovery(){
    using namespace armix::device;
    using Cause=CheckpointMediaRescue;
    static_assert(coldCheckpointMediaRescue(true,true,true,true,false,Cause::savedFx)==Cause::savedFx);
    static_assert(!temporaryCheckpointMayAutosave(Cause::savedFx));
    static_assert(temporaryCheckpointMayAutosave(Cause::deviceRemap));
    static_assert(!temporaryCheckpointMayAutosave(Cause::none));
    static_assert(coldCheckpointMediaRescue(false,true,true,true,false,Cause::savedFx)==Cause::none);
    static_assert(coldCheckpointMediaRescue(true,false,true,true,false,Cause::savedFx)==Cause::none);
    static_assert(coldCheckpointMediaRescue(true,true,false,true,false,Cause::savedFx)==Cause::none);
    static_assert(coldCheckpointMediaRescue(true,true,true,false,false,Cause::savedFx)==Cause::none);
    static_assert(coldCheckpointMediaRescue(true,true,true,true,true,Cause::savedFx)==Cause::none);
    using P=MixerSignalPathRecoveryPolicy;using Stage=P::Stage;
    P::Sample healthy;
    healthy.epoch=7;healthy.graph=11;healthy.completedCallbacks=100;
    healthy.meterCurrent=healthy.callbackHealthy=healthy.mainExpected=healthy.mainArmed=true;
    healthy.directSourceExpected=true;healthy.directSourcePeak=.3f;
    healthy.nativeMainPeak=.2f;healthy.postMainPeak=.15f;healthy.driverPeak=.15f;
    assert(P::classify(healthy)==Stage::none);
    auto idle=healthy;idle.directSourcePeak=idle.nativeMainPeak=idle.postMainPeak=idle.driverPeak=0.f;
    assert(P::classify(idle)==Stage::none); // no positive evidence, not a fault
    auto gate=healthy;gate.mainArmed=false;gate.driverPeak=gate.postMainPeak=0.f;
    assert(P::classify(gate)==Stage::outputNotArmed);
    auto driver=healthy;driver.driverPeak=0.f;
    assert(P::classify(driver)==Stage::mainToDriverSilent);
    auto source=healthy;source.nativeMainPeak=source.postMainPeak=source.driverPeak=0.f;
    assert(P::classify(source)==Stage::directSourceToMainSilent);
    auto intentional=source;intentional.directSourceExpected=false;
    assert(P::classify(intentional)==Stage::none); // SOURCE ONLY / AUX / FX intent
    for(auto stageSample:{gate,driver,source}){
        auto muted=stageSample;muted.intentionallySilent=true;
        assert(P::classify(muted)==Stage::none); // STOP, MUTE, solo or gain policy
        auto stale=stageSample;stale.meterCurrent=false;
        assert(P::classify(stale)==Stage::none);
        auto stalled=stageSample;stalled.callbackHealthy=false;
        assert(P::classify(stalled)==Stage::none); // real device watchdog owns it
        auto off=stageSample;off.mainExpected=false;
        assert(P::classify(off)==Stage::none);
        auto alternate=stageSample;alternate.alternateMain=true;
        assert(P::classify(alternate)==Stage::none); // intentional separate MAIN sink
    }
    auto missing=healthy;missing.mainSinkUnavailable=true;
    // The driver receipt may still describe an independent healthy MON.
    // A missing MAIN mapping is not consent to silence or move that MON.
    assert(P::classify(missing)==Stage::mainSinkUnavailable);
    missing.alternateMain=true;assert(P::classify(missing)==Stage::none);
    auto invalid=driver;invalid.postMainPeak=std::numeric_limits<float>::quiet_NaN();
    assert(P::classify(invalid)==Stage::none);
    P latch;auto frame=driver;
    assert(latch.observe(1000,frame)==Stage::none);
    for(unsigned i=1;i<=9;++i){
        ++frame.completedCallbacks;
        const auto actual=latch.observe(1000+250*i,frame);
        assert(actual==(i==9?Stage::mainToDriverSilent:Stage::none));
    }
    // A covered bubble does not consume the actual notification.
    ++frame.completedCallbacks;
    assert(latch.observe(3500,frame)==Stage::mainToDriverSilent);
    latch.acknowledge(Stage::mainToDriverSilent,3500);
    ++frame.completedCallbacks;assert(latch.observe(3750,frame)==Stage::none);
    P staleLatch;frame=source;
    assert(staleLatch.observe(1000,frame)==Stage::none);
    for(unsigned i=1;i<=24;++i)
        assert(staleLatch.observe(1000+250*i,frame)==Stage::none);
    ++frame.graph;++frame.completedCallbacks;
    assert(staleLatch.observe(7250,frame)==Stage::none); // a new revision cannot inherit old signal
    for(unsigned i=1;i<=9;++i){
        ++frame.completedCallbacks;
        const auto actual=staleLatch.observe(7250+250*i,frame);
        assert(actual==(i==9?Stage::directSourceToMainSilent:Stage::none));
    }
    assert(staleLatch.observe(10000,idle)==Stage::none);
    P repair;frame=gate;
    assert(repair.observe(1000,frame)==Stage::none);
    Stage measured=Stage::none;
    for(unsigned i=1;i<=9;++i){++frame.completedCallbacks;measured=repair.observe(1000+250*i,frame);}
    assert(measured==Stage::outputNotArmed);
    assert(!repair.takeOutputArmRepair(Stage::mainToDriverSilent));
    assert(repair.takeOutputArmRepair(measured));
    assert(!repair.takeOutputArmRepair(measured)); // no repeated automatic re-arm
    ++frame.completedCallbacks;
    assert(repair.observe(3500,frame)==Stage::outputNotArmed);
    assert(!repair.takeOutputArmRepair(measured));
}
int main() {
    verifyCheckpointMediaAndMeasuredSignalRecovery();
    verifyVendorSafePlayback();
    using armix::device::sameWasapiMonitorSource;
    static_assert(sameWasapiMonitorSource("Windows Audio","Windows Audio",3,3,L"ABC",L"ABC"));
    static_assert(sameWasapiMonitorSource("Windows Audio (Low Latency Mode)","Windows Audio (Low Latency Mode)",3,3,L"ABC",L"ABC"));
    static_assert(sameWasapiMonitorSource("Windows Audio (Exclusive Mode)","Windows Audio (Exclusive Mode)",3,3,L"ABC",L"ABC"));
    static_assert(!sameWasapiMonitorSource("Windows Audio","Windows Audio (Exclusive Mode)",3,3,L"ABC",L"ABC"));
    static_assert(!sameWasapiMonitorSource("Windows Audio","Windows Audio",3,4,L"ABC",L"ABC"));
    static_assert(!sameWasapiMonitorSource("Windows Audio","Windows Audio",3,3,L"ABC",L"DEF"));
    static_assert(!sameWasapiMonitorSource("Windows Audio","Windows Audio",3,3,L"",L""));
    static_assert(!sameWasapiMonitorSource("DirectSound","DirectSound",3,3,L"ABC",L"ABC"));

    verifySingleClockHandoff();
    verifyStandbyPlaybackPolicy();
    using namespace armix::device;
    static_assert(DirectWasapiRecoveryMode::same("Windows Audio","Windows Audio"));
    static_assert(DirectWasapiRecoveryMode::same("Windows Audio (Low Latency Mode)","Windows Audio (Low Latency Mode)"));
    static_assert(!DirectWasapiRecoveryMode::same("Windows Audio (Low Latency Mode)","Windows Audio"));
    static_assert(DirectWasapiRecoveryMode::same("Windows Audio (Exclusive Mode)","Windows Audio (Exclusive Mode)"));
    static_assert(!DirectWasapiRecoveryMode::same("Windows Audio (Exclusive Mode)","Windows Audio"));
    static_assert(!DirectWasapiRecoveryMode::same("Windows Audio (Exclusive Mode)","Windows Audio (Low Latency Mode)"));
    static_assert(!DirectWasapiRecoveryMode::same("Windows Audio","Windows Audio (Exclusive Mode)"));
    static_assert(!DirectWasapiRecoveryMode::same("Windows Audio (Low Latency Mode)","Windows Audio (Exclusive Mode)"));
    static_assert(!DirectWasapiRecoveryMode::supported("Windows Audio (unexpected)"));
    static_assert(!DirectWasapiRecoveryMode::supported("ASIO"));
    using armix::diagnostics::PerformanceCaptureScope;
    using armix::diagnostics::performanceCaptureDurationMs;
    static_assert(performanceCaptureDurationMs(false)==60000u);
    static_assert(performanceCaptureDurationMs(true)==10000u);
    // Model the actual 12 Hz CONTROL scope validation for 60 seconds.
    // Async persistence may be busy on any tick; it is deliberately
    // absent from the scope, not a reason to cancel a healthy render.
    PerformanceCaptureScope capture;
    for(std::uint32_t ms=0;ms<60000;ms+=83)
        assert(capture.interruption()==nullptr);
    const auto reason=[&](bool PerformanceCaptureScope::* field,bool value,const char* expected){
        auto changed=capture;changed.*field=value;
        assert(changed.interruption()!=nullptr);
        assert(std::strcmp(changed.interruption(),expected)==0);
    };
    reason(&PerformanceCaptureScope::workspaceCurrent,false,"WORKSPACE_CHANGED");
    reason(&PerformanceCaptureScope::deviceCurrent,false,"DEVICE_CHANGED");
    reason(&PerformanceCaptureScope::topologyCurrent,false,"GRAPH_CHANGED");
    reason(&PerformanceCaptureScope::outputCurrent,false,"OUTPUT_STATE_CHANGED");
    reason(&PerformanceCaptureScope::routeAuthorized,false,"ROUTE_REVOKED");
    reason(&PerformanceCaptureScope::callbackStalled,true,"RENDER_STALLED");
    reason(&PerformanceCaptureScope::exclusiveTransaction,true,"CONTROL_TRANSACTION");
    reason(&PerformanceCaptureScope::loopback,true,"DIAGNOSTIC_ROUTE");
    reason(&PerformanceCaptureScope::windowAvailable,false,"WINDOW_UNAVAILABLE");
    static_assert(!AudioPowerPolicy::inspectDevice(NativePowerEvent::displayOff));
    static_assert(!AudioPowerPolicy::inspectDevice(NativePowerEvent::displayOn));
    static_assert(!AudioPowerPolicy::inspectDevice(NativePowerEvent::systemSuspend));
    static_assert(AudioPowerPolicy::inspectDevice(NativePowerEvent::systemResume));
    static_assert(!AudioPowerPolicy::changeMixerIntent(NativePowerEvent::systemResume));

    CallbackProgressWatch watch;
    assert(!watch.observe(100,1,true));
    for(std::uint64_t now=600;now<3600;now+=500)
        assert(!watch.observe(now,1,true));
    assert(watch.observe(3600,1,true));
    assert(watch.observe(10000,1,true)); // GUI pause cannot clear a proven stall
    assert(watch.observe(9000,1,true)); // clock regression cannot clear it
    assert(!watch.observe(9500,2,true)); // actual completed block
    assert(!watch.observe(20000,2,true)); // UI pause alone cannot prove stall
    assert(!watch.observe(20500,2,true));
    assert(!watch.observe(21000,2,false)); // device/route removed
    assert(!watch.observe(22000,2,true)); // fresh observation window
    assert(!watch.observe(22500,3,true)); // normal callback progress
    // A missing/fenced device can still have a callback on the stack.
    // Losing eligibility is not a lifecycle receipt or permission to stop.
    watch.reset();
    assert(!watch.observe(100,3,true,true));
    for(std::uint64_t now=600;now<3600;now+=500)
        assert(!watch.observe(now,3,false,true));
    assert(watch.observe(3600,3,false,true));
    assert(watch.blocksDriverLifecycle(true));
    assert(!watch.blocksDriverLifecycle(false)); // idle/absent callback may retry
    assert(watch.observe(9000,3,false,true));
    assert(watch.blocksDriverLifecycle(true));
    assert(!watch.observe(9500,4,true,true)); // completed block, even if next is active
    assert(!watch.blocksDriverLifecycle(true));
    assert(!watch.observe(10000,4,false,false));
    assert(!watch.observe(10500,4,true,false));
    for(std::uint64_t now=11000;now<14000;now+=500)
        assert(!watch.observe(now,4,true,false));
    assert(watch.observe(14000,4,true,false)); // absent callbacks, not a held render owner
    assert(!watch.blocksDriverLifecycle(false));
    assert(!watch.observe(14500,4,false,false));
    OutputContinuityIntent output;
    output.operatorRequested(true);
    output.deviceInterrupted();
    assert(output.desired() && output.interrupted());
    output.deviceInterrupted(); // repeated callback STOP is idempotent
    assert(output.desired());
    output.deviceRecovered();
    assert(output.desired() && !output.interrupted());
    output.deviceInterrupted();
    output.operatorRequested(false); // explicit operator MUTE wins
    assert(!output.desired() && !output.interrupted());
    output.deviceRecovered();
    assert(!output.desired()); // cannot silently undo explicit MUTE

    // Capture completion must not reopen MAIN after an explicit STOP,
    // changed graph/device or physical interruption. Temporary mute itself
    // deliberately leaves the accepted desire unchanged.
    output.operatorRequested(true);
    assert(output.mayResumeTemporaryMute(true,true,false));
    assert(!output.mayResumeTemporaryMute(false,true,false));
    assert(!output.mayResumeTemporaryMute(true,false,false));
    assert(!output.mayResumeTemporaryMute(true,true,true));
    output.deviceInterrupted();
    assert(!output.mayResumeTemporaryMute(true,true,false));
    output.deviceRecovered();
    output.operatorRequested(false);
    assert(!output.mayResumeTemporaryMute(true,true,false));
    output.operatorRequested(true);
    assert(output.mayResumeTemporaryMute(true,true,false));

    // A successful MAIN arm survives same-epoch publication/capture mute.
    assert(output.mayResumeVerifiedEpoch(17,17,false));
    assert(!output.mayResumeVerifiedEpoch(0,17,false));
    assert(!output.mayResumeVerifiedEpoch(17,18,false));
    assert(!output.mayResumeVerifiedEpoch(17,17,true));
    output.deviceInterrupted();
    assert(!output.mayResumeVerifiedEpoch(17,17,false));
    output.operatorRequested(false);
    assert(!output.mayResumeVerifiedEpoch(17,17,false));
    output.deviceRecovered();
    assert(!output.mayResumeVerifiedEpoch(17,17,false));
    output.operatorRequested(true);
    assert(output.mayResumeVerifiedEpoch(18,18,false));

    // OS fallback must never become the approved endpoint. Same label with
    // another MMDevice ID is not the same route; original exact pins can return.
    DirectRouteFence fence;
    using Endpoint=EndpointIdentityPolicy;
    const Endpoint::Selection original{L"Mic",L"Speakers",L"capture-id",L"render-id"};
    const Endpoint::Selection replacement{L"Mic",L"Speakers",L"capture-id",L"different-id"};
    assert(fence.approve("Windows Audio","Speakers","1","3"));
    assert(!fence.observeStart("Windows Audio","Fallback","1","3"));
    assert(!fence.permitted());
    assert(!Endpoint::sameIdentity(original,replacement));
    assert(!fence.resumeExpected("Windows Audio","Fallback","1","3"));
    assert(!fence.resumeExpected("Windows Audio","Speakers","1","c"));
    assert(!fence.permitted());
    assert(Endpoint::sameIdentity(original,original));
    assert(fence.resumeExpected("Windows Audio","Speakers","1","3"));
    assert(fence.permitted());
    // Device authorization is not operator RUNNING authorization.
    output.operatorRequested(false);
    assert(!output.mayResumeVerifiedEpoch(18,18,false));

    // STOP/START may advance the device epoch more than once. Only a
    // retained owner, unchanged workspace and exact selected source carry intent.
    static_assert(mayCarrySecondaryAcrossDeviceEpoch(17,17,19,3,3,42,42));
    static_assert(mayCarrySecondaryAcrossDeviceEpoch(17,17,19,3,3,0,0));
    static_assert(!mayCarrySecondaryAcrossDeviceEpoch(17,17,17,3,3,42,42));
    static_assert(!mayCarrySecondaryAcrossDeviceEpoch(17,18,19,3,3,42,42));
    static_assert(!mayCarrySecondaryAcrossDeviceEpoch(17,17,19,3,4,42,42));
    static_assert(!mayCarrySecondaryAcrossDeviceEpoch(17,17,19,3,3,42,0));
    static_assert(!mayCarrySecondaryAcrossDeviceEpoch(17,17,19,3,3,0,42));
    static_assert(!mayCarrySecondaryAcrossDeviceEpoch(0,0,19,3,3,42,42));
    static_assert(!mayCarrySecondaryAcrossDeviceEpoch(17,17,19,0,0,42,42));

    // The offline document can be edited without replacing its identity.
    // MAIN and a surviving custom ChannelId retain the previous permission.
    static_assert(mayCarryOfflineSecondaryProgramme(true,17,17,0,false));
    static_assert(mayCarryOfflineSecondaryProgramme(true,17,17,42,true));
    static_assert(!mayCarryOfflineSecondaryProgramme(true,17,17,42,false));
    static_assert(!mayCarryOfflineSecondaryProgramme(false,17,17,0,true));
    static_assert(!mayCarryOfflineSecondaryProgramme(false,17,17,42,true));
    static_assert(!mayCarryOfflineSecondaryProgramme(true,17,18,42,true));
    static_assert(!mayCarryOfflineSecondaryProgramme(true,0,0,0,true));

    // Capture before render; disarm/re-arm during the render is a hard
    // session boundary even when the same WASAPI name/rate is selected.
    SecondaryOutputGeneration sink;
    assert(sink.capture()==0&&!sink.valid(0));
    const auto first=sink.beginRearm();
    assert(sink.capture()==0&&!sink.valid(first));
    assert(sink.authorize(first)&&sink.capture()==first);
    sink.revoke();
    assert(!sink.valid(first)&&sink.capture()==0);
    const auto second=sink.beginRearm();
    assert(second!=first&&sink.authorize(second));
    assert(!sink.valid(first)&&sink.valid(second));
    // A source/device fault during reset invalidates the pending ARM.
    const auto interrupted=sink.beginRearm();
    sink.revoke();
    assert(!sink.authorize(interrupted)&&sink.capture()==0);
    const auto recovered=sink.beginRearm();
    assert(sink.authorize(recovered)&&sink.capture()==recovered);
    for(int i=0;i<10000;++i){
        const auto stale=sink.capture();
        sink.revoke();
        const auto next=sink.beginRearm();
        assert(!sink.valid(stale)&&sink.authorize(next)&&sink.valid(next));
        assert(!sink.valid(stale));
    }

    // User intent, not sound level, governs recovery presentation.
    static_assert(audioRecoveryNeedsSetup(true,false,false,false,false,false));
    static_assert(audioRecoveryNeedsSetup(false,true,false,false,false,false));
    static_assert(audioRecoveryNeedsSetup(false,false,false,false,false,true));
    static_assert(!audioRecoveryNeedsSetup(false,false,false,false,false,false));
    static_assert(!audioRecoveryNeedsSetup(false,true,true,false,false,false));
    static_assert(!audioRecoveryNeedsSetup(false,true,false,true,false,false));
    static_assert(!audioRecoveryNeedsSetup(false,true,false,false,true,false));
    // No-progress and exhausted restore must surface even if the last
    // monitor flag is armed or the operator intentionally muted MAIN.
    static_assert(audioRecoveryNeedsSetup(false,true,true,false,false,false,true));
    static_assert(audioRecoveryNeedsSetup(false,false,true,true,true,false,true));
    static_assert(audioRecoveryNeedsSetup(false,false,false,false,false,false,false,true));
    static_assert(!audioRecoveryNeedsSetup(false,true,true,false,false,false,false,false));
    AudioRecoveryOffer waiting;
    assert(waiting.observe(100,true,true)==0);
    assert(waiting.observe(1500,true,false)==0);
    assert(waiting.observe(2000,true,true)==0);
    assert(waiting.observe(3499,true,true)==0);
    assert(waiting.observe(3500,true,true)!=0);
    assert(waiting.observe(3600,false,false)==0);
    assert(waiting.observe(3700,true,true)==0);
    AudioRecoveryOffer offer;
    assert(offer.observe(100,true,true)==0);
    assert(offer.observe(1599,true,true)==0);
    const auto firstOffer=offer.observe(1600,true,true);
    assert(firstOffer!=0 && offer.observe(1700,true,true)==firstOffer);
    assert(offer.observe(1800,true,false)==0); // busy: do not issue another episode
    assert(offer.observe(1900,true,true)==firstOffer);
    assert(offer.observe(2000,false,true)==0); // verified endpoint returned
    assert(offer.observe(2100,true,true)==0);
    assert(offer.observe(3599,true,true)==0);
    assert(offer.observe(3600,true,true)>firstOffer);
    assert(offer.observe(3700,false,true)==0);
    assert(offer.observe(3800,true,true)==0);
    assert(offer.observe(3900,false,true)==0); // transient restart never offers setup
    AudioRecoveryOffer detached;
    assert(detached.observe(100,true,true,true)==0);
    assert(detached.observe(1099,true,true,true)==0);
    const auto detachedOffer=detached.observe(1100,true,true,true);
    assert(detachedOffer!=0&&detached.observe(1200,true,true,true)==detachedOffer);
    assert(detached.observe(1250,false,true,true)==0); // standby or primary is already live

    {
        using Policy=armix::device::MixerAssistantNoticePolicy;
        using Notice=Policy::Notice;
        Policy robot;
        Policy::Sample frame{1,1,0,true,0.f};
        // Silence and an isolated near-limit tick are not fault episodes.
        assert(robot.observe(100,frame)==Notice::none);
        ++frame.callbacks;frame.outputPeak=1.f;
        assert(robot.observe(200,frame)==Notice::none);
        ++frame.callbacks;frame.outputPeak=0.f;
        assert(robot.observe(300,frame)==Notice::none);
        frame.overBudgetInWindow=3;frame.outputPeak=1.f;
        Notice result=Notice::none;
        for(std::uint64_t t=400;t<=1400;t+=100){
            ++frame.callbacks;
            result=robot.observe(t,frame);
            if(t<1150)assert(result==Notice::none);
        }
        assert(result==Notice::renderLate); // priority over near-limit
        robot.acknowledge(result,1400);
        ++frame.callbacks;
        assert(robot.observe(1500,frame)==Notice::none); // single global cooldown
        assert(robot.observe(1600,frame)==Notice::none); // stale callback
        frame={}; // manual mute, unplug, or unproven render invalidates pending
        assert(robot.observe(1700,frame)==Notice::none);
        frame={2,1,0,false,1.f}; // a new scope has no evidence from the old one
        assert(robot.observe(13'500,frame)==Notice::none);
        for(std::uint64_t t=13'600;t<=14'400;t+=100){
            ++frame.callbacks;
            result=robot.observe(t,frame);
        }
        assert(result==Notice::outputNearLimit);
        // Declining to show due to a higher-priority bubble must not consume it.
        ++frame.callbacks;
        assert(robot.observe(14'500,frame)==Notice::outputNearLimit);
        robot.acknowledge(Notice::outputNearLimit,14'500);
        for(std::uint64_t t=14'600;t<=28'000;t+=100){
            ++frame.callbacks;
            assert(robot.observe(t,frame)==Notice::none); // no repeat on sustained fault
        }
        for(std::uint64_t t=28'100;t<=32'200;t+=100){
            ++frame.callbacks;frame.outputPeak=0.f;
            assert(robot.observe(t,frame)==Notice::none);
        }
        for(std::uint64_t t=32'300;t<=33'100;t+=100){
            ++frame.callbacks;frame.outputPeak=1.f;
            result=robot.observe(t,frame);
        }
        assert(result==Notice::outputNearLimit); // a new real episode may speak
    }

    // Hotplug neither acts before a real arrival nor replaces operator intent.
    static_assert(firstPlaybackArrival(2000,0,true,true)==FirstPlaybackArrival::wait);
    static_assert(firstPlaybackArrival(1999,1000,true,true)==FirstPlaybackArrival::wait);
    static_assert(firstPlaybackArrival(2000,1000,true,true)==FirstPlaybackArrival::inspect);
    static_assert(firstPlaybackArrival(2000,1000,true,false)==FirstPlaybackArrival::wait);
    static_assert(firstPlaybackArrival(3000,1000,true,true)==FirstPlaybackArrival::inspect);
    static_assert(firstPlaybackArrival(3000,1000,false,true)==FirstPlaybackArrival::discard);
    static_assert(firstPlaybackArrival(9001,1000,true,true)==FirstPlaybackArrival::discard);
    static_assert(firstPlaybackArrival(6500,5000,true,true,2000)==FirstPlaybackArrival::wait);
    static_assert(firstPlaybackArrival(7000,5000,true,true,2000)==FirstPlaybackArrival::inspect);

    std::uint64_t arrivalAt=1000, callbackBaseline=40;
    refreshEndpointArrival(arrivalAt,callbackBaseline,8900,50);
    assert(arrivalAt==8900 && callbackBaseline==40); // late ACTIVE is not lost
    assert(firstPlaybackArrival(9001,arrivalAt,true,true)==FirstPlaybackArrival::wait);
    assert(firstPlaybackArrival(9900,arrivalAt,true,true)==FirstPlaybackArrival::inspect);
    refreshEndpointArrival(arrivalAt,callbackBaseline,16901,55);
    assert(arrivalAt==16901 && callbackBaseline==55); // a new episode

    static_assert(!retainedReopenWindowExpired(120000,0)); // long uptime, no attempt
    static_assert(!retainedReopenWindowExpired(1999,2000)); // no unsigned underflow
    static_assert(!retainedReopenWindowExpired(9999,2000));
    static_assert(retainedReopenWindowExpired(10000,2000));
    static_assert(mayStartGenericEndpointArrival(1000,0,0));
    // Sustained device-list echoes neither delay a live episode nor renew
    // the reopen budget, even after a first attempt clears the hint.
    for(std::uint64_t tick=1010;tick<=9000;tick+=10)
        assert(!mayStartGenericEndpointArrival(tick,1000,0));
    static_assert(!mayStartGenericEndpointArrival(9999,0,2000));
    static_assert(mayStartGenericEndpointArrival(10000,0,2000));
    AudioContinuityRetry retry;
    retry.fault(100);
    const auto generation=retry.generation();
    assert(!retry.due(449) && retry.due(450));
    retry.failed(450);
    assert(!retry.due(1449) && retry.due(1450));
    retry.failed(1450);
    assert(retry.due(4450));
    retry.failed(4450);
    assert(retry.due(12450));
    retry.failed(12450);
    assert(retry.due(42450)); // bounded cadence but never permanently exhausted
    for(unsigned i=0;i<100;++i)retry.failed(42450);
    assert(retry.attempts()==4 && !retry.due(72449) && retry.due(72450));
    retry.endpointReturned(42500);
    for(std::uint64_t tick=42510;tick<=42850;tick+=10)
        retry.endpointReturned(tick);
    assert(!retry.due(42849) && retry.due(42850));
    retry.recovered();
    assert(!retry.pending() && retry.generation()>generation);
    retry.fault(50000);
    assert(retry.pending());
    retry.cancel();
    assert(!retry.pending());

    using armix::mixer::BusPatchEnvelope;
    BusPatchEnvelope fade;
    std::array<float,32> left{},right{},tap{};
    float* pcm[]={left.data(),right.data()};
    auto block=[&](bool audible=true){
        left.fill(1.f);right.fill(1.f);tap.fill(1.f);
        return fade.process(pcm,2,tap.data(),nullptr,32,48000.,true,audible);
    };
    assert(fade.begin()&&!fade.begin());
    float last=1.f;
    BusPatchEnvelope::Block b;
    for(int i=0;i<8;++i){
        b=block();
        for(float sample:left){assert(sample>=0.f&&sample<=last);last=sample;}
        assert(left==right&&left==tap);
        if(i<7){assert(!b.complete);fade.acknowledge(b);}
    }
    assert(b.complete&&!fade.ready()); // receipt is after PCM publication
    fade.acknowledge(b);assert(fade.ready());
    b=block();assert(left.back()==0.f&&tap.back()==0.f);
    fade.finish(true);
    b=block(false);assert(!b.complete&&left.back()==0.f);
    last=0.f;
    for(int i=0;i<8;++i){
        b=block();
        for(float sample:left){assert(sample>=last&&sample<=1.f);last=sample;}
        fade.acknowledge(b);
    }
    assert(b.complete&&left.back()==1.f&&fade.begin());
    b=block();fade.finish(true);fade.acknowledge(b);
    b=block();assert(left.back()>left.front()); // cancellation restores old level
    fade.reset();b=block();assert(b.phase==BusPatchEnvelope::idle&&left.front()==1.f);
    // Delayed AUDIO receipts must not complete a later CONTROL transaction.
    // Reset/restart can occur without an intervening idle audio block.
    for(double rate : {44100.,48000.,96000.,192000.}) {
        BusPatchEnvelope transaction;
        auto nextBlock=[&](bool audible=true){
            left.fill(1.f);right.fill(1.f);tap.fill(1.f);
            return transaction.process(pcm,2,tap.data(),nullptr,32,rate,true,audible);
        };
        auto complete=[&](bool rising){
            BusPatchEnvelope::Block receipt;
            float previous=rising?0.f:1.f;
            for(int n=0;n<100;++n){
                receipt=nextBlock();
                for(float sample:left){
                    assert(sample>=0.f&&sample<=1.f);
                    assert(rising?sample>=previous:sample<=previous);
                    previous=sample;
                }
                assert(left==right&&left==tap);
                if(receipt.complete)return receipt;
                transaction.acknowledge(receipt);
            }
            assert(false);return receipt;
        };
        assert(transaction.begin());
        const auto staleOut=complete(false);
        transaction.reset();
        assert(transaction.begin());
        transaction.acknowledge(staleOut);
        assert(!transaction.ready());
        auto fresh=nextBlock();
        assert(left.front()>.9f&&!fresh.complete);
        transaction.acknowledge(complete(false));
        assert(transaction.ready());
        transaction.finish(true);
        fresh=nextBlock(false);
        assert(left.back()==0.f&&!fresh.complete);
        const auto staleIn=complete(true);
        transaction.reset();
        assert(transaction.begin());
        transaction.acknowledge(complete(false));
        assert(transaction.ready());
        transaction.finish(true);
        transaction.acknowledge(staleIn);
        assert(!transaction.begin());
        fresh=nextBlock();
        assert(fresh.phase==BusPatchEnvelope::fadeIn&&left.front()<.1f);
        transaction.acknowledge(complete(true));
        assert(transaction.begin());
    }
}
