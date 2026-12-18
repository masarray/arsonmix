// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/device/FirstRunEndpointPolicy.h"
#include "../engine/device/WindowsVendorAsioFirstRun.h"
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <vector>
using P = armix::device::FirstRunEndpointPolicy;
using E = P::Endpoint;
static E ep (const wchar_t* id, const wchar_t* name, P::Direction direction,
             P::Kind kind, bool current = false, bool historical = false)
{
    E e;
    e.id = id; e.name = name; e.direction = direction; e.kind = kind;
    e.active = true; e.verifiedIdentity = true; e.uniqueNativeName = true;
    e.stereo = true; e.currentDefaultRender = current;
    e.preInstallDefaultRender = historical;
    return e;
}
static void expect (bool good, const char* why)
{
    if (!good) throw std::runtime_error (why);
}
int main()
{
    try
    {
        using armix::device::asioServerInDevicePackage;
        expect(asioServerInDevicePackage(LR"(C:\Store\driver_123\driver.inf)",
                                         LR"(C:\Store\driver_123\x64\nativeasio.dll)"),
               "exact local package with a subfolder");
        expect(!asioServerInDevicePackage(LR"(C:\Store\driver_123\driver.inf)",
                                          LR"(C:\Store\driver_123_other\nativeasio.dll)")&&
               !asioServerInDevicePackage(LR"(C:\Store\driver_123\driver.inf)",
                                          LR"(C:\Program Files\VirtualAsio.dll)"),
               "neighboring and external packages cannot be mistaken for the physical driver");
        const auto physical = ep (L"{real-01}", L"Speakers Realtek",
            P::Direction::render, P::Kind::physical, true);
        const auto cable = ep (L"{cable-01}", L"CABLE Output (VB-Audio)",
            P::Direction::capture, P::Kind::standardVbCable);
        const auto virtualRender = ep (L"{vb-play}", L"CABLE Input (VB-Audio)",
            P::Direction::render, P::Kind::otherVirtual, true);
        std::vector<E> inventory {physical, cable};
        auto d = P::choose (inventory, true);
        expect (d.outcome == P::Outcome::preserveSavedProfile &&
                !d.mayAttemptApply(), "saved ASIO must be untouchable");

        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::cableToSpeakers &&
                d.captureId == cable.id && d.renderId == physical.id &&
                d.mayAttemptApply(), "verified first-run cable to physical");

        inventory = {virtualRender, physical, cable};
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::cableToSpeakers &&
                d.renderId == physical.id, "never choose CABLE Input as speaker");

        inventory = {physical};
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::playbackOnly && !d.hasCapture() &&
                d.hasPlayback(), "driver absent: Player still has physical output");

        inventory = {virtualRender, cable};
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::noVerifiedPlayback &&
                !d.mayAttemptApply(), "virtual output only: fail closed");

        auto secondPhysical = ep (L"{real-02}", L"USB Headphones",
            P::Direction::render, P::Kind::physical);
        inventory = {physical, secondPhysical, cable};
        inventory[0].currentDefaultRender = false;
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::chooseSpeakers,
                "two physical outputs with no default require selection");
        inventory[1].preInstallDefaultRender = true;
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::cableToSpeakers &&
                d.renderId == secondPhysical.id,
                "historical physical speaker preferred over changed default");
        inventory[0].currentDefaultRender = true;
        d = P::choose (inventory, false);
        expect (d.renderId == physical.id,
                "current verified physical Windows default outranks old history");

        inventory[0].preInstallDefaultRender = true;
        inventory[0].currentDefaultRender = false;
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::chooseSpeakers &&
                !d.mayAttemptApply(),
                "two contradictory pre-install defaults must fail closed");
        inventory[0].preInstallDefaultRender = false;
        inventory[1].preInstallDefaultRender = false;
        inventory[1].currentDefaultRender = true;
        inventory[0].currentDefaultRender = true;
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::chooseSpeakers &&
                !d.mayAttemptApply(),
                "two contradictory active defaults must fail closed");

        auto duplicate = secondPhysical;
        duplicate.id = L"{real-03}";
        inventory = {physical, secondPhysical, duplicate};
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::playbackOnly && d.renderId == physical.id,
                "duplicate unrelated names do not defeat a verified default");
        inventory[0].currentDefaultRender = false;
        inventory[1].currentDefaultRender = true;
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::chooseSpeakers && !d.mayAttemptApply(),
                "ambiguous default name never redirects to an unrelated device");

        inventory = {physical, cable, cable};
        inventory[2].id = L"{cable-02}";
        inventory[2].name = L"CABLE Output 2";
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::chooseCapture &&
                !d.hasCapture() && !d.mayAttemptApply(),
                "multiple verified capture cables cannot be guessed");

        inventory = {physical, cable};
        inventory[1].id = physical.id;
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::invalidInventory,
                "duplicate native IDs rejected");
        inventory[1].id = L"";
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::invalidInventory,
                "blank native ID rejected");

        inventory = {physical, cable};
        inventory[1].verifiedIdentity = false;
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::playbackOnly && !d.hasCapture(),
                "unverified VB-CABLE identity cannot be authorized");
        inventory[1].verifiedIdentity = true;
        inventory[1].uniqueNativeName = false;
        d = P::choose (inventory, false);
        expect (!d.hasCapture(), "ambiguous name cannot open through JUCE");

        inventory = {physical, cable};
        inventory[0].active = false;
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::noVerifiedPlayback,
                "unplugged speaker never accepted");
        inventory[0].active = true;
        inventory[0].stereo = false;
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::noVerifiedPlayback,
                "mono output cannot claim MAIN stereo");

        inventory = {physical, cable};
        inventory[1].kind = P::Kind::unknown;
        d = P::choose (inventory, false);
        expect (d.outcome == P::Outcome::playbackOnly && !d.hasCapture(),
                "name alone never certifies vendor identity");

        // Recovery choices are read-only and follow explicit exact-ID history.
        auto headphones=ep(L"{hp-id}",L"Headphones",P::Direction::render,P::Kind::physical);
        auto monitors=ep(L"{monitor-id}",L"Monitors",P::Direction::render,P::Kind::physical);
        std::vector<std::wstring> recent;
        P::rememberRender(recent,monitors.id);
        P::rememberRender(recent,headphones.id);
        P::rememberRender(recent,virtualRender.id); // even bad/legacy history grants no eligibility
        P::rememberRender(recent,L"bad\nid");
        inventory={virtualRender,physical,monitors,headphones,cable};
        const auto choice=[&](std::wstring_view lost={}) {
            const auto result=P::suggestRecoveryRender(inventory,recent,lost);
            return result?result->id:std::wstring{};
        };
        expect(choice()==headphones.id,"recent verified physical output beats Windows default");
        expect(choice(L"Headphones")==monitors.id,"lost preferred endpoint cannot win");
        inventory[3].name=L"Headphones renamed"; // same MMDevice ID
        expect(choice()==headphones.id,"rename keeps identity");
        inventory[3].id=L"{lookalike-other-id}";
        expect(choice()==monitors.id,"same name with a new endpoint ID is not learned");
        inventory[2].stereo=false;
        expect(choice()==physical.id,"no available learned output uses verified Windows default");
        inventory[1].currentDefaultRender=false;
        expect(choice().empty(),"multiple verified alternatives: let the user choose");
        inventory[3].active=false;
        expect(choice()==physical.id,"sole physical stereo candidate is offered even when default is virtual");
        inventory[3].active=true;
        inventory[2]=monitors;
        inventory.push_back(monitors);
        expect(choice().empty(),"duplicate ID or duplicate label cannot be a suggestion");
        for(int i=0;i!=14;++i)P::rememberRender(recent,std::to_wstring(i));
        P::rememberRender(recent,L"11");
        expect(recent.size()==P::recentLimit&&recent.front()==L"11"&&recent.back()==L"8",
               "history is deduplicated, size-capped and most-recent-first");

        std::cout << "FirstRunEndpointPolicy deterministic safety scenarios PASS\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& e)
    {
        std::cerr << "FirstRunEndpointPolicy FAIL: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
}
