// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LiveAudioEngine.h"
#include "NativeSoundPadBank.h"
#include "NativeSoundPadStarterPack.h"
#include "NativeSoundPadStreamReader.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <future>
#include <optional>
#include <chrono>
#include <cmath>
#include <array>

namespace armix::soundpad {
// One worker result at a time. Reserve final PCM from the existing 96 MiB
// bank budget before decoding; the separate 32 MiB covers decoder scratch.
// No file IO, allocation or resampling in the callback.
class NativeSoundPadController final {
public:
    using Runtime=LiveAudioEngine::SoundPadRuntime;
    static constexpr auto padCount=Runtime::padCount;
    explicit NativeSoundPadController(LiveAudioEngine& engine,juce::File bank)
        : engine_(engine),bank_(std::move(bank)) {}
    void restore() {
        if(!bank_.existsAsFile())return;
        if(bank_.getSize()>BankCodec::maxBytes){error_="SoundPad bank too large; original preserved";writable_=false;return;}
        BankCodec::Bank decoded;
        const auto journal=juce::JSON::parse(bank_.loadFileAsString());
        if(!BankCodec::decode(journal,decoded)){
            error_="Invalid SoundPad bank; original preserved";writable_=false;return;
        }
        const auto owner=journal.getProperty("sessionId","");
        if(owner.isString()&&owner.toString().length()<=64)bankOwner_=owner.toString();
        installMetadata(decoded);hasLocalBank_=true;changed();
    }
    juce::var captureBank() const {
        // Shared immutable metadata, rebuilt only on bank edits, not on
        // meter/active state, callback status or periodic session capture.
        if(cachedBank_.isVoid()){
            BankCodec::Bank bank{};
            for(std::size_t i=0;i<padCount;++i)bank[i]=pads_[i];
            cachedBank_=BankCodec::encode(bank);
        }
        return cachedBank_;
    }
    std::uint64_t bankRevision() const noexcept {return bankRevision_;}
    // Explicit successful Open/Show only. Legacy sessions keep the local
    // bank but never continue old voices. Retire old PCM at the AUDIO epoch,
    // not with twenty queue commands; pending worker results are discarded.
    void bindBankOwner(const juce::String& id){
        if(id.isNotEmpty()&&id.length()<=64&&bankOwner_!=id){bankOwner_=id;dirty();}
    }
    void recallBank(const juce::var& value,const juce::String& id){
        if(value.isVoid()){
            engine_.soundPadStopAll();++bankRevision_;
            if(preparing()&&pads_[jobPad_].preparedEpoch!=engine_.soundPadEpoch())pads_[jobPad_].attemptedEpoch=0;
            bindBankOwner(id);changed();return;
        }
        BankCodec::Bank decoded;
        if(!BankCodec::decode(value,decoded)){setError("Invalid SoundPad session bank");return;}
        engine_.soundPadInvalidateBank();++bankRevision_;
        installMetadata(decoded);status_={};bankOwner_=id;setError({});dirty();
    }
    // Crash recovery: only the same-session local journal can supersede
    // checkpoint bank metadata. An old untagged journal is legacy-compatible.
    void recoverBank(const juce::var& value,const juce::String& id){
        if(!value.isVoid()&&BankCodec::preferCheckpoint(hasLocalBank_,bankOwner_,id))recallBank(value,id);
        else if(hasLocalBank_)bindBankOwner(id);
    }
    bool load(std::size_t pad,const juce::File& file) {
        if(pad>=padCount||file==juce::File{}||file.getFullPathName().length()>4096)return false;
        if(preparing()){setError("Another sample is preparing");return false;}
        if(!start(pad,file,true)){setError("Unable to prepare sample");return false;}
        return true;
    }
    bool starterSlotCapacity()const noexcept{
        int n=0;
        for(int i=0;i<StarterPack::firstPagePads;++i)if(StarterPack::pristine(pads_[i]))++n;
        return n>=int(StarterPack::entries.size());
    }
    bool installStarterPack(const StarterPack::Samples& samples,std::uint64_t expectedBank){
        if(!writable_||preparing()||expectedBank!=bankRevision_||!starterSlotCapacity())return false;
        // Exact pack files may already be assigned on any page. Do not clone
        // them or replace authored settings, even after retry or Show recall.
        for(const auto& pad:pads_)for(const auto& sample:samples)
            if(pad.file==sample.file)return false;
        std::size_t n=0;
        for(int i=0;i<StarterPack::firstPagePads&&n<samples.size();++i)if(StarterPack::pristine(pads_[i])){
            pads_[i]=Pad{};
            static_cast<BankPad&>(pads_[i])=samples[n++];
        }
        dirty(); // one metadata commit; ordinary worker queues PCM when the device is live
        return true;
    }
    int starterPackReadyCount(const juce::File& folder)const{
        int n=0;
        for(const auto& effect:StarterPack::entries){
            const auto file=folder.getChildFile(effect.file);
            for(std::size_t i=0;i<padCount;++i)if(pads_[i].file==file&&ready(i)){++n;break;}
        }
        return n;
    }
    bool sampleLoadReady() const noexcept {return !preparing();}
    std::uint64_t padGeneration(std::size_t pad) const noexcept {
        return pad<padCount?pads_[pad].generation:0;
    }
    bool midiPadReady(std::size_t i)const noexcept{return i<padCount&&ready(i);}
    juce::var hotkeyTriggerRequest(int pad,std::uint64_t requestSerial) const {
        if(pad<0||static_cast<std::size_t>(pad)>=padCount||!ready(static_cast<std::size_t>(pad)))return {};
        auto request=std::make_unique<juce::DynamicObject>();
        request->setProperty("pad",pad);
        request->setProperty("requestId","soundpad-trigger-hotkey-"+decimal(requestSerial));
        request->setProperty("epoch",decimal(engine_.soundPadEpoch()));
        request->setProperty("generation",decimal(pads_[static_cast<std::size_t>(pad)].generation));
        return juce::var(request.release());
    }
    bool validTriggerRequest(const juce::var& request) const {
        const auto pad=request.getProperty("pad",{});
        if(!pad.isInt()||int(pad)<0||int(pad)>=int(padCount))return false;
        const auto i=static_cast<std::size_t>(int(pad));
        return ready(i)&&request.getProperty("epoch","").toString()==decimal(engine_.soundPadEpoch())&&
            request.getProperty("generation","").toString()==decimal(pads_[i].generation);
    }
    bool command(const juce::String& action,const juce::var& request,bool allowTrigger) {
        if(action=="soundPadFader"){
            const auto f=engine_.soundPadFaderState();
            const auto raw=request.getProperty("db",{});
            if(!f.channel||request.getProperty("channel","").toString()!=decimal(f.channel)||
               request.getProperty("deviceEpoch","").toString()!=decimal(f.deviceEpoch)||
               request.getProperty("graphRevision","").toString()!=decimal(f.graphRevision)||
               !(raw.isDouble()||raw.isInt())||
               !engine_.setSoundPadFader(f.channel,f.deviceEpoch,f.graphRevision,static_cast<float>(raw))){
                setError("SoundPad channel changed; retry level");return false;
            }
            setError({});changed();return true;
        }
        if(action=="soundPadSwitch"){
            const auto f=engine_.soundPadFaderState();
            const auto kind=request.getProperty("kind","").toString();
            const auto enabled=request.getProperty("enabled",{});
            if(!f.channel||request.getProperty("channel","").toString()!=decimal(f.channel)||
               request.getProperty("deviceEpoch","").toString()!=decimal(f.deviceEpoch)||
               request.getProperty("graphRevision","").toString()!=decimal(f.graphRevision)||!enabled.isBool()){
                setError("SoundPad channel changed");return false;
            }
            const auto id=armix::mixer::ChannelId{f.channel};
            const bool value=bool(enabled);
            bool ok=false;
            if(kind=="mute"||kind=="solo")
                ok=engine_.setNativeInputMuteSolo(f.deviceEpoch,f.graphRevision,id,
                    kind=="mute"?value:f.mute,kind=="solo"?value:f.solo);
            else if(kind=="pfl"&&f.pflAvailable)
                ok=engine_.selectPfl(f.deviceEpoch,f.graphRevision,id,value);
            if(!ok){setError("SoundPad control unavailable");return false;}
            setError({});changed();return true;
        }
        if(action=="soundPadStopAll"){engine_.soundPadStopAll();return true;}
        const auto raw=request.getProperty("pad",{});
        if(!raw.isInt()||static_cast<int>(raw)<0||static_cast<int>(raw)>=static_cast<int>(padCount)){setError("Invalid pad");return false;}
        const auto i=static_cast<std::size_t>(static_cast<int>(raw));auto& p=pads_[i];
        if(action=="soundPadTrigger"){
            if(!allowTrigger){setError("Output stopped or mixer busy");return false;}
            if(!validTriggerRequest(request)){
                setError("Sample not ready");return false;
            }
            if(!engine_.soundPadCanTrigger()){
                const auto error=engine_.prepareSoundPadRoute();
                if(error.isNotEmpty()){setError(error);return false;}
            }
            const auto r=engine_.soundPadTrigger(i,p.generation,p.gain,p.loop,p.style);
            if(r.result!=Runtime::Result::accepted){
                setError(r.result==Runtime::Result::invalid?"SoundPad stream unavailable; reload sample":"Trigger rejected; retry when ready");return false;
            }
            lastAdmittedSequence_=r.sequence;setError({});return true;
        }
        if(action=="soundPadPlaybackStyle"){
            const auto value=request.getProperty("value",{});
            if(!value.isInt()||!validPlaybackStyle(int(value)))return false;
            const auto next=PlaybackStyle(int(value));
            if(next!=p.style){
                // Keep the live voice running; only the next trigger uses
                // the new style. Never send a synthetic playback request.
                p.style=next;setError({});dirty();
            }
            return true;
        }
        if(action=="soundPadLoop"){
            const auto value=request.getProperty("value",{});
            if(!value.isBool())return false;
            if(p.loop!=bool(value)){
                // Editing mode is never a playback trigger. Stop the old
                // mode in queue order before accepting the new configuration.
                if(engine_.soundPadStop(i).result!=Runtime::Result::accepted){setError("Pad queue busy; retry Loop Play");return false;}
                p.loop=bool(value);setError({});dirty();
            }
            return true;
        }
        if(action=="soundPadStop"){
            if(engine_.soundPadStop(i).result!=Runtime::Result::accepted){setError("Stop queue busy; use Stop All");return false;}
            return true;
        }
        if(action=="soundPadClear"){
            if(preparing()&&jobPad_==i){setError("Sample preparing; retry Clear");return false;}
            if(engine_.soundPadClear(i).result!=Runtime::Result::accepted){setError("Clear queue busy");return false;}
            p=Pad{};dirty();return true;
        }
        if(action=="soundPadRename"){
            const auto v=request.getProperty("value",{});if(!v.isString())return false;
            const auto name=v.toString().trim();if(name.isEmpty()||name.length()>64)return false;
            if(p.label!=name){p.label=name;dirty();}return true;
        }
        if(action=="soundPadIcon"){
            const auto icon=request.getProperty("value","").toString();
            if(!validIcon(icon))return false;
            if(p.icon!=icon){p.icon=icon;dirty();}return true;
        }
        if(action=="soundPadColor"){
            const auto rawColor=request.getProperty("value",{});
            if(!rawColor.isString())return false;
            const auto color=rawColor.toString().toLowerCase();
            if(!validColor(color))return false;
            if(p.color!=color){p.color=color;dirty();}return true;
        }
        if(action=="soundPadGain"){
            const auto rawGain=request.getProperty("value",{});
            if(!(rawGain.isDouble()||rawGain.isInt()))return false;
            const auto gain=static_cast<float>(rawGain);
            if(!std::isfinite(gain)||gain<0.f||gain>maxPadGain)return false;
            if(p.gain!=gain){
                if(engine_.soundPadSetGain(i,gain).result!=Runtime::Result::accepted){
                    setError("Pad level is busy; try again.");return false;
                }
                p.gain=gain;dirty();
            }return true;
        }
        return false;
    }
    // Existing CONTROL timer, no new UI or RT polling timer.
    void service() {
        const auto ep=engine_.soundPadEpoch();
        if(lastEpoch_!=ep){lastEpoch_=ep;changed();}
        if(load_.valid()&&load_.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            try {staged_.emplace(load_.get());}
            catch(...){if(jobBankRevision_==bankRevision_)setError("Sample preparation failed; previous assignment preserved");changed();}
        }
        if(staged_){
            bool complete=true;
            try {
                auto& r=*staged_;auto& p=pads_[jobPad_];
                if(jobBankRevision_!=bankRevision_){} // obsolete session worker result
                else if(r.error.isNotEmpty()){
                    if(!jobManual_){p.loadError=r.error;p.needsFile=r.needsFile;}
                    setError(r.error);
                }
                else if(jobOffline_){
                    // Validated file selected without a live device. Commit only
                    // metadata; prepare the PCM at the eventual device rate.
                    // Never start playback or publish fallback-rate PCM.
                    commitFile(p);p.generation=0;p.preparedEpoch=0;p.attemptedEpoch=0;p.loadError=juce::String{};p.needsFile=false;
                    setError({});
                }
                else if(jobEpoch_!=ep||jobRate_!=engine_.soundPadRate())setError("Audio device changed; sample preserved");
                else {
                    const auto receipt=engine_.soundPadAssign(jobPad_,r.clip,jobEpoch_,jobRate_);
                    if(receipt.result==Runtime::Result::full){
                        // Retry admission of the same validated PCM, not disk decode.
                        complete=false;
                    }else if(receipt.result!=Runtime::Result::accepted)setError("PCM budget or queue rejected sample; previous assignment preserved");
                    else {
                        p.generation=receipt.sequence;p.preparedEpoch=jobEpoch_;p.loadError=juce::String{};p.needsFile=false;
                        if(jobManual_)commitFile(p);
                        setError({});
                    }
                }
            }catch(...){setError("Sample preparation failed; previous assignment preserved");}
            if(complete){staged_.reset();changed();}
        }
        if(!preparing()&&engine_.soundPadRate()>0){
            for(std::size_t i=0;i<padCount;++i){
                auto& p=pads_[i];
                if(p.file!=juce::File{}&&p.preparedEpoch!=ep&&p.attemptedEpoch!=ep){
                    if(start(i,p.file,false))p.attemptedEpoch=jobEpoch_;
                    break;
                }
            }
        }
        Runtime::Status next{};
        if(engine_.soundPadStatus(next)&&(next.epoch!=status_.epoch||next.applied!=status_.applied||
           next.active!=status_.active||next.streamFaults!=status_.streamFaults||next.lastTrigger!=status_.lastTrigger)){
            auto faults=next.streamFaults&~status_.streamFaults;
            for(std::size_t i=0;i<padCount;++i)
                if((next.streamFaults&(1u<<i))&&next.lastTrigger[i]!=status_.lastTrigger[i])faults|=1u<<i;
            if(faults)for(std::size_t i=0;i<padCount;++i)if(faults&(1u<<i)){
                setError("SoundPad "+juce::String(static_cast<int>(i+1))+" disk underrun; voice stopped safely. Retry or reload sample.");break;
            }
            status_=next;engine_.soundPadCollect();changed();
        }
        const auto routed=engine_.soundPadCanTrigger();
        // Trigger admission is not transport intent. A transient routing
        // fence or monitor interruption must not cancel existing samples.
        // Explicit STOP/PANIC and device epochs already fence the runtime.
        if(routed!=routed_){routed_=routed;changed();}
        const auto fader=engine_.soundPadFaderState();
        if(fader_.channel&&fader.channel!=fader_.channel)engine_.soundPadStopAll();
        if(!(fader==fader_)){fader_=fader;changed();}
        serviceSave();
    }
    std::uint64_t revision()const noexcept{return revision_;}
    std::uint64_t lastAdmittedSequence()const noexcept{return lastAdmittedSequence_;}
    const juce::String& lastError()const noexcept{return error_;}
    juce::var snapshot(bool detached)const {
        auto state=std::make_unique<juce::DynamicObject>();
        state->setProperty("revision",decimal(revision_));
        state->setProperty("epoch",decimal(engine_.soundPadEpoch()));
        state->setProperty("applied",decimal(status_.epoch==engine_.soundPadEpoch()?status_.applied:0));
        state->setProperty("routed",routed_);
        state->setProperty("detached",detached);
        state->setProperty("error",error_);
        const auto f=engine_.soundPadFaderState();auto level=std::make_unique<juce::DynamicObject>();
        level->setProperty("channel",decimal(f.channel));level->setProperty("deviceEpoch",decimal(f.deviceEpoch));
        level->setProperty("graphRevision",decimal(f.graphRevision));
        level->setProperty("db",static_cast<double>(juce::jlimit(-60.f,10.f,juce::Decibels::gainToDecibels(f.gain,-60.f))));
        level->setProperty("meterValid",f.meterValid);
        level->setProperty("peakL",static_cast<double>(f.peakL));
        level->setProperty("peakR",static_cast<double>(f.peakR));
        level->setProperty("mute",f.mute);level->setProperty("solo",f.solo);
        level->setProperty("pflAvailable",f.pflAvailable);
        level->setProperty("pflApplied",f.pflApplied);
        level->setProperty("pflSettled",f.pflSettled);
        level->setProperty("pflRequested",f.pflRequested);
        state->setProperty("fader",juce::var(level.release()));
        juce::Array<juce::var> rows;
        for(std::size_t i=0;i<padCount;++i){
            const auto& p=pads_[i];auto row=std::make_unique<juce::DynamicObject>();
            row->setProperty("id",static_cast<int>(i));
            row->setProperty("label",p.label.isEmpty()?"Pad "+juce::String(static_cast<int>(i+1)):p.label);
            row->setProperty("icon",p.icon);
            row->setProperty("color",p.color);
            row->setProperty("gain",static_cast<double>(p.gain));
            row->setProperty("loop",p.loop);
            row->setProperty("playbackStyle",int(p.style));
            row->setProperty("loaded",p.file!=juce::File{});
            row->setProperty("ready",ready(i));
            row->setProperty("loadError",p.loadError);
            row->setProperty("needsFile",p.needsFile);
            row->setProperty("loading",preparing()&&jobBankRevision_==bankRevision_&&jobPad_==i);
            row->setProperty("active",status_.epoch==engine_.soundPadEpoch()&&(status_.active&(1u<<i))!=0);
            row->setProperty("generation",decimal(p.generation));
            row->setProperty("lastTrigger",decimal(status_.lastTrigger[i]));
            rows.add(juce::var(row.release()));
        }
        state->setProperty("pads",juce::var(rows));return juce::var(state.release());
    }
    void finish() {
        // Shutdown only: finish small atomic bank metadata, never on pad hit.
        if(save_.valid()){try{save_.get();}catch(...){}}
        if(dirty_&&writable_){try{(void)saveBank(bank_,encode());}catch(...){}}
    }
private:
    struct Pad : BankPad {
        std::uint64_t generation=0,preparedEpoch=0,attemptedEpoch=0;
        juce::String loadError;
        bool needsFile=false;
    };
    struct Loaded {Runtime::ValidatedClip clip;juce::String error;bool needsFile=false;};
    static juce::String decimal(std::uint64_t v){return juce::String(std::to_string(v));}
    static bool validIcon(const juce::String& s){return BankCodec::validIcon(s);}
    static bool validColor(const juce::String& s){return BankCodec::validColor(s);}
    void installMetadata(const BankCodec::Bank& bank){
        cachedBank_=juce::var{};
        for(std::size_t i=0;i<padCount;++i){
            pads_[i]=Pad{};static_cast<BankPad&>(pads_[i])=bank[i];
        }
    }
    void commitFile(Pad& p){
        // Keep an operator-authored caption when replacing media; only an
        // automatically derived filename follows the replacement.
        if(p.label.isEmpty()||(p.file!=juce::File{}&&p.label==p.file.getFileNameWithoutExtension().substring(0,64)))
            p.label=jobFile_.getFileNameWithoutExtension().substring(0,64);
        p.file=jobFile_;dirty();
    }
    void changed() noexcept {++revision_;}
    void setError(const juce::String& s){if(error_!=s){error_=s;changed();}}
    void dirty(){cachedBank_=juce::var{};hasLocalBank_=true;dirty_=true;dirtyAt_=std::chrono::steady_clock::now();changed();}
    bool ready(std::size_t i)const noexcept{
        const auto& p=pads_[i];
        return p.generation&&p.preparedEpoch==engine_.soundPadEpoch()&&
            status_.epoch==p.preparedEpoch&&status_.applied>=p.generation;
    }
    bool preparing()const noexcept{return load_.valid()||staged_.has_value();}
    bool start(std::size_t pad,const juce::File& file,bool manual){
        const auto epoch=engine_.soundPadEpoch();const auto deviceRate=engine_.soundPadRate();
        if(preparing())return false;
        std::size_t available=0;
        const bool budgetReady=deviceRate>0&&engine_.soundPadPreparationBudget(epoch,available);
        const bool offline=manual&&!budgetReady;
        if(!offline&&!budgetReady)return false;
        const auto rate=deviceRate>0?deviceRate:48000;
        if(rate<8000||rate>192000||epoch!=engine_.soundPadEpoch())return false;
        if(offline)available=Runtime::nativeBankBudget;
        try{
            auto next=std::async(std::launch::async,[this,file,rate,available,offline]{return decode(file,rate,available,offline,streamReader_);});
            jobBankRevision_=bankRevision_;jobPad_=pad;jobFile_=file;jobEpoch_=epoch;jobRate_=rate;jobManual_=manual;jobOffline_=offline;
            load_=std::move(next);changed();return true;
        }catch(...){return false;}
    }
    // Sequential reader for the worker-only resampler. Do not silently
    // accept a decoder failure as zero PCM; only the real EOF is padded.
    class DecodeSource final : public juce::AudioSource {
    public:
        explicit DecodeSource(juce::AudioFormatReader& reader):reader_(reader){}
        void prepareToPlay(int,double) override {position_=0;}
        void releaseResources() override {}
        void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override {
            info.clearActiveBufferRegion();
            const auto count=static_cast<int>(std::min<juce::int64>(info.numSamples,reader_.lengthInSamples-position_));
            if(count<=0||failed)return;
            if(!reader_.read(info.buffer,info.startSample,count,position_,true,true)){failed=true;return;}
            if(reader_.numChannels==1)info.buffer->copyFrom(1,info.startSample,*info.buffer,0,info.startSample,count);
            position_+=count;
        }
        bool failed=false;
    private:
        juce::AudioFormatReader& reader_;
        juce::int64 position_=0;
    };
    static Loaded decode(const juce::File& file,int rate,std::size_t available,bool offline,NativeSoundPadStreamReader& streams) {
        Loaded result;
        if(!file.existsAsFile()||file.getSize()>256ll*1024*1024){result.error="Missing or oversized audio file";result.needsFile=true;return result;}
        juce::AudioFormatManager formats;formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if(!reader||!std::isfinite(reader->sampleRate)||reader->sampleRate<8000||reader->sampleRate>192000||
           reader->numChannels<1||reader->numChannels>2||reader->lengthInSamples<3){
            result.error="Use valid mono/stereo audio";result.needsFile=true;return result;}
        using Reader=NativeSoundPadStreamReader;
        const auto frames=Runtime::preparedFrames(static_cast<std::uint64_t>(reader->lengthInSamples),reader->sampleRate,rate,Reader::maxDecodedBytes);
        if(!frames){result.error="SoundPad sample exceeds decoded media limit; use ArSon Player for longer tracks";return result;}
        const auto bytes=frames*sizeof(StreamCache::Frame);
        const bool streaming=bytes>sizeof(StreamCache)&&(bytes>Reader::residentLimit||bytes>available);
        if(!offline&&((streaming&&available<sizeof(StreamCache))||(!streaming&&bytes>available))){
            result.error="SoundPad memory budget full; clear unused pads";return result;
        }
        const auto output=static_cast<int>(frames);
        // Decode in bounded chunks directly into the final owner. Offline
        // validation uses the same decoder but retains only one scratch block.
        constexpr int block=512;
        Runtime::Clip pcm;
        std::unique_ptr<Reader::Record> record;
        std::unique_ptr<juce::FileOutputStream> cacheOutput;
        if(!offline){
            if(streaming){
                record=streams.create(frames);
                if(!record){result.error="SoundPad disk cache budget full";return result;}
                cacheOutput=std::make_unique<juce::FileOutputStream>(record->file.getFile());
                if(cacheOutput->failedToOpen()){result.error="Unable to create SoundPad disk cache";return result;}
                pcm.stream=record->cache;
            }else {pcm.left.resize(frames);pcm.right.resize(frames);}
        }
        std::array<StreamCache::Frame,block> interleaved{};
        juce::AudioBuffer<float> scratch(2,block);
        DecodeSource source(*reader);
        std::unique_ptr<juce::ResamplingAudioSource> resampler;
        if(reader->sampleRate!=rate){
            resampler=std::make_unique<juce::ResamplingAudioSource>(&source,false,2);
            resampler->setResamplingRatio(reader->sampleRate/rate);
            resampler->prepareToPlay(block,rate);
        }else source.prepareToPlay(block,rate);
        auto& decoder=resampler?static_cast<juce::AudioSource&>(*resampler):static_cast<juce::AudioSource&>(source);
        for(int i=0;i<output;i+=block){
            const int count=std::min(block,output-i);
            decoder.getNextAudioBlock({&scratch,0,count});
            if(source.failed){result.error="Audio decode failed";return result;}
            if(offline||streaming){
                const auto* l=scratch.getReadPointer(0);const auto* r=scratch.getReadPointer(1);
                for(int j=0;j<count;++j){
                    if(!std::isfinite(l[j])||!std::isfinite(r[j])||std::abs(l[j])>4.f||std::abs(r[j])>4.f){
                        result.error="Invalid decoded PCM range";return result;
                    }
                    interleaved[static_cast<std::size_t>(j)]={l[j],r[j]};
                }
                if(record){
                    const auto begin=static_cast<std::size_t>(i);
                    const auto prefix=begin<StreamCache::prefixFrames?
                        std::min<std::size_t>(count,StreamCache::prefixFrames-begin):0;
                    if(prefix&&!record->cache->appendPrefix(interleaved.data(),prefix)){
                        result.error="Invalid SoundPad stream prefix";return result;
                    }
                    if(static_cast<std::size_t>(count)>prefix&&
                       !cacheOutput->write(interleaved.data()+prefix,(static_cast<std::size_t>(count)-prefix)*sizeof(StreamCache::Frame))){
                        result.error="SoundPad disk cache write failed";return result;
                    }
                }
            }else{
                std::copy_n(scratch.getReadPointer(0),count,pcm.left.data()+i);
                std::copy_n(scratch.getReadPointer(1),count,pcm.right.data()+i);
            }
        }
        decoder.releaseResources();
        if(!offline){
            if(record){
                cacheOutput->flush();const bool ok=cacheOutput->getStatus().wasOk();cacheOutput.reset();
                if(!ok||!streams.publish(record)){result.error="SoundPad disk cache preparation failed";return result;}
            }
            result.clip=Runtime::ValidatedClip::seal(pcm);
            if(!result.clip)result.error="Invalid decoded PCM range";
        }
        return result;
    }
    juce::String encode()const{
        BankCodec::Bank bank{};
        for(std::size_t i=0;i<padCount;++i)bank[i]=pads_[i];
        auto journal=BankCodec::encode(bank); // never mutate shared captureBank() var
        journal.getDynamicObject()->setProperty("sessionId",bankOwner_);
        return juce::JSON::toString(journal,false);
    }
    static bool saveBank(const juce::File& bank,const juce::String& json){
        juce::TemporaryFile staging(bank);
        return staging.getFile().replaceWithText(json)&&staging.overwriteTargetFileWithTemporary();
    }
    void serviceSave(){
        if(save_.valid()&&save_.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            bool ok=false;try{ok=save_.get();}catch(...){}
            if(!ok){dirty_=true;dirtyAt_=std::chrono::steady_clock::now();setError("SoundPad bank save failed");writable_=false;}
        }
        if(dirty_&&writable_&&!save_.valid()&&std::chrono::steady_clock::now()-dirtyAt_>=std::chrono::milliseconds(250)){
            try{auto json=encode();auto bank=bank_;save_=std::async(std::launch::async,[bank,json]{return saveBank(bank,json);});dirty_=false;}
            catch(...){setError("SoundPad bank save failed");writable_=false;}
        }
    }
    LiveAudioEngine& engine_;juce::File bank_;
    LiveDryRoutingLab::SoundPadFaderState fader_{};
    std::array<Pad,padCount> pads_{};Runtime::Status status_{};
    std::uint64_t lastEpoch_=0,revision_=1,jobEpoch_=0,lastAdmittedSequence_=0;
    std::size_t jobPad_=0;int jobRate_=0;bool jobManual_=false,jobOffline_=false,routed_=false;
    juce::File jobFile_;juce::String error_;
    NativeSoundPadStreamReader streamReader_; // outlives decoding future and staged receipts
    std::future<Loaded> load_;std::optional<Loaded> staged_;std::future<bool> save_;
    juce::String bankOwner_; // local journal association, not portable media metadata
    mutable juce::var cachedBank_; // immutable after publication to session IO
    std::uint64_t bankRevision_=1,jobBankRevision_=0;
    bool hasLocalBank_=false,dirty_=false,writable_=true;std::chrono::steady_clock::time_point dirtyAt_{};
};
} // namespace armix::soundpad
