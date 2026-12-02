// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LiveAudioEngine.h"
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
        if(bank_.getSize()>65536){error_="SoundPad bank too large; original preserved";writable_=false;return;}
        auto doc=juce::JSON::parse(bank_.loadFileAsString());
        const auto rows=doc.getProperty("pads",{});const auto* a=rows.getArray();
        if(doc.getProperty("schema","").toString()!="arsonmix.soundpad.v1"||!a||(a->size()!=8&&a->size()!=16&&a->size()!=static_cast<int>(padCount))){
            error_="Invalid SoundPad bank; original preserved";writable_=false;return;
        }
        auto next=pads_;
        for(int i=0;i<a->size();++i){
            const auto& row=(*a)[i];if(!row.isObject()){writable_=false;error_="Invalid SoundPad bank";return;}
            const auto path=row.getProperty("file","").toString();
            const auto label=row.getProperty("label","").toString();
            const auto icon=row.getProperty("icon","").toString();
            const auto rawColor=row.getProperty("color","");
            const auto color=rawColor.toString().toLowerCase();
            const auto rawGain=row.getProperty("gain",.25);
            const auto loop=row.getProperty("loop",false);
            const auto gain=static_cast<float>(rawGain);
            if(path.length()>4096||(!path.isEmpty()&&!juce::File::isAbsolutePath(path))||
               label.length()>64||!loop.isBool()||!validIcon(icon)||!rawColor.isString()||!validColor(color)||!std::isfinite(gain)||gain<0.f||gain>1.f){
                writable_=false;error_="Invalid SoundPad bank; original preserved";return;
            }
            next[static_cast<std::size_t>(i)].file=path.isEmpty()?juce::File{}:juce::File(path);
            next[static_cast<std::size_t>(i)].label=label;
            next[static_cast<std::size_t>(i)].icon=icon;
            next[static_cast<std::size_t>(i)].color=color;
            next[static_cast<std::size_t>(i)].gain=gain;
            next[static_cast<std::size_t>(i)].loop=bool(loop);
        }
        pads_=std::move(next);changed();
    }
    bool load(std::size_t pad,const juce::File& file) {
        if(pad>=padCount||file==juce::File{})return false;
        if(preparing()){setError("Another sample is preparing");return false;}
        if(!start(pad,file,true)){setError("Unable to prepare sample");return false;}
        return true;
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
            else if(kind=="pfl"&&f.pflAvailable&&f.pflSettled)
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
            if(!ready(i)||request.getProperty("epoch","").toString()!=decimal(engine_.soundPadEpoch())||
               request.getProperty("generation","").toString()!=decimal(p.generation)){
                setError("Sample not ready");return false;
            }
            if(!engine_.soundPadCanTrigger()){
                const auto error=engine_.prepareSoundPadRoute();
                if(error.isNotEmpty()){setError(error);return false;}
            }
            const auto r=engine_.soundPadTrigger(i,p.generation,p.gain,p.loop);
            if(r.result!=Runtime::Result::accepted){setError("Trigger rejected; retry when ready");return false;}
            lastAdmittedSequence_=r.sequence;setError({});return true;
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
            if(!std::isfinite(gain)||gain<0.f||gain>1.f)return false;
            if(p.gain!=gain){p.gain=gain;dirty();}return true;
        }
        return false;
    }
    // Existing CONTROL timer, no new UI or RT polling timer.
    void service() {
        const auto ep=engine_.soundPadEpoch();
        if(lastEpoch_!=ep){lastEpoch_=ep;changed();}
        if(load_.valid()&&load_.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            try {staged_.emplace(load_.get());}
            catch(...){setError("Sample preparation failed; previous assignment preserved");changed();}
        }
        if(staged_){
            bool complete=true;
            try {
                auto& r=*staged_;auto& p=pads_[jobPad_];
                if(r.error.isNotEmpty())setError(r.error);
                else if(jobOffline_){
                    // Validated file selected without a live device. Commit only
                    // metadata; prepare the PCM at the eventual device rate.
                    // Never start playback or publish fallback-rate PCM.
                    commitFile(p);p.generation=0;p.preparedEpoch=0;p.attemptedEpoch=0;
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
                        p.generation=receipt.sequence;p.preparedEpoch=jobEpoch_;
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
           next.active!=status_.active||next.lastTrigger!=status_.lastTrigger)){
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
            row->setProperty("loaded",p.file!=juce::File{});
            row->setProperty("ready",ready(i));
            row->setProperty("loading",preparing()&&jobPad_==i);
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
    struct Pad {
        juce::File file;juce::String label,icon="wave",color;
        float gain=.25f;
        bool loop=false;
        std::uint64_t generation=0,preparedEpoch=0,attemptedEpoch=0;
    };
    struct Loaded {Runtime::ValidatedClip clip;juce::String error;};
    static juce::String decimal(std::uint64_t v){return juce::String(std::to_string(v));}
    static bool validIcon(const juce::String& s){
        // Stable persisted v1 IDs: old bank rows remain valid.
        static constexpr const char* icons[]={"wave","laugh","clap","horn","bell","star","heart","drum","music","music-2","mic","headphones","speaker","volume-2","radio","guitar","piano","disc-3","party-popper","sparkles","zap","flame","bomb","siren","trophy","smile","ghost","dog","cloud-lightning","timer","circle-alert","car"};
        for(const auto* icon:icons)if(s==icon)return true;
        return false;
    }
    // Empty means the slot's original palette color (v1 bank compatibility).
    static bool validColor(const juce::String& s){
        if(s.isEmpty())return true;
        if(s.length()!=7||s[0]!='#')return false;
        for(int i=1;i<7;++i)if(juce::CharacterFunctions::getHexDigitValue(s[i])<0)return false;
        return true;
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
    void dirty(){dirty_=true;dirtyAt_=std::chrono::steady_clock::now();changed();}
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
            auto next=std::async(std::launch::async,[file,rate,available,offline]{return decode(file,rate,available,offline);});
            jobPad_=pad;jobFile_=file;jobEpoch_=epoch;jobRate_=rate;jobManual_=manual;jobOffline_=offline;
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
    static Loaded decode(const juce::File& file,int rate,std::size_t available,bool offline) {
        Loaded result;
        if(!file.existsAsFile()||file.getSize()>256ll*1024*1024){result.error="Missing or oversized audio file";return result;}
        juce::AudioFormatManager formats;formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if(!reader||!std::isfinite(reader->sampleRate)||reader->sampleRate<8000||reader->sampleRate>192000||
           reader->numChannels<1||reader->numChannels>2||reader->lengthInSamples<3){
            result.error="Use valid mono/stereo audio";return result;}
        const auto frames=Runtime::preparedFrames(static_cast<std::uint64_t>(reader->lengthInSamples),reader->sampleRate,rate,available);
        if(!frames){result.error="Audio exceeds available SoundPad PCM memory; clear unused pads or use ArSon Player for longer tracks";return result;}
        const auto output=static_cast<int>(frames);
        // Decode in bounded chunks directly into the final owner. Offline
        // validation uses the same decoder but retains only one scratch block.
        constexpr int block=512;
        Runtime::Clip pcm;
        if(!offline){pcm.left.resize(frames);pcm.right.resize(frames);}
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
            for(int ch=0;ch<2;++ch){
                const auto* samples=scratch.getReadPointer(ch);
                if(offline){
                    for(int j=0;j<count;++j)if(!std::isfinite(samples[j])||std::abs(samples[j])>4.f){
                        result.error="Invalid decoded PCM range";return result;}
                }else std::copy_n(samples,count,(ch?pcm.right:pcm.left).data()+i);
            }
        }
        decoder.releaseResources();
        if(!offline){
            result.clip=Runtime::ValidatedClip::seal(pcm);
            if(!result.clip)result.error="Invalid decoded PCM range";
        }
        return result;
    }
    juce::String encode()const{
        auto root=std::make_unique<juce::DynamicObject>();root->setProperty("schema","arsonmix.soundpad.v1");
        juce::Array<juce::var> rows;
        for(const auto& p:pads_){
            auto row=std::make_unique<juce::DynamicObject>();
            row->setProperty("file",p.file.getFullPathName());row->setProperty("label",p.label);
            row->setProperty("icon",p.icon);row->setProperty("color",p.color);row->setProperty("gain",static_cast<double>(p.gain));row->setProperty("loop",p.loop);
            rows.add(juce::var(row.release()));
        }
        root->setProperty("pads",juce::var(rows));return juce::JSON::toString(juce::var(root.release()),false);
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
    std::future<Loaded> load_;std::optional<Loaded> staged_;std::future<bool> save_;
    bool dirty_=false,writable_=true;std::chrono::steady_clock::time_point dirtyAt_{};
};
} // namespace armix::soundpad
