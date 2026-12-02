// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_core/juce_core.h>
#include "../engine/soundpad/SoundPadStreamCache.h"
#include <array>
#include <memory>
#include <mutex>
#include <utility>

namespace armix::soundpad {
// One background disk reader for the whole bank; the decoder prepares the
// device-rate cache once, on its existing worker. The AUDIO graph only
// accesses StreamCache memory. Neither thread nor file ownership enters RT.
class NativeSoundPadStreamReader final : private juce::Thread {
public:
    static constexpr std::size_t maxDecodedBytes=512u*1024u*1024u;
    static constexpr std::size_t diskBudget=std::size_t{2}*1024u*1024u*1024u;
    static constexpr std::size_t residentLimit=8u*1024u*1024u;
    static constexpr std::size_t maxRecords=64;
    using Frame=StreamCache::Frame;
    NativeSoundPadStreamReader():juce::Thread("ArSonMix SoundPad read-ahead"){}
    ~NativeSoundPadStreamReader() override {
        signalThreadShouldExit();notify();stopThread(-1);
        for(auto& p:pending_)p.reset();
    }
private:
    struct Reservation final {
        NativeSoundPadStreamReader* owner;
        std::size_t bytes;
        Reservation(NativeSoundPadStreamReader& o,std::size_t b)noexcept:owner(&o),bytes(b){}
        Reservation(Reservation&& o)noexcept:owner(std::exchange(o.owner,nullptr)),bytes(o.bytes){}
        Reservation(const Reservation&)=delete;
        ~Reservation(){if(owner)owner->release(bytes);}
    };
public:
    struct Record final {
        Reservation reservation; // destroyed last, after input closes and temp file deletes
        std::shared_ptr<StreamCache> cache;
        juce::TemporaryFile file{juce::String(".arsonmix-soundpad-pcm")};
        std::unique_ptr<juce::FileInputStream> input;
        Record(Reservation&& lease,std::size_t frames):reservation(std::move(lease)),cache(std::make_shared<StreamCache>(frames)){}
        bool serviceOne(){
            return cache->serviceOne([this](std::size_t start,std::size_t count,Frame* dst){
                const auto offset=static_cast<juce::int64>(start-StreamCache::prefixFrames)*sizeof(Frame);
                const auto bytes=static_cast<int>(count*sizeof(Frame));
                return input&&input->setPosition(offset)&&input->read(dst,bytes)==bytes;
            });
        }
        bool openAndPrime(){
            input=std::make_unique<juce::FileInputStream>(file.getFile());
            if(input->failedToOpen()||input->getTotalLength()!=static_cast<juce::int64>(reservation.bytes))return false;
            cache->request(0);
            while(serviceOne()){}
            cache->deactivate();
            return !cache->failed();
        }
    };
    // Decode worker only. Budget includes pending/retired records until
    // worker disposal, not just the currently assigned bank.
    std::unique_ptr<Record> create(std::size_t frames){
        if(frames<=StreamCache::prefixFrames||frames>maxDecodedBytes/sizeof(Frame))return {};
        const auto bytes=(frames-StreamCache::prefixFrames)*sizeof(Frame);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if(records_>=maxRecords||bytes>diskBudget-reserved_)return {};
            ++records_;reserved_+=bytes;
        }
        Reservation lease(*this,bytes);
        return std::make_unique<Record>(std::move(lease),frames);
    }
    // Decoder primes first pages before transfer; ready is never published
    // for a short/truncated/failed temp cache. No file IO on CONTROL.
    bool publish(std::unique_ptr<Record>& record){
        if(!record||!record->openAndPrime())return false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if(!isThreadRunning()&&!startThread())return false;
            for(auto& slot:pending_)if(!slot){slot=std::move(record);notify();return true;}
        }
        return false;
    }
private:
    void release(std::size_t bytes){
        std::lock_guard<std::mutex> lock(mutex_);
        reserved_-=bytes;--records_;
    }
    void run() override {
        std::array<std::unique_ptr<Record>,maxRecords> active{};
        while(!threadShouldExit()){
            {
                std::lock_guard<std::mutex> lock(mutex_);
                for(auto& incoming:pending_)if(incoming)
                    for(auto& slot:active)if(!slot){slot=std::move(incoming);break;}
            }
            bool work=false,playing=false,any=false;
            for(auto& record:active)if(record){
                if(record->cache.use_count()==1){record.reset();continue;}
                any=true;playing=record->cache->requested()||playing;
                // One page per visit, no head-of-line drain of an entire
                // long clip before serving the other active pads.
                work=record->serviceOne()||work;
            }
            // Empty/idle bank sleeps longer. New registration notifies;
            // active triggers have a primed prefix and three ready pages.
            if(!work)wait(playing?3:any?20:100);
        }
    }
    std::mutex mutex_;
    std::size_t reserved_=0,records_=0;
    std::array<std::unique_ptr<Record>,maxRecords> pending_{};
};
} // namespace armix::soundpad
