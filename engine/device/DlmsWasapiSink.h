// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LiveSecondaryOutputDevice.h"
#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace armix::device {
// Dedicated control worker and independent render-only clock for one DLMS
// stereo endpoint. The primary callback only gets a generation ticket and
// publishes pre-rendered PCM. No permission is granted to change MAIN/STREAM.
class DlmsWasapiSink final {
public:
    using Device=WasapiEndpointIdentityGuard::RenderSelection;
    struct Result {
        std::uint64_t serial=0,epoch=0;
        Device device;
        juce::String error;
    };
    struct Inventory {
        std::vector<Device> devices;
        juce::String error;
    };
    using Ticket=LiveSecondaryOutputDevice::Ticket;
    ~DlmsWasapiSink(){
        {
            std::lock_guard l(mutex_);stopping_=true;
        }
        condition_.notify_one();
        if(worker_.joinable())worker_.join();
    }
    void scan(){
        std::lock_guard l(mutex_);
        if(scanPending_||scanning_)return;
        if(!ensureWorker()){inventory_=Inventory{{},"Could not start DLMS output worker"};return;}
        scanPending_=true;condition_.notify_one();
    }
    std::optional<Inventory> inventory() const {
        std::lock_guard l(mutex_);
        return inventory_;
    }
    std::uint64_t connect(Device selected,juce::String primary,std::uint64_t epoch,double rate,int period){
        std::lock_guard l(mutex_);
        if(!ensureWorker())return 0;
        const auto serial=++serial_;
        epoch_.store(0,std::memory_order_release);
        output_.disarm();
        result_.reset();
        command_=Command{serial,epoch,std::move(selected),std::move(primary),rate,period};
        condition_.notify_one();
        return serial;
    }
    std::optional<Result> takeResult(){
        std::lock_guard l(mutex_);
        return std::exchange(result_,std::nullopt);
    }
    void clear(){
        std::lock_guard l(mutex_);
        ++serial_;
        epoch_.store(0,std::memory_order_release);
        output_.disarm();
        result_.reset();
        command_.reset();
        if(worker_.joinable()){closePending_=true;condition_.notify_one();}
    }
    void invalidateSource() noexcept {
        epoch_.store(0,std::memory_order_release);
        output_.invalidateSource();
    }
    bool ready(std::uint64_t epoch) const noexcept{return capture(epoch)!=0;}
    Ticket capture(std::uint64_t epoch) const noexcept{
        if(!epoch||epoch_.load(std::memory_order_acquire)!=epoch)return 0;
        const auto ticket=output_.captureProducerTicket();
        return epoch_.load(std::memory_order_acquire)==epoch?ticket:0;
    }
    void publish(std::uint64_t epoch,Ticket ticket,const float* l,const float* r,int n) noexcept{
        if(epoch_.load(std::memory_order_acquire)==epoch)output_.publish(ticket,l,r,n);
    }
private:
    struct Command{
        std::uint64_t serial=0,epoch=0;
        Device selected;
        juce::String primary;
        double rate=0.;int period=0;
    };
    bool ensureWorker()noexcept{
        if(worker_.joinable())return true;
        try{worker_=std::thread([this]{run();});return true;}
        catch(...){return false;}
    }
    static Inventory findDevices(){
        auto listed=WasapiEndpointIdentityGuard::renderInventory();
        Inventory result{{},std::move(listed.error)};
        for(const auto& e:listed.endpoints){
            if(e.name.empty()||e.id.empty())continue;
            const auto n=std::count_if(listed.endpoints.begin(),listed.endpoints.end(),[&](const auto& x){return x.name==e.name;});
            if(n==1)result.devices.push_back({e.name,e.id});
        }
        return result;
    }
    void run(){
        for(;;){
            std::optional<Command> command;
            bool scan=false,close=false;
            {
                std::unique_lock l(mutex_);
                condition_.wait(l,[&]{return stopping_||closePending_||command_||scanPending_;});
                if(stopping_)break;
                close=std::exchange(closePending_,false);
                command=std::exchange(command_,std::nullopt);
                scan=std::exchange(scanPending_,false);scanning_=scan;
            }
            if(close)output_.stop();
            if(command){
                auto& c=*command;
                const auto name=juce::String(c.selected.name.c_str());
                auto error=output_.open(name,c.primary,c.rate,c.period,c.selected.id);
                if(error.isEmpty()&&!output_.arm(true))error="Could not start DLMS WASAPI output";
                if(error.isNotEmpty())output_.stop();
                bool current=false;
                {
                    std::lock_guard l(mutex_);
                    current=!stopping_&&c.serial==serial_;
                    if(current){
                        if(error.isEmpty())epoch_.store(c.epoch,std::memory_order_release);
                        result_=Result{c.serial,c.epoch,std::move(c.selected),std::move(error)};
                    }
                }
                if(!current)output_.stop();
            }
            if(scan){
                auto found=findDevices();
                std::lock_guard l(mutex_);
                inventory_=std::move(found);scanning_=false;
            }
        }
        output_.stop();
    }
    LiveSecondaryOutputDevice output_;
    std::atomic<std::uint64_t> epoch_{0};
    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::thread worker_;
    bool stopping_=false,closePending_=false,scanPending_=false,scanning_=false;
    std::uint64_t serial_=0;
    std::optional<Command> command_;
    std::optional<Result> result_;
    std::optional<Inventory> inventory_;
};
} // namespace armix::device
