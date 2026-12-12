// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMidiIo.h"
// Separate MIDI OUT worker; explicit LED/CC/MCU pairing, no SysEx or PCM calls.
namespace armix::midi {
enum class FeedbackMode { leds, cc, mcu };
struct FeedbackOutput {uint64_t id=0;DeviceIdentity info;};
struct FeedbackJob {
    enum class Kind {scan,open,send,close};
    Kind kind=Kind::scan;uint64_t output=0,generation=0;
    DeviceIdentity expected;std::vector<uint32_t> words;
    std::shared_ptr<std::atomic<uint64_t>> fence;
    bool allowMotor=false;
};
struct FeedbackReply {
    FeedbackJob::Kind kind=FeedbackJob::Kind::scan;uint64_t generation=0,output=0;
    bool ok=false;std::vector<FeedbackOutput> outputs;std::vector<uint32_t> sent;
};
inline uint32_t feedbackWord(Source source,uint8_t channel,bool on)noexcept{
    if(channel>=16||!valid(source)||source.family==Family::pitchBend)return 0;
    return uint32_t((source.family==Family::note?0x90:0xb0)|channel)|
        (uint32_t(source.number)<<8)|(uint32_t(on?127:0)<<16);
}
inline uint32_t feedbackValueWord(Source source,uint8_t channel,double value)noexcept{
    if(channel>=16||!valid(source)||source.family!=Family::cc||!std::isfinite(value))return 0;
    return uint32_t(0xb0|channel)|(uint32_t(source.number)<<8)|(uint32_t(std::lround(std::clamp(value,0.,1.)*127.))<<16);
}
inline uint16_t feedbackAddress(uint32_t word)noexcept{
    return static_cast<uint16_t>((word&0xf0u)==0xe0u?word&255u:word&0xffffu);
}
class FeedbackIo {
#if defined(_WIN32)
    HMIDIOUT port_=nullptr;bool closeFailed_=false;
    struct Row {UINT index=0;DeviceIdentity info;};
    static std::optional<Row> inspect(UINT i){
        MIDIOUTCAPSW caps{};
        if(midiOutGetDevCapsW(static_cast<UINT_PTR>(i),&caps,sizeof(caps))!=MMSYSERR_NOERROR)return {};
        const juce::String name(caps.szPname);if(name.isEmpty())return {};
        const auto id=reinterpret_cast<HMIDIOUT>(static_cast<UINT_PTR>(i));
        DWORD bytes=0;juce::String identifier;
        if(midiOutMessage(id,DRV_QUERYDEVICEINTERFACESIZE,reinterpret_cast<DWORD_PTR>(&bytes),0)==MMSYSERR_NOERROR&&
           bytes>=sizeof(wchar_t)&&bytes<=4096&&bytes%sizeof(wchar_t)==0){
            std::vector<wchar_t> buffer(bytes/sizeof(wchar_t)+1,L'\0');
            if(midiOutMessage(id,DRV_QUERYDEVICEINTERFACE,reinterpret_cast<DWORD_PTR>(buffer.data()),bytes)==MMSYSERR_NOERROR&&buffer[0])
                identifier="winmm-out-interface:"+juce::String(buffer.data());
        }
        if(identifier.isEmpty())identifier="winmm-out-name:"+name;
        return Row{i,{name,identifier}};
    }
    static std::vector<Row> scan(){
        std::vector<Row> rows;
        const auto count=std::min<UINT>(midiOutGetNumDevs(),256);
        for(UINT i=0;i<count;++i)if(auto r=inspect(i))rows.push_back(std::move(*r));
        return rows;
    }
    bool close()noexcept{
        if(!port_)return !closeFailed_;
        (void)midiOutReset(port_);
        const auto result=midiOutClose(port_);port_=nullptr;
        if(result!=MMSYSERR_NOERROR)closeFailed_=true;
        return !closeFailed_;
    }
#endif
    uint64_t opened_=0;
public:
    ~FeedbackIo(){
#if defined(_WIN32)
        (void)close();
#endif
    }
    FeedbackReply failed(const FeedbackJob& j){FeedbackReply r;r.kind=j.kind;r.generation=j.generation;return r;}
    FeedbackReply execute(const FeedbackJob& j){
        auto r=failed(j);
#if defined(_WIN32)
        const auto current=[&]{return j.fence&&j.fence->load(std::memory_order_acquire)==j.generation;};
        if(j.kind==FeedbackJob::Kind::scan){
            std::map<uint64_t,DeviceIdentity> unique;std::set<uint64_t> ambiguous;
            for(const auto& row:scan())if(validDevice(row.info)){
                const auto id=deviceBinding(row.info);if(!id)continue;
                if(!unique.emplace(id,row.info).second)ambiguous.insert(id);
            }
            for(auto id:ambiguous)unique.erase(id);
            for(const auto& [id,info]:unique)if(r.outputs.size()<32)r.outputs.push_back({id,info});
            if(opened_&&!unique.count(opened_)){(void)close();opened_=0;}
            r.ok=true;r.output=opened_;return r;
        }
        if(j.kind==FeedbackJob::Kind::close){r.ok=close();opened_=0;return r;}
        if(!current())return r;
        if(j.kind==FeedbackJob::Kind::open){
            if(!close()||!j.output||deviceBinding(j.expected)!=j.output)return r;
            opened_=0;
            const auto rows=scan();const Row* selected=nullptr;
            for(const auto& row:rows)if(sameDevice(row.info,j.expected)){if(selected)return r;selected=&row;}
            if(!selected||!current()||midiOutOpen(&port_,selected->index,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR){port_=nullptr;return r;}
            UINT actual=0;const auto verified=midiOutGetID(port_,&actual)==MMSYSERR_NOERROR?inspect(actual):std::nullopt;
            if(!verified||!sameDevice(verified->info,j.expected)||!current()){(void)close();return r;}
            opened_=j.output;r.ok=true;r.output=opened_;return r;
        }
        if(j.kind==FeedbackJob::Kind::send&&port_&&opened_==j.output&&j.words.size()<=128){
            r.ok=true;r.output=opened_;
            for(auto word:j.words){
                if(!current()){r.ok=false;break;}
                const auto status=word&0xf0u;
                if((status!=0x90&&status!=0xb0&&!(j.allowMotor&&status==0xe0&&(word&15u)<=8))||((word>>8)&255u)>127||((word>>16)&255u)>127||
                   midiOutShortMsg(port_,word)!=MMSYSERR_NOERROR){
                    r.ok=false;(void)close();opened_=0;r.output=0;break;
                }
                r.sent.push_back(word);
            }
        }
#else
        r.ok=j.kind==FeedbackJob::Kind::scan||j.kind==FeedbackJob::Kind::close;
#endif
        return r;
    }
};
template<class Worker=FeedbackIo> class FeedbackService {
    Lane<Worker,FeedbackJob,FeedbackReply> lane_;
    std::shared_ptr<std::atomic<uint64_t>> fence_=std::make_shared<std::atomic<uint64_t>>(1);
    std::vector<FeedbackOutput> outputs_;
    std::map<uint16_t,uint32_t> sent_;
    std::vector<uint32_t> sending_;
    std::map<uint32_t,uint64_t> echoes_;
    FeedbackMode mode_=FeedbackMode::leds;
    uint64_t input_=0,output_=0,nextScan_=0,nextSend_=0,releaseAt_=0;
    int channel_=-1;
    bool busy_=false,ready_=false,openPending_=false,closePending_=false,dirty_=false;
    DeviceIdentity expected_;juce::String request_,message_;
    std::optional<std::pair<juce::String,bool>> completion_;
    bool submit(FeedbackJob::Kind kind,std::vector<uint32_t> words={}){
        if(busy_)return false;
        if(kind==FeedbackJob::Kind::send)sending_=words;
        if(!lane_.submit({kind,output_,fence_->load(std::memory_order_acquire),expected_,std::move(words),fence_,mode_==FeedbackMode::mcu})){sending_.clear();return false;}
        busy_=true;return true;
    }
public:
    const auto& outputs()const noexcept{return outputs_;}
    uint64_t input()const noexcept{return input_;}
    uint64_t output()const noexcept{return output_;}
    int reservedChannel()const noexcept{return channel_;}
    FeedbackMode mode()const noexcept{return mode_;}
    bool mcu()const noexcept{return mode_==FeedbackMode::mcu;}
    bool echoExpected(uint32_t word,uint64_t now)const noexcept{
        if(!mcu())return false;
        const auto it=echoes_.find(word);
        return std::find(sending_.begin(),sending_.end(),word)!=sending_.end()||(it!=echoes_.end()&&now<=it->second);
    }
    bool ready()const noexcept{return ready_;}
    bool active()const noexcept{return ready_||openPending_||closePending_;}
    bool takeDirty()noexcept{const auto d=dirty_;dirty_=false;return d;}
    juce::String message()const{return message_;}
    void invalidate()noexcept{fence_->fetch_add(1,std::memory_order_acq_rel);nextSend_=0;
        if(mcu())for(auto i=sent_.begin();i!=sent_.end();){if((i->first&0xf0u)==0xe0u)i=sent_.erase(i);else ++i;}
    }
    bool configure(uint64_t input,uint64_t output,int channel,const juce::String& request,FeedbackMode mode=FeedbackMode::leds){
        if(active()||releaseAt_||channel_>=0||!input||(mode==FeedbackMode::mcu?channel!=-1:channel<0||channel>=16))return false;
        const auto it=std::find_if(outputs_.begin(),outputs_.end(),[&](const FeedbackOutput& row){return row.id==output;});
        if(it==outputs_.end())return false;
        input_=input;output_=output;channel_=channel;mode_=mode;expected_=it->info;request_=request;sent_.clear();sending_.clear();echoes_.clear();
        openPending_=true;message_=juce::String::fromUTF8("Opening MIDI output\xe2\x80\xa6");dirty_=true;invalidate();return true;
    }
    bool disable(const juce::String& request){
        if(!ready_||openPending_||closePending_)return false;
        request_=request;ready_=false;closePending_=true;invalidate();message_=juce::String::fromUTF8("Closing MIDI output\xe2\x80\xa6");dirty_=true;return true;
    }
    void shutdown(){invalidate();lane_.shutdown();}
    auto takeCompletion(){auto c=std::move(completion_);completion_.reset();return c;}
    template<class Collect> void tick(uint64_t now,bool permitted,Collect&& collect){
        if(auto r=lane_.take()){
            busy_=false;dirty_=true;
            if(r->kind==FeedbackJob::Kind::scan){
                if(r->ok)outputs_=std::move(r->outputs);
                if(ready_&&r->output!=output_){ready_=false;closePending_=true;message_="MIDI output disconnected.";invalidate();}
            }else if(r->kind==FeedbackJob::Kind::open){
                ready_=r->ok&&r->output==output_&&r->generation==fence_->load(std::memory_order_acquire);
                openPending_=false;message_=ready_?(mcu()?"MCU short-message surface ready.":mode_==FeedbackMode::cc?"CC value feedback ready.":"LED feedback ready."):"MIDI output unavailable.";
                if(!ready_)closePending_=true;
                completion_=std::make_pair(request_,ready_);request_.clear();
            }else if(r->kind==FeedbackJob::Kind::close){
                closePending_=false;ready_=false;output_=0;if(!mcu())input_=0;releaseAt_=now+250;sent_.clear();sending_.clear();
                message_=r->ok?"MIDI feedback off.":"MIDI output close failed.";
                if(request_.isNotEmpty()){completion_=std::make_pair(request_,r->ok);request_.clear();}
            }else if(r->kind==FeedbackJob::Kind::send){
                if(r->generation==fence_->load(std::memory_order_acquire)){
                    if(!r->ok){ready_=false;closePending_=true;message_="MIDI feedback stopped.";invalidate();}
                }
                // Actual transmitted state matters even if the mixer context
                // changed while the OS call was in flight. Reconcile next tick.
                sending_.clear();
                if(r->output==output_)for(auto word:r->sent){
                    if(mcu())echoes_[word]=now+150;
                    if((word&0xf0u)!=0xe0u||r->generation==fence_->load(std::memory_order_acquire))
                        sent_[feedbackAddress(word)]=word;
                }
            }
        }
        for(auto i=echoes_.begin();i!=echoes_.end();){if(now>i->second)i=echoes_.erase(i);else ++i;}
        if(releaseAt_&&now>=releaseAt_){releaseAt_=0;channel_=-1;input_=0;mode_=FeedbackMode::leds;echoes_.clear();dirty_=true;}
        if(busy_)return;
        if(closePending_){(void)submit(FeedbackJob::Kind::close);return;}
        if(openPending_){(void)submit(FeedbackJob::Kind::open);return;}
        if(now>=nextScan_&&submit(FeedbackJob::Kind::scan)){nextScan_=now+1000;return;}
        if(!ready_||!permitted||now<nextSend_)return;
        nextSend_=now+(mcu()?33:100);
        auto desired=collect(input_,uint8_t(std::max(0,channel_)));
        std::map<uint16_t,uint32_t> current;
        for(auto word:desired)if(word&&current.size()<128)current[feedbackAddress(word)]=word;
        std::vector<uint32_t> words;words.reserve(128);
        for(auto i=sent_.begin();i!=sent_.end();){
            const auto address=i->first;const auto word=i->second;
            if(current.count(address)){++i;continue;}
            // Absent motor/value target must not become a zero-position command.
            if((address&0xf0u)==0xe0u||(mode_==FeedbackMode::cc&&(address&0xf0u)==0xb0u)){i=sent_.erase(i);continue;}
            if((word>>16)&&words.size()<128)words.push_back(address);
            ++i;
        }
        for(const auto& [address,word]:current)if(words.size()<128&&(!sent_.count(address)||sent_[address]!=word))words.push_back(word);
        if(!words.empty())(void)submit(FeedbackJob::Kind::send,std::move(words));
    }
};
} // namespace armix::midi
