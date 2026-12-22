// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/FactoryFxRegistry.h"
#include <iostream>

namespace {
bool check (bool ok, const char* message)
{
    if (! ok) std::cerr << "FAIL FactoryFX registry: " << message << "\n";
    return ok;
}
}

int main()
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory)
        .getChildFile ("armix-factory-test-" + juce::Uuid().toString());
    struct Cleanup final
    {
        juce::File folder;
        ~Cleanup() { folder.deleteRecursively(); }
    } cleanup { root };
    const auto bundle = root.getChildFile ("FactoryFX/ArSonEQ/ArSonEQ.vst3");
    if (! bundle.getParentDirectory().createDirectory().wasOk() ||
        ! bundle.replaceWithText ("original EQ VST3 fixture bytes"))
        return 20;

    const auto sha = juce::SHA256 (bundle).toHexString();
    const auto original = juce::String (R"JSON({
      "schemaVersion":1,"platform":"windows-x64","hostFormat":"VST3",
      "distribution":"engineering-partial",
      "plugins":[{
        "productId":"arson-eq","displayName":"ArSonEQ","category":"EQ",
        "pluginVersion":"0.1.0","sourceRepo":"masarray/arson-eq",
        "sourceCommit":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
        "artifactSha256":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
        "bundleRelativePath":"FactoryFX/ArSonEQ/ArSonEQ.vst3",
        "vst3ClassId":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
        "hostUniqueId":1234,"licenseReview":"approved",
        "entitlementPolicy":"unrestricted",
        "notices":["FactoryFX/licenses/ArSonEQ.txt"],
        "files":[{"path":".","sha256":"__HASH__"}]
      }]
    })JSON").replace ("__HASH__", sha);
    const auto manifest = root.getChildFile ("FactoryFX/factoryfx-manifest.json");
    if (! manifest.replaceWithText (original)) return 21;
    auto scan = armix::factory::Registry::discover (root);
    if (! check (scan.ok() && scan.candidates.size() == 1 &&
                scan.candidates.front().productId == "arson-eq" &&
                scan.candidates.front().hostUniqueId == 1234, "good candidate"))
        return 1;

    bundle.replaceWithText ("tampered EQ data");
    scan = armix::factory::Registry::discover (root);
    if (! check (! scan.ok() && scan.candidates.empty(), "tampered binary rejected"))
        return 2;
    bundle.replaceWithText ("original EQ VST3 fixture bytes");

    manifest.replaceWithText (original.replace ("\"approved\"", "\"pending\""));
    scan = armix::factory::Registry::discover (root);
    if (! check (! scan.ok() && scan.candidates.empty(), "unapproved redistribution rejected"))
        return 3;

    manifest.replaceWithText (original.replace ("FactoryFX/ArSonEQ/ArSonEQ.vst3", "../outside.vst3"));
    scan = armix::factory::Registry::discover (root);
    if (! check (! scan.ok() && scan.candidates.empty(), "path traversal rejected"))
        return 4;

    manifest.replaceWithText (original.replace ("\"hostUniqueId\":1234", "\"hostUniqueId\":\"unknown\""));
    scan = armix::factory::Registry::discover (root);
    if (! check (! scan.ok(), "invalid host unique ID rejected"))
        return 5;

    manifest.replaceWithText (original.replace ("engineering-partial", "production-six"));
    scan = armix::factory::Registry::discover (root);
    if (! check (! scan.ok(), "six-effect production manifest cannot claim one effect"))
        return 6;

    manifest.replaceWithText (original.replace ("engineering-partial", "production-four"));
    scan = armix::factory::Registry::discover (root);
    if (! check (! scan.ok() && scan.candidates.empty(),
                 "four-effect production manifest cannot claim one effect"))
        return 8;


    // A corrupted optional VST3 must be quarantined, not block valid EQ.
    const auto secondBundle = root.getChildFile ("FactoryFX/ArSonComp/ArSonComp.vst3");
    if (! secondBundle.getParentDirectory().createDirectory().wasOk() ||
        ! secondBundle.replaceWithText ("original compressor fixture"))
        return 22;
    auto two = juce::JSON::parse (original);
    auto rowsVar = two.getProperty ("plugins", {});
    auto* rows = rowsVar.getArray();
    if (rows == nullptr || rows->size() != 1) return 23;
    auto second = juce::JSON::parse (juce::JSON::toString (rows->getReference (0)));
    auto* comp = second.getDynamicObject();
    if (comp == nullptr) return 24;
    comp->setProperty ("productId", "arson-comp");
    comp->setProperty ("bundleRelativePath", "FactoryFX/ArSonComp/ArSonComp.vst3");
    comp->setProperty ("hostUniqueId", 2345);
    auto filesVar = second.getProperty ("files", {});
    auto* fileRows = filesVar.getArray();
    if (fileRows == nullptr || fileRows->isEmpty()) return 25;
    fileRows->getReference (0).getDynamicObject()->setProperty (
        "sha256", juce::SHA256 (secondBundle).toHexString());
    rows->add (second);
    const auto twoManifest = juce::JSON::toString (two);
    manifest.replaceWithText (twoManifest);
    secondBundle.replaceWithText ("damaged compressor");
    scan = armix::factory::Registry::discover (root);
    if (! check (! scan.ok() && scan.candidates.empty(),
                 "strict package gate rejects any modified effect")) return 26;
    scan = armix::factory::Registry::discover (root, true);
    if (! check (scan.ok() && scan.candidates.size() == 1 &&
                 scan.candidates.front().productId == "arson-eq" &&
                 ! scan.warnings.isEmpty(),
                 "runtime isolates damaged compressor and preserves verified EQ")) return 27;
    secondBundle.replaceWithText ("original compressor fixture");
    scan = armix::factory::Registry::discover (root, true);
    if (! check (scan.ok() && scan.candidates.size() == 2 &&
                 scan.warnings.isEmpty(), "valid optional effects all load")) return 28;

    // Exact three-product alpha.33 manifest: positive and wrong-ID cases.
    const auto verbBundle = root.getChildFile ("FactoryFX/ArSonVerb/ArSonVerb.vst3");
    if (! verbBundle.getParentDirectory().createDirectory().wasOk() ||
        ! verbBundle.replaceWithText ("original reverb fixture")) return 29;
    auto third = juce::JSON::parse (juce::JSON::toString (rows->getReference (0)));
    auto* verb = third.getDynamicObject();
    if (verb == nullptr) return 30;
    verb->setProperty ("productId", "arson-verb");
    verb->setProperty ("bundleRelativePath", "FactoryFX/ArSonVerb/ArSonVerb.vst3");
    verb->setProperty ("hostUniqueId", 3456);
    auto verbFiles = third.getProperty ("files", {});
    verbFiles.getArray()->getReference (0).getDynamicObject()->setProperty (
        "sha256", juce::SHA256 (verbBundle).toHexString());
    rows->add (third);
    two.getDynamicObject()->setProperty ("distribution", "production-three");
    const auto threeManifest = juce::JSON::toString (two);
    manifest.replaceWithText (threeManifest);
    scan = armix::factory::Registry::discover (root);
    if (! check (scan.ok() && scan.candidates.size() == 3, "exact three production manifest")) return 31;
    manifest.replaceWithText (twoManifest.replace ("engineering-partial", "production-three"));
    scan = armix::factory::Registry::discover (root, true);
    if (! check (! scan.ok(), "three production rejects missing ID even in runtime mode")) return 32;
    manifest.replaceWithText (threeManifest.replace ("arson-verb", "arsonkupik-enhancer"));
    scan = armix::factory::Registry::discover (root);
    if (! check (! scan.ok(), "three production rejects foreign ID")) return 33;

    // Current manifest must load exactly Comp + Verb, ignoring the old EQ file
    // even if it remains in a portable directory from an older release.
    rows->remove (0);
    two.getDynamicObject()->setProperty ("distribution", "production-two");
    const auto currentManifest = juce::JSON::toString (two);
    manifest.replaceWithText (currentManifest);
    scan = armix::factory::Registry::discover (root);
    if (! check (scan.ok() && scan.candidates.size() == 2 &&
                 scan.candidates[0].productId == "arson-comp" &&
                 scan.candidates[1].productId == "arson-verb",
                 "current production two excludes retired EQ")) return 34;
    manifest.replaceWithText (currentManifest.replace ("arson-verb", "arson-eq"));
    scan = armix::factory::Registry::discover (root, true);
    if (! check (! scan.ok(), "current production two rejects retired EQ")) return 35;

    manifest.deleteFile();
    scan = armix::factory::Registry::discover (root);
    if (! check (! scan.ok() && scan.candidates.empty(), "missing manifest rejected"))
        return 7;

    std::cout << "FactoryFX registry: valid package + isolated optional VST3 regression passed\n";
    return 0;
}
