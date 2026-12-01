// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMidiIo.h"
// Explicit, separate MIDI OUT worker. Generic LED feedback only. No motor
// movement, guessed input/output pairing, SysEx or vendor/PCM calls.
namespace armix::midi {
struct FeedbackOutput {uint64_t id=0;DeviceIdentity info;};
struct FeedbackJob {
    enum class Kind {scan,open,send,close};
    Kind kind=Kind::scan;uint64_t output=0,generation=0;
    DeviceIdentity expected;std::vector<uint32_t> words;
    std::shared_ptr<std::atomic<uint64_t>> fence;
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
                if((status!=0x90&&status!=0xb0)||((word>>8)&255u)>127||((word>>16)&255u)>127||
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
    std::map<uint16_t,uint8_t> sent_;
    uint64_t input_=0,output_=0,nextScan_=0,nextSend_=0,releaseAt_=0;
    int channel_=-1;
    bool busy_=false,ready_=false,openPending_=false,closePending_=false,dirty_=false;
    DeviceIdentity expected_;juce::String request_,message_;
    std::optional<std::pair<juce::String,bool>> completion_;
    bool submit(FeedbackJob::Kind kind,std::vector<uint32_t> words={}){
        if(busy_)return false;
        if(!lane_.submit({kind,output_,fence_->load(std::memory_order_acquire),expected_,std::move(words),fence_}))return false;
        busy_=true;return true;
    }
public:
    const auto& outputs()const noexcept{return outputs_;}
    uint64_t input()const noexcept{return input_;}
    uint64_t output()const noexcept{return output_;}
    int reservedChannel()const noexcept{return channel_;}
    bool ready()const noexcept{return ready_;}
    bool active()const noexcept{return ready_||openPending_||closePending_;}
    bool takeDirty()noexcept{const auto d=dirty_;dirty_=false;return d;}
    juce::String message()const{return message_;}
    void invalidate()noexcept{fence_->fetch_add(1,std::memory_order_acq_rel);nextSend_=0;}
    bool configure(uint64_t input,uint64_t output,int channel,const juce::String& request){
        if(active()||channel_>=0||!input||channel<0||channel>=16)return false;
        const auto it=std::find_if(outputs_.begin(),outputs_.end(),[&](const FeedbackOutput& row){return row.id==output;});
        if(it==outputs_.end())return false;
        input_=input;output_=output;channel_=channel;expected_=it->info;request_=request;sent_.clear();
        openPending_=true;message_="Opening MIDI output…";dirty_=true;invalidate();return true;
    }
    bool disable(const juce::String& request){
        if(!ready_||openPending_||closePending_)return false;
        request_=request;ready_=false;closePending_=true;invalidate();message_="Closing MIDI output…";dirty_=true;return true;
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
                openPending_=false;message_=ready_?"LED feedback ready.":"MIDI output unavailable.";
                if(!ready_)closePending_=true;
                completion_=std::make_pair(request_,ready_);request_.clear();
            }else if(r->kind==FeedbackJob::Kind::close){
                closePending_=false;ready_=false;input_=output_=0;releaseAt_=now+250;sent_.clear();
                message_=r->ok?"LED feedback off.":"MIDI output close failed.";
                if(request_.isNotEmpty()){completion_=std::make_pair(request_,r->ok);request_.clear();}
            }else if(r->kind==FeedbackJob::Kind::send){
                if(r->generation==fence_->load(std::memory_order_acquire)){
                    if(!r->ok){ready_=false;closePending_=true;message_="MIDI feedback stopped.";invalidate();}
                }
                // Actual transmitted state matters even if the mixer context
                // changed while the OS call was in flight. Reconcile next tick.
                if(r->output==output_)for(auto word:r->sent)sent_[static_cast<uint16_t>(word&0xffffu)]=static_cast<uint8_t>(word>>16);
            }
        }
        if(releaseAt_&&now>=releaseAt_){releaseAt_=0;channel_=-1;dirty_=true;}
        if(busy_)return;
        if(closePending_){(void)submit(FeedbackJob::Kind::close);return;}
        if(openPending_){(void)submit(FeedbackJob::Kind::open);return;}
        if(now>=nextScan_&&submit(FeedbackJob::Kind::scan)){nextScan_=now+1000;return;}
        if(!ready_||!permitted||now<nextSend_)return;
        nextSend_=now+100;
        auto desired=collect(input_,uint8_t(channel_));
        std::map<uint16_t,uint8_t> current;
        for(auto word:desired)if(word&&current.size()<128)current[static_cast<uint16_t>(word&0xffffu)]=static_cast<uint8_t>(word>>16);
        std::vector<uint32_t> words;words.reserve(128);
        for(const auto& [address,value]:sent_)if(value&&!current.count(address)&&words.size()<128)words.push_back(address);
        for(const auto& [address,value]:current)if(words.size()<128&&(!sent_.count(address)||sent_[address]!=value))words.push_back(uint32_t(address)|(uint32_t(value)<<16));
        if(!words.empty())(void)submit(FeedbackJob::Kind::send,std::move(words));
    }
};
} // namespace armix::midi
