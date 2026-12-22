// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "SmartState.h"
#include "SessionProfile.h"
#include "MeterMailbox.h"
#include "dsp/Engine.h"
#include "NativeMusicSourceAnalyzer.h"
#include <atomic>
#include <charconv>
#include <limits>

namespace rappson {
// Internal mixer transport, not a VST3 wrapper. Manual values are owned by
// the CONTROL/message thread; one coherent publication feeds the AUDIO owner.
// The detector never changes saved parameters. Guide state is not a preset.
struct NativeGuideReadback {
    int key=-1,scale=-1,chord=-1,quality=-1;
    bool following=false;
    unsigned noteMask=0;
    static NativeGuideReadback decode(unsigned v) noexcept {
        return {int(v&15u)-1,int((v>>4)&3u)-1,int((v>>6)&15u)-1,int((v>>10)&3u)-1,(v&(1u<<12))!=0,(v>>13)&0xfffu};
    }
    unsigned encode() const noexcept {
        return unsigned(key+1)|(unsigned(scale+1)<<4)|(unsigned(chord+1)<<6)|(unsigned(quality+1)<<10)|(following?1u<<12:0u)|((noteMask&0xfffu)<<13);
    }
};
// Preserve all scale tones (including passing notes). A confident borrowed
// chord may admit its own notes; it never replaces the scale with a triad.
inline unsigned musicCorrectionMask(armix::harmony::MusicKeyEstimate key,
                                    armix::harmony::MusicChordEstimate chord) noexcept {
    if(!key.valid())return 0;
    auto mask=scaleMask(unsigned(key.key),unsigned(key.scale));
    if(chord.valid()&&std::isfinite(chord.confidence)&&chord.confidence>=.10f){
        const unsigned root=static_cast<unsigned>(chord.root);
        const auto add=[&](unsigned offset){mask|=1u<<((root+offset)%12u);};
        add(0);add(chord.quality==0?4:3);add(7);
        if(chord.seventh==10||chord.seventh==11)add(static_cast<unsigned>(chord.seventh));
    }
    return mask;
}
class NativeSmartPort final:public ParameterPort {
public:
    NativeSmartPort(){publish();}
    float read(Param p)const noexcept override{return manual_[index(p)];}
    bool canRestore()const noexcept override{return true;}
    void write(Param p,float v)override {
        if(!smartParameter(p)||p==Param::bypass)return; // rack owns bypass
        auto next=manual_;v=sanitize(p,v);next[index(p)]=v;
        auto source=source_;
        if(p==Param::key||p==Param::scale){
            const auto mask=scaleMask(unsigned(next[index(Param::key)]),unsigned(next[index(Param::scale)]));
            for(unsigned i=0;i<12;++i)next[index(offset(Param::note0,i))]=float((mask>>i)&1u);
            source=0;
        }else if(index(p)>=index(Param::note0)&&index(p)<=index(Param::note11))source=0;
        if(validSmartSnapshot(next)&&(next!=manual_||source!=source_)){manual_=next;source_=source;publish();}
    }
    bool restore(const Snapshot& next)override{return restoreManual(next,0);}
    bool restoreManual(const Snapshot& next,std::uint64_t source){
        if(!validSmartSnapshot(next)||next[index(Param::bypass)]!=0.f)return false;
        if(next!=manual_||source!=source_){manual_=next;source_=source;publish();}
        return true;
    }
    void setSource(std::uint64_t source){if(source_!=source){source_=source;publish();}}
    std::uint64_t source()const noexcept{return source_;}
    std::uint64_t requestedSource()const noexcept{return publishedSource_.load();}
    std::uint64_t revision()const noexcept{return revision_.load();}
    // Single bounded attempt; overlapping UI transaction leaves the previous
    // admitted snapshot intact. No non-atomic payload is read by audio.
    bool take(Snapshot& dst,std::uint64_t& source,std::uint64_t& seen)const noexcept {
        const auto before=revision_.load();if((before&1u)||before==seen)return false;
        Snapshot next{};for(unsigned i=0;i<next.size();++i)next[i]=words_[i].load();
        const auto id=publishedSource_.load();
        if(revision_.load()!=before)return false;
        dst=next;source=id;seen=before;return true;
    }
    std::string encode()const {
        return "RAPPSON_NATIVE_1\nsource="+std::to_string(source_)+"\n"+encodeSmartSession(manual_,1);
    }
    bool decode(std::string_view text){
        constexpr std::string_view prefix="RAPPSON_NATIVE_1\nsource=";
        if(text.size()>16384||!text.starts_with(prefix))return false;
        text.remove_prefix(prefix.size());const auto nl=text.find('\n');if(nl==std::string_view::npos||nl==0)return false;
        std::uint64_t source=0;const auto end=text.data()+nl;
        const auto parsed=std::from_chars(text.data(),end,source);
        if(parsed.ec!=std::errc{}||parsed.ptr!=end)return false;
        Snapshot next{};unsigned profile=0;
        if(!decodeSmartSession(text.substr(nl+1),next,profile)||profile!=1)return false;
        return restoreManual(next,source);
    }
private:
    static_assert(std::atomic<float>::is_always_lock_free&&std::atomic<std::uint64_t>::is_always_lock_free);
    void publish()noexcept {
        revision_.fetch_add(1);
        for(unsigned i=0;i<manual_.size();++i)words_[i].store(manual_[i]);
        publishedSource_.store(source_);revision_.fetch_add(1);
    }
    Snapshot manual_=smartDefaults();std::uint64_t source_=0;
    std::array<std::atomic<float>,index(Param::count)> words_{};
    std::atomic<std::uint64_t> revision_{0},publishedSource_{0};
};
class NativeSmartCore final {
public:
    NativeSmartPort port;
    MeterMailbox meters;
    ProfileSelection profile{1};
    bool prepare(double rate) {
        ready_=false;
        if(!engine_.prepare(rate,dsp::Engine::LatencyMode::balanced32,dsp::Engine::QualityMode::advanced))return false;
        engine_.setNaturalTransitionSmoothing(true);
        timeout_=static_cast<unsigned>(rate*.25);keyTimeout_=static_cast<unsigned>(rate*.65);chordTimeout_=static_cast<unsigned>(rate*.10);cadence_.prepare(rate);seen_=0;source_=0;forget();
        accepted_.store(0);appliedRevision_=0;appliedKey_=-2;appliedMask_=0;appliedValid_=false;lastGuide_=0;guide_.store(0);key_={};chord_={};ready_=true;profile.applied(1);consume();meters.publish({});return true;
    }
    void release()noexcept {ready_=false;profile.inactive();meters.publish({});}
    bool ready()const noexcept{return ready_;}
    int latency()const noexcept{return ready_?int(engine_.latencySamples()):0;}
    bool quiescent()const noexcept{return ready_&&port.revision()==accepted_.load();}
    std::uint64_t musicSourceChannel()const noexcept{return port.requestedSource();}
    NativeGuideReadback guideReadback()const noexcept{return NativeGuideReadback::decode(guide_.load());}
    void consume()noexcept {
        if(!ready_)return;
        std::uint64_t selected=source_;
        if(port.take(manual_,selected,seen_)&&selected!=source_){
            source_=selected;forget();
        }
        const bool fresh=received_&&age_<timeout_;
        const bool follow=source_&&fresh&&keyAge_<keyTimeout_&&key_.valid();
        // -2 is listening/uncertain with correction suspended, not Manual.
        const int effectiveKey=follow?key_.key+12*key_.scale:source_?-2:-1;
        const auto trustedChord=chordAge_<chordTimeout_?chord_:armix::harmony::MusicChordEstimate{};
        const unsigned mask=follow?musicCorrectionMask(key_,trustedChord):0;
        if(!appliedValid_||seen_!=appliedRevision_||effectiveKey!=appliedKey_||mask!=appliedMask_){
            auto effective=manual_;
            if(follow){
                effective[index(Param::key)]=float(key_.key);effective[index(Param::scale)]=float(key_.scale);
                for(unsigned i=0;i<12;++i)effective[index(offset(Param::note0,i))]=float((mask>>i)&1u);
            }else if(source_){
                // Keep the vocal and its existing PDC, but do not tune it
                // to unrelated saved/manual notes when Auto has no key.
                effective[index(Param::tune)]=0.f;
            }
            if(!appliedValid_||effective!=applied_){
                if(!engine_.trySetParameters(effective))return;
                applied_=effective;appliedValid_=true;
            }
            appliedKey_=effectiveKey;appliedMask_=mask;appliedRevision_=seen_;accepted_.store(seen_);
        }
        const NativeGuideReadback readback{follow?key_.key:-1,follow?key_.scale:-1,
            fresh&&trustedChord.valid()?trustedChord.root:-1,fresh&&trustedChord.valid()?trustedChord.quality:-1,follow,mask};
        const auto packet=readback.encode();if(packet!=lastGuide_){lastGuide_=packet;guide_.store(packet);}
    }
    // AUDIO-only freshness: a source can reset if all subscribers lost continuity.
    bool freshGuide(std::uint64_t source)const noexcept{
        return ready_&&source&&source_==source&&received_&&age_<timeout_;
    }
    void observeEstimate(std::uint64_t source,armix::harmony::MusicKeyEstimate key,
                         armix::harmony::MusicChordEstimate chord)noexcept{
        if(!ready_)return;
        consume();
        if(!source_||source!=source_)return;
        if(key.valid()&&std::isfinite(key.confidence)&&key.confidence>=.045f){
            if(!key_.valid()||key.key!=key_.key||key.scale!=key_.scale){chord_={};chordAge_=chordTimeout_;}
            key_=key;keyAge_=0;
        }
        // A chord below the mask admission threshold is missing evidence.
        // Keep the previous accepted chord for two short detector periods;
        // a confidently detected new chord still replaces it immediately.
        if(chord.valid()&&std::isfinite(chord.confidence)&&chord.confidence>=.10f){chord_=chord;chordAge_=0;}
        age_=0;received_=true;
    }
    void render(float* l,float* r,int n,bool hostBypassed=false)noexcept {
        if(!ready_||!l||n<=0)return;
        if(received_&&age_>=timeout_)forget();
        consume();
        // Saturating sample age avoids overflow during long unattended shows.
        if(received_)age_+=std::min(unsigned(n),timeout_-age_);
        keyAge_+=std::min(unsigned(n),keyTimeout_-keyAge_);
        chordAge_+=std::min(unsigned(n),chordTimeout_-chordAge_);
        int at=0;
        while(at<n){
            const int count=cadence_.span(n-at);
            engine_.processPrepared(l+at,r?r+at:nullptr,count);at+=count;
            if(cadence_.advance(count)){
                const auto& t=engine_.telemetry();
                const bool enabled=!hostBypassed&&applied_[index(Param::tune)]>.5f&&applied_[index(Param::mix)]>.01f;
                meters.publish({t.inputHz,t.correctionCents,t.inputPeak,t.outputPeak,t.targetNote,t.motionStep,t.voiced,t.limited,true,enabled});
            }
        }
    }
private:
    void forget()noexcept {key_={};chord_={};received_=false;age_=timeout_;keyAge_=keyTimeout_;chordAge_=chordTimeout_;}
    dsp::M7BFocusedEngine engine_{};
    armix::harmony::MusicKeyEstimate key_{};
    armix::harmony::MusicChordEstimate chord_{};
    Snapshot manual_=smartDefaults(),applied_{};
    MeterCadence cadence_;
    std::atomic<std::uint64_t> accepted_{0};
    std::atomic<unsigned> guide_{0};
    std::uint64_t seen_=0,source_=0,appliedRevision_=0;
    int appliedKey_=-1;
    unsigned age_=0,timeout_=1,keyAge_=0,keyTimeout_=1,chordAge_=0,chordTimeout_=1,lastGuide_=0,appliedMask_=0;
    bool ready_=false,appliedValid_=false,received_=false;
};
}

