// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/core/StandbyMeterMailbox.h"
#if defined(NDEBUG)
#undef NDEBUG
#endif
#include <cassert>
#include <thread>

int main(){
    using Meter=armix::rt::StandbyMeterMailbox;
    Meter meter;
    Meter::Frame out{},in{};
    assert(!meter.read(0,out)&&!meter.read(1,out));
    in.ticket=11;in.epoch=21;in.revision=31;in.count=2;
    in.left[0]=0.2f;in.right[1]=0.4f;
    meter.publish(in);
    assert(meter.read(11,out)&&!meter.read(12,out));
    assert(out.ticket==11&&out.epoch==21&&out.revision==31&&out.count==2);
    assert(out.left[0]==0.2f&&out.right[1]==0.4f);
    in.count=Meter::capacity+1;
    meter.publish(in); // malformed frame keeps last good record
    assert(meter.read(11,out)&&out.count==2);
    in.ticket=12;in.count=1;in.left[0]=0;in.right[0]=0;
    meter.publish(in);
    assert(!meter.read(11,out)&&meter.read(12,out)&&out.count==1&&out.left[0]==0);

    std::atomic<bool> running{true};
    std::thread writer([&]{
        Meter::Frame f{};
        f.ticket=13;f.epoch=3;f.count=Meter::capacity;
        for(unsigned i=1;i<=4096;++i){
            f.revision=i;
            f.left.fill(static_cast<float>(i));
            f.right.fill(-static_cast<float>(i));
            meter.publish(f);
        }
        running.store(false,std::memory_order_release);
    });
    do{
        if(meter.read(13,out))
            for(std::size_t i=0;i<out.count;++i)
                assert(out.left[i]==static_cast<float>(out.revision)&&out.right[i]==-out.left[i]);
    }while(running.load(std::memory_order_acquire));
    writer.join();
    assert(meter.read(13,out)&&out.revision==4096);
}
