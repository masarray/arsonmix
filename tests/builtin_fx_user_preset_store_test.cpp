// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/BuiltInFxUserPresetStore.h"
#include <array>
#include <limits>
#include <stdexcept>
#include <string>
#include <iostream>
using armix::storage::BuiltInFxUserPreset;
using armix::storage::BuiltInFxUserPresetStore;

// Do not use <cassert>: Release/NDEBUG omits both assertions AND their
// mutating operations, producing a false-green Windows CTest.
#define REQUIRE(expr) do { if (!(expr)) throw std::runtime_error(\
    std::string("PRESET_TEST_FAILED: ") + #expr + " at line " +\
    std::to_string(__LINE__)); } while (false)


static juce::var object(std::initializer_list<std::pair<const char*,juce::var>> fields) {
    juce::var out(new juce::DynamicObject());
    for(const auto& item:fields)
        out.getDynamicObject()->setProperty(item.first,item.second);
    return out;
}
static BuiltInFxUserPreset limiter(){
    return {{},"armix.builtin.limiter.v1","Live peak safety","My Presets",
      object({{"gainDb",3.0},{"ceilingDb",-2.0},{"releaseMs",250.0},{"style",2},{"autoRelease",true}})};
}
static BuiltInFxUserPreset comp() {
    return {{}, "armix.builtin.channel-compressor.v1", "Live Vocal", "Voice",
       object({{"thresholdDb",-18.0},{"ratio",3.0},{"attackMs",10.0},
          {"releaseMs",120.0},{"kneeDb",6.0},{"makeupDb",2.0},{"mix",1.0}})};
}
static BuiltInFxUserPreset harmony() {
    return {{}, "armix.builtin.arson-harmony.v1","My Trio","Harmony",
      object({{"key",0},{"scale",0},{"voices",3},{"voiceMode",0},
        {"correction",false},{"wet",0.45},{"space",0.6},
        {"color",0.5},{"gainDb",0.0}})};
}
static BuiltInFxUserPreset throwSettings() {
    return {{}, "armix.builtin.vocal-throw.v1","Last Word","Vocal",
      object({{"mode",2},{"bpm",120.0},{"division",0},{"repeats",3},
        {"captureMs",460.0},{"silenceMs",220.0},{"thresholdDb",-35.0},
        {"wet",0.42},{"decay",0.55},{"ducking",0.7}})};
}
static BuiltInFxUserPreset graphicEq31() {
    juce::var bands(juce::Array<juce::var>{});
    for(int i=0;i<31;++i)
        bands.append(i==0?12.0:i==30?-12.0:i==15?2.5:0.0);
    return {{}, "armix.builtin.graphic-eq31.v1","Voice Curve","My Presets",
        object({{"bands",bands},{"levelDb",-4.5}})};
}
static BuiltInFxUserPreset reverb() {
    juce::var values(juce::Array<juce::var>{});
    for(double v:{.137,32.,2.45,.89,.94,10400.,150.,15500.,.2,.28,1.15,.36,.18})
        values.append(v);
    return {{},"armix.builtin.vocal-reverb.v1","My Vocal Space","My Presets",
        object({{"algorithm",1},{"values",values}})};
}
static BuiltInFxUserPreset deEzzer() {
    return {{}, "armix.builtin.de-ezzer.v1","Natural Sibilance","My Presets",
        object({{"amount",.42},{"sensitivity",.5},{"rangeDb",8.0},
            {"mode","Voice"},{"shape","Focused"}})};
}
static BuiltInFxUserPreset antiNoiz() {
    return {{},"armix.builtin.anti-noiz.v1","Musical Clean","My Presets",
        object({{"mode","Singing"},{"cleanDb",9.5},{"silenceDb",21.0},
                {"musicProtect",.75},{"enabled",true}})};
}
static BuiltInFxUserPreset delay(){
    namespace vd=armix::builtin_fx::vocal_delay;
    vd::Parameters p{};p.style=vd::EchoStyle::multitap;p.adaptiveFocus=true;p.spillover=true;
    REQUIRE(vd::setTempo(p,120,2));p.enabled=false;p.hit=true;
    return {{},"armix.builtin.vocal-delay.v2","Dream Pop","My Presets",vd::PortablePreset::encode(p)};
}
static BuiltInFxUserPreset eq() {
    auto bands=juce::var(juce::Array<juce::var>{});
    for(int i=0;i<8;++i)
        bands.append(object({{"enabled",i==2},{"frequencyHz",i==2?2300.0:1000.0},
                  {"gainDb",i==2?2.5:0.0},{"q",1.0},{"slope",12}}));
    return {{}, "armix.builtin.channel-eq.v1","Vocal Presence","Voice",
        object({{"bands",bands}})};
}
int main() {
  try {
    const auto testRoot=juce::File::getSpecialLocation(
       juce::File::tempDirectory).getChildFile(
           "ArSonMix-Preset-CTest-"+juce::Uuid().toDashedString());
    REQUIRE(!testRoot.exists());
    struct Cleanup { juce::File folder;~Cleanup(){folder.deleteRecursively();} } cleanup{testRoot};
    BuiltInFxUserPresetStore store(testRoot);
    auto items=std::array{comp(),harmony(),throwSettings(),eq(),graphicEq31(),reverb(),deEzzer(),antiNoiz(),delay(),limiter()};
    for(auto& item:items) {
        REQUIRE(BuiltInFxUserPresetStore::validateSettings(item.catalogId,item.settings));
        REQUIRE(store.saveNew(item).isEmpty());
        REQUIRE(BuiltInFxUserPresetStore::safeId(item.id));
        BuiltInFxUserPreset readback;
        REQUIRE(store.read(item.catalogId,item.id,readback).isEmpty());
        REQUIRE(readback.name==item.name);
        REQUIRE(juce::JSON::toString(readback.settings,false)==
               juce::JSON::toString(item.settings,false));
        const BuiltInFxUserPresetStore reopened(testRoot);
        BuiltInFxUserPreset cold;
        REQUIRE(reopened.read(item.catalogId,item.id,cold).isEmpty());
        REQUIRE(cold.id==item.id);
        REQUIRE(reopened.enumerate(item.catalogId).size()==1);
        // Presets are effect-scoped rather than channel, slot or device-scoped.
        for(const auto& other:items)
          if(other.catalogId!=item.catalogId) {
             BuiltInFxUserPreset wrong;
             REQUIRE(reopened.read(other.catalogId,item.id,wrong).isNotEmpty());
          }
    }
    {
        namespace vd=armix::builtin_fx::vocal_delay;
        const auto good=delay();
        vd::Parameters p{};p.enabled=false;p.hit=true;
        REQUIRE(vd::PortablePreset::decode(good.settings,p)&&!p.enabled&&!p.hit&&p.bpmQuarter==480&&p.timeMs==375.f&&!p.smartStage);
        auto modern=delay();modern.settings.getDynamicObject()->setProperty("smartStage",true);
        REQUIRE(BuiltInFxUserPresetStore::validateSettings(modern.catalogId,modern.settings));
        REQUIRE(vd::PortablePreset::decode(modern.settings,p)&&p.smartStage);
        REQUIRE(vd::PortablePreset::decode(vd::PortablePreset::encode(p),p)&&p.smartStage);
        auto concert=delay();concert.settings.getDynamicObject()->setProperty("smartStage",true);
        concert.settings.getDynamicObject()->setProperty("throwMode",1);
        REQUIRE(BuiltInFxUserPresetStore::validateSettings(concert.catalogId,concert.settings));
        REQUIRE(vd::PortablePreset::decode(concert.settings,p)&&p.throwMode==vd::ThrowMode::concert);
        REQUIRE(vd::PortablePreset::decode(vd::PortablePreset::encode(p),p)&&p.throwMode==vd::ThrowMode::concert);
        concert.settings.getDynamicObject()->setProperty("throwMode",9);
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(concert.catalogId,concert.settings));
        modern.settings.getDynamicObject()->setProperty("smartStage",false);
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(modern.catalogId,modern.settings));
        for(const char* key:{"enabled","hit","sourceChannelId","rackBypassed"}){
            auto bad=delay();bad.settings.getDynamicObject()->setProperty(key,true);
            REQUIRE(!BuiltInFxUserPresetStore::validateSettings(bad.catalogId,bad.settings));
        }
        auto bad=delay();bad.settings.getDynamicObject()->setProperty("timeMs",380.);
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(bad.catalogId,bad.settings));
        bad=delay();bad.settings.getDynamicObject()->setProperty("style",9);
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(bad.catalogId,bad.settings));
        bad=delay();bad.settings.getDynamicObject()->setProperty("echo",std::numeric_limits<double>::quiet_NaN());
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(bad.catalogId,bad.settings));
    }
    for(const auto& invalid:std::array<std::pair<const char*,juce::var>,7>{{
      {"gainDb",juce::var(19.0)},{"ceilingDb",juce::var(1.0)},{"releaseMs",juce::var(19.0)},
      {"style",juce::var(3)},{"autoRelease",juce::var(1)},{"deliveryProfile",juce::var(2)},
      {"bypass",juce::var(true)}}}){
        auto bad=limiter();bad.settings.getDynamicObject()->setProperty(invalid.first,invalid.second);
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(bad.catalogId,bad.settings));
        REQUIRE(store.saveNew(bad).isNotEmpty());
    }
    // Factory and user data must remain conceptually distinct; disk-only
    // user presets cannot silently be replaced by same category/name.
    auto duplicate=comp();
    REQUIRE(store.saveNew(duplicate).isNotEmpty());
    auto renamed=items[0];
    renamed.name="Natural Vocal";
    REQUIRE(store.overwrite(renamed).isEmpty());
    BuiltInFxUserPreset readback;
    REQUIRE(store.read(renamed.catalogId,renamed.id,readback).isEmpty());
    REQUIRE(readback.name=="Natural Vocal");
    REQUIRE(store.rename(renamed.catalogId,renamed.id,"Warm Vocal").isEmpty());
    REQUIRE(store.read(renamed.catalogId,renamed.id,readback).isEmpty());
    REQUIRE(readback.name=="Warm Vocal");
    REQUIRE(store.remove(renamed.catalogId,renamed.id).isEmpty());
    REQUIRE(store.read(renamed.catalogId,renamed.id,readback).isNotEmpty());
    // Exercise an actual overwrite of accepted settings; it must survive a
    // cold store re-open, independent of any mixer channel or session.
    auto tuned=items[2];
    tuned.settings.getDynamicObject()->setProperty("wet",0.83);
    REQUIRE(store.overwrite(tuned).isEmpty());
    BuiltInFxUserPreset coldTuned;
    REQUIRE(BuiltInFxUserPresetStore(testRoot).read(
        tuned.catalogId,tuned.id,coldTuned).isEmpty());
    REQUIRE(static_cast<double>(
        coldTuned.settings.getProperty("wet",{}))==0.83);
    // A new preset may not fake a factory or malformed unique identity.
    auto preassigned=comp();
    preassigned.id="../../unsafe";
    REQUIRE(store.saveNew(preassigned).isEmpty());
    REQUIRE(BuiltInFxUserPresetStore::safeId(preassigned.id));
    REQUIRE(store.remove(preassigned.catalogId,preassigned.id).isEmpty());
    // Nonportable channel routing, malformed/hostile values, unknown version
    // and cross-catalog data must all fail without damaging another preset.
    auto bad=harmony();
    bad.settings.getDynamicObject()->setProperty("guideChannelId","123456");
    REQUIRE(!BuiltInFxUserPresetStore::validateSettings(bad.catalogId,bad.settings));
    REQUIRE(store.saveNew(bad).isNotEmpty());
    bad=harmony();bad.settings.getDynamicObject()->setProperty("voices",7);
    REQUIRE(store.saveNew(bad).isNotEmpty());
    bad=throwSettings();bad.settings.getDynamicObject()->setProperty("bpm",-1);
    REQUIRE(store.saveNew(bad).isNotEmpty());
    bad=eq();bad.settings.getDynamicObject()->setProperty("liveInput",2);
    REQUIRE(store.saveNew(bad).isNotEmpty());
    for(const auto& invalid:std::array<std::pair<const char*,juce::var>,7>{{
        {"mode",juce::var("NoiseOnly")},{"cleanDb",juce::var(24.1)},
        {"silenceDb",juce::var(-1)},{"musicProtect",juce::var("1")},
        {"enabled",juce::var(1)},{"profile",juce::var(true)},
        {"deviceEpoch",juce::var("12")}}}) {
        auto rejected=antiNoiz();
        rejected.settings.getDynamicObject()->setProperty(invalid.first,invalid.second);
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(rejected.catalogId,rejected.settings));
        REQUIRE(store.saveNew(rejected).isNotEmpty());
    }
    {
        using Codec=armix::builtin_fx::AntiNoizPortableSettings;
        Codec::Core::Settings s;s.cleanDb=40;s.spectralManual=true;s.manual.enabled=true;
        s.manual.smartVoice=true;s.manual.gate=true;s.manual.rangeDb=96;s.artifactControl=.72f;
        const auto full=Codec::settings(s);
        for(int count:{18,21,24}){
            auto item=antiNoiz();item.name="Pro schema "+juce::String(count);
            item.settings=Codec::settings(s);
            auto* o=item.settings.getDynamicObject();
            if(count<24)for(const char* k:{"smartVoice","smartMarginDb","smartMaxLiftDb"})o->removeProperty(k);
            if(count<21)for(const char* k:{"spectralEnabled","artifactControl","vocalProtection"})o->removeProperty(k);
            REQUIRE(store.saveNew(item).isEmpty());
            BuiltInFxUserPreset cold;
            REQUIRE(BuiltInFxUserPresetStore(testRoot).read(item.catalogId,item.id,cold).isEmpty());
            Codec::Core::Settings decoded;
            REQUIRE(Codec::parseSettings(cold.settings,decoded)&&decoded.cleanDb==40&&decoded.manual.rangeDb==96);
            REQUIRE(decoded.manual.smartVoice==(count==24));
            REQUIRE(decoded.artifactControl==(count>=21?.72f:.5f));
            REQUIRE(store.remove(item.catalogId,item.id).isEmpty());
        }
        for(const char* k:{"profile","audition","sidechainReference","deviceEpoch","sourceRole"}){
            auto bad=Codec::settings(s);bad.getDynamicObject()->setProperty(k,true);
            REQUIRE(!BuiltInFxUserPresetStore::validateSettings("armix.builtin.anti-noiz.v1",bad));
        }
        auto invalid=Codec::settings(s);invalid.getDynamicObject()->setProperty("smartMarginDb",19);
        REQUIRE(!Codec::parseSettings(invalid,s)&&s.manual.smartVoice&&s.cleanDb==40);
        for(const char* key:{"mode","thresholdDb","artifactControl","smartVoice"}){
            auto missing=Codec::settings(s);missing.getDynamicObject()->removeProperty(key);
            REQUIRE(!Codec::parseSettings(missing,s));
        }
        REQUIRE(BuiltInFxUserPresetStore::validateSettings("armix.builtin.anti-noiz.v1",full));
    }
    auto album=reverb();album.settings.getDynamicObject()->setProperty("voicing",1);
    REQUIRE(BuiltInFxUserPresetStore::validateSettings(album.catalogId,album.settings));
    album.settings.getDynamicObject()->setProperty("voicing",2);
    REQUIRE(BuiltInFxUserPresetStore::validateSettings(album.catalogId,album.settings));
    album.settings.getDynamicObject()->setProperty("voicing",3);
    REQUIRE(BuiltInFxUserPresetStore::validateSettings(album.catalogId,album.settings));
    album.settings.getDynamicObject()->setProperty("voicing",4);
    REQUIRE(BuiltInFxUserPresetStore::validateSettings(album.catalogId,album.settings));
    album.settings.getDynamicObject()->setProperty("voicing",5);
    REQUIRE(BuiltInFxUserPresetStore::validateSettings(album.catalogId,album.settings));
    album.settings.getDynamicObject()->setProperty("voicing",6);
    REQUIRE(BuiltInFxUserPresetStore::validateSettings(album.catalogId,album.settings));
    album.settings.getDynamicObject()->setProperty("voicing",7);
    REQUIRE(BuiltInFxUserPresetStore::validateSettings(album.catalogId,album.settings));
    album.settings.getDynamicObject()->setProperty("voicing",8);
    REQUIRE(BuiltInFxUserPresetStore::validateSettings(album.catalogId,album.settings));
    album.settings.getDynamicObject()->setProperty("voicing",9);
    REQUIRE(BuiltInFxUserPresetStore::validateSettings(album.catalogId,album.settings));
    album.settings.getDynamicObject()->setProperty("voicing",10);
    REQUIRE(!BuiltInFxUserPresetStore::validateSettings(album.catalogId,album.settings));
    // Cold disk roundtrip: preserve all ten versioned musical identities.
    // The old file has no field (original), explicit 1 is historical Album,
    // 2 is Signature, and 3 is Vocal Anchor. Readback uses the same store as live/detached editor.
    for(int profile:{0,1,2,3,4,5,6,7,8,9}) {
        auto saved=reverb();
        saved.name="Versioned Reverb "+juce::String(profile);
        if(profile!=0)saved.settings.getDynamicObject()->setProperty("voicing",profile);
        REQUIRE(store.saveNew(saved).isEmpty());
        BuiltInFxUserPreset restored;
        REQUIRE(BuiltInFxUserPresetStore(testRoot).read(saved.catalogId,saved.id,restored).isEmpty());
        REQUIRE(static_cast<int>(restored.settings.getProperty("voicing",0))==profile);
        REQUIRE(juce::JSON::toString(restored.settings,false)==juce::JSON::toString(saved.settings,false));
        REQUIRE(store.remove(saved.catalogId,saved.id).isEmpty());
    }
    for(const auto& invalid:std::array<juce::var,4>{juce::var(-1),juce::var(10),juce::var("2"),juce::var(1.5)}) {
        auto badProfile=reverb();
        badProfile.settings.getDynamicObject()->setProperty("voicing",invalid);
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(badProfile.catalogId,badProfile.settings));
        REQUIRE(store.saveNew(badProfile).isNotEmpty());
    }
    auto karaoke=reverb();
    karaoke.catalogId="armix.builtin.alosis-reverb.v2";
    karaoke.settings.getDynamicObject()->setProperty("voicing",10);
    karaoke.settings.getDynamicObject()->setProperty("karaoke",true);
    juce::var sculpt(juce::Array<juce::var>{});
    arverb::AlosisSculpt karaokeTone;
    karaokeTone.values[arverb::AlosisSculpt::air]=4.f;
    for(float x:karaokeTone.values)sculpt.append(static_cast<double>(x));
    karaoke.settings.getDynamicObject()->setProperty("sculpt",sculpt);
    REQUIRE(BuiltInFxUserPresetStore::validateSettings(karaoke.catalogId,karaoke.settings));
    REQUIRE(!BuiltInFxUserPresetStore::validateSettings("armix.builtin.vocal-reverb.v1",karaoke.settings));
    karaoke.settings.getDynamicObject()->setProperty("karaoke",1);
    REQUIRE(!BuiltInFxUserPresetStore::validateSettings(karaoke.catalogId,karaoke.settings));
    karaoke.settings.getDynamicObject()->setProperty("karaoke",true);
    sculpt.getArray()->set(1,400.0);
    REQUIRE(!BuiltInFxUserPresetStore::validateSettings(karaoke.catalogId,karaoke.settings));

    auto badReverb=reverb();
    badReverb.settings.getProperty("values",{}).getArray()->set(0,1.5);
    REQUIRE(!BuiltInFxUserPresetStore::validateSettings(badReverb.catalogId,badReverb.settings));
    badReverb=reverb();badReverb.settings.getProperty("values",{}).getArray()->removeLast();
    REQUIRE(!BuiltInFxUserPresetStore::validateSettings(badReverb.catalogId,badReverb.settings));
    badReverb=reverb();badReverb.settings.getDynamicObject()->setProperty("algorithm",4);
    REQUIRE(!BuiltInFxUserPresetStore::validateSettings(badReverb.catalogId,badReverb.settings));
    // 31-band portable schema: exact width, strict bounds, no hidden gain,
    // no NaN and no cross-effect injection. File remains persistent after
    // a cold library reopen and has the shared checksummed .armixfx schema.
    {
        auto good=graphicEq31();
        REQUIRE(BuiltInFxUserPresetStore::validateSettings(good.catalogId,good.settings));
        REQUIRE(static_cast<double>(
            good.settings.getProperty("levelDb",{}))==-4.5);
        // Old band-only presets remain valid; loaded at unity (0 dB).
        auto legacy=graphicEq31();
        legacy.settings.getDynamicObject()->removeProperty("levelDb");
        REQUIRE(BuiltInFxUserPresetStore::validateSettings(
            legacy.catalogId,legacy.settings));
        auto invalidLevel=graphicEq31();
        invalidLevel.settings.getDynamicObject()->setProperty("levelDb",6.1);
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(
            invalidLevel.catalogId,invalidLevel.settings));
        invalidLevel.settings.getDynamicObject()->setProperty(
            "levelDb",std::numeric_limits<double>::quiet_NaN());
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(
            invalidLevel.catalogId,invalidLevel.settings));
        auto wrongCount=graphicEq31();
        wrongCount.settings.getProperty("bands",{}).getArray()->removeLast();
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(
            wrongCount.catalogId,wrongCount.settings));
        auto over=graphicEq31();
        over.settings.getProperty("bands",{}).getArray()->set(0,12.1);
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(over.catalogId,over.settings));
        auto nan=graphicEq31();
        nan.settings.getProperty("bands",{}).getArray()->set(
            0,std::numeric_limits<double>::quiet_NaN());
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(nan.catalogId,nan.settings));
        auto injection=graphicEq31();
        injection.settings.getDynamicObject()->setProperty("outputDb",5.0);
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(
            injection.catalogId,injection.settings));
        auto presetOnDisk=items[4];
        REQUIRE(BuiltInFxUserPresetStore(testRoot).read(
            presetOnDisk.catalogId,presetOnDisk.id,readback).isEmpty());
        REQUIRE(readback.settings.getProperty("bands",{}).getArray()->size()==31);
        REQUIRE(static_cast<double>(
            readback.settings.getProperty("levelDb",{}))==-4.5);
    }
    {
        auto good=deEzzer();
        REQUIRE(BuiltInFxUserPresetStore::validateSettings(good.catalogId,good.settings));
        for(const auto* forbidden:{"enabled","audition","channelId","gainReductionDb"}){
            auto bad=deEzzer();bad.settings.getDynamicObject()->setProperty(forbidden,true);
            REQUIRE(!BuiltInFxUserPresetStore::validateSettings(bad.catalogId,bad.settings));
        }
        auto bad=deEzzer();bad.settings.getDynamicObject()->setProperty("amount",1.1);
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(bad.catalogId,bad.settings));
        bad=deEzzer();bad.settings.getDynamicObject()->setProperty("sensitivity",std::numeric_limits<double>::quiet_NaN());
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(bad.catalogId,bad.settings));
        bad=deEzzer();bad.settings.getDynamicObject()->setProperty("mode","Music");
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(bad.catalogId,bad.settings));
        bad=deEzzer();bad.settings.getDynamicObject()->removeProperty("shape");
        REQUIRE(!BuiltInFxUserPresetStore::validateSettings(bad.catalogId,bad.settings));
    }
    REQUIRE(BuiltInFxUserPresetStore::safeId(
        "12345678-1234-AbCd-ABCD-0123456789Ab"));
    REQUIRE(!BuiltInFxUserPresetStore::safeId(
        "12345678-1234-AbCd-GBCD-0123456789Ab"));
    REQUIRE(!BuiltInFxUserPresetStore::safeId(
        "12345678-1234-AbCd-ABCD-0123456789A/"));
    REQUIRE(!BuiltInFxUserPresetStore::safeId("../outside"));
    REQUIRE(!BuiltInFxUserPresetStore::safeText("../outside",80));
    REQUIRE(!BuiltInFxUserPresetStore::safeText("bad/name",80));
    REQUIRE(!BuiltInFxUserPresetStore::safeText("hi\nthere",80));
    REQUIRE(!BuiltInFxUserPresetStore::validateSettings(
            "vendor.external.plugin",comp().settings));
    // Checksum or schema corruption must not be advertised as a valid sound.
    const auto& saved=items[1];
    const auto path=testRoot.getChildFile("BuiltInFxPresets")
        .getChildFile("harmonice").getChildFile(saved.id+".armixfx");
    REQUIRE(path.existsAsFile());
    auto tampered=juce::JSON::parse(path.loadFileAsString());
    REQUIRE(tampered.isObject());
    tampered.getDynamicObject()->setProperty("sha256","deadbeef");
    REQUIRE(path.replaceWithText(juce::JSON::toString(tampered,false)));
    REQUIRE(store.read(saved.catalogId,saved.id,readback).isNotEmpty());
    REQUIRE(store.enumerate(saved.catalogId).empty());
    // Corruption must not bypass either quota or name collision checks.
    // This exercise is required in Release; no side-effecting assert().
    const auto compDir=testRoot.getChildFile("BuiltInFxPresets")
        .getChildFile("compressor");
    const auto corrupt=compDir.getChildFile(
        "22222222-2222-2222-2222-222222222222.armixfx");
    REQUIRE(corrupt.replaceWithText("{bad json"));
    auto otherwiseValid=comp();
    otherwiseValid.name="Safe New";
    REQUIRE(store.saveNew(otherwiseValid).isNotEmpty());
    REQUIRE(otherwiseValid.id.isEmpty());
    REQUIRE(corrupt.deleteFile());
    // Empty/stale data from another catalogue must not become a mixer preset.
    REQUIRE(store.enumerate(comp().catalogId).empty());
    std::cout<<"Shared per-built-in FX preset store: EQ/GEQ31/Comp/Harmony/Throw "
             <<"native typed disk roundtrip, corruption and rollback PASS\n";
    return 0;
  } catch (const std::exception& e) {
    std::cerr<<"PRESET_CTEST_REJECTED: "<<e.what()<<'\n';
    return 1;
  } catch (...) {
    std::cerr<<"PRESET_CTEST_REJECTED: unknown error"<<'\n';
    return 2;
  }
}
