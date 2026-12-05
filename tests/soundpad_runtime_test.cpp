#include "../engine/soundpad/SoundPadRuntime.h"
#include <array>
#include <cassert>
#include <thread>
#include <cstdio>
#include <chrono>
using Runtime=armix::soundpad::SoundPadRuntime;
using Result=Runtime::Result;
static Runtime::Clip clip(float value=.25f){return {std::vector<float>(128,value),std::vector<float>(128,-value)};}
int main(){
    constexpr auto bank=Runtime::nativeBankBudget;
    assert(Runtime::preparedFrames(48000ull*180,48000,48000,bank)==48000ull*180);
    assert(Runtime::preparedFrames(44100ull*240,44100,48000,bank)==48000ull*240);
    assert(Runtime::preparedFrames(48000ull*300,48000,48000,bank)==0);
    assert(Runtime::preparedFrames(48000ull*180,48000,48000,32u*1024u*1024u)==0);
    assert(Runtime::preparedFrames(UINT64_MAX,8000,192000,bank)==0);
    assert(Runtime::preparedFrames(100,0,48000,bank)==0);
    Runtime r(8192,4); std::array<float,64> l{},rr{}; Runtime::Status s;
    auto c=clip();auto a=r.assign(0,c);assert(a.result==Result::accepted);
    assert(r.trigger(0,a.sequence,1.f).result==Result::accepted);
    assert(r.render(l.data(),rr.data(),64));assert(r.status(s)&&s.active==1&&s.lastTrigger[0]>a.sequence);
    auto replacement=clip(.5f);auto b=r.assign(0,replacement);assert(b.result==Result::accepted);
    assert(r.ownedBytes()==2048&&r.availableBytes()==6144);r.collect();assert(r.ownedBytes()==2048);
    assert(r.trigger(0,a.sequence,1.f).result==Result::stale);
    assert(r.trigger(0,b.sequence,1.f).result==Result::accepted);
    assert(r.render(l.data(),rr.data(),64));r.collect();assert(r.ownedBytes()==1024);
    for(std::size_t i=0;i<Runtime::capacity;++i)assert(r.trigger(0,b.sequence,1.f).result==Result::accepted);
    assert(r.trigger(0,b.sequence,1.f).result==Result::full);r.stopAll();
    for(int i=0;i<4;++i)assert(r.render(l.data(),rr.data(),64));
    assert(r.status(s)&&s.active==0);
    auto t=r.trigger(0,b.sequence,1.f);assert(t.result==Result::accepted);
    assert(r.render(l.data(),rr.data(),64));assert(r.status(s)&&s.active==1&&s.lastTrigger[0]==t.sequence);
    r.stopAll();auto post=r.trigger(0,b.sequence,1.f);assert(post.result==Result::accepted);
    assert(r.render(l.data(),rr.data(),64));assert(r.status(s)&&s.active==1&&s.lastTrigger[0]==post.sequence);
    auto oldEpoch=r.epoch();r.invalidate();
    assert(r.status(s)&&!s.active&&s.epoch!=oldEpoch);
    assert(r.trigger(0,b.sequence,1.f).result==Result::stale);
    auto delayed=clip();assert(r.assign(0,delayed,oldEpoch).result==Result::stale);
    assert(r.render(l.data(),rr.data(),64)&&l[10]==0.f);
    auto fresh=clip();auto latest=r.assign(0,fresh,r.epoch());assert(latest.result==Result::accepted);
    assert(r.trigger(0,latest.sequence,1.f).result==Result::accepted);
    r.invalidate();assert(r.render(l.data(),rr.data(),64)&&l[10]==0.f);
    assert(r.status(s)&&!s.active);
    auto bad=clip(5.f);assert(r.assign(0,bad).result==Result::invalid&&r.generation(0)==latest.sequence);
    Runtime::Clip big{std::vector<float>(2048),std::vector<float>(2048)};assert(r.assign(0,big).result==Result::budget);
    for(int i=0;i<2000;++i){auto x=clip();assert(r.assign(0,x).result==Result::accepted);assert(r.render(l.data(),rr.data(),64));r.collect();assert(r.ownedBytes()==1024);assert(r.clear(0).result==Result::accepted);assert(r.render(l.data(),rr.data(),64));r.collect();assert(r.ownedBytes()==0);}
    r.resetQuiescent();assert(r.ownedBytes()==0&&r.status(s)&&!s.active);assert(r.trigger(0,b.sequence,1.f).result==Result::stale);
    const auto lastPad=Runtime::padCount-1;
    auto upperClip=clip();
    const auto high=r.assign(lastPad,upperClip);
    assert(high.result==Result::accepted);
    const auto highTrigger=r.trigger(lastPad,high.sequence,1.f);
    assert(highTrigger.result==Result::accepted);
    assert(r.render(l.data(),rr.data(),64));
    assert(r.status(s)&&s.active==(1u<<lastPad)&&s.lastTrigger[lastPad]==highTrigger.sequence);
    // A full PCM bank must recover without needing a second bank's memory.
    Runtime tight(1024,4);auto one=clip();auto first=tight.assign(0,one);
    assert(first.result==Result::accepted&&tight.ownedBytes()==1024);
    assert(tight.render(l.data(),rr.data(),64));
    tight.invalidate();tight.collect();assert(tight.ownedBytes()==1024);
    std::size_t available=123;
    assert(!tight.preparationBudget(tight.epoch(),available)&&available==123);
    assert(tight.render(l.data(),rr.data(),64));
    assert(tight.preparationBudget(tight.epoch(),available)&&available==1024&&tight.ownedBytes()==0);
    assert(!tight.preparationBudget(tight.epoch()-1,available));
    auto next=clip();assert(tight.assign(0,next,tight.epoch()).result==Result::accepted);
    assert(tight.render(l.data(),rr.data(),64));
    assert(tight.trigger(0,first.sequence,1.f).result==Result::stale);
    // A worker-sealed clip remains exclusively owned until accepted, even
    // after budget/stale rejection. Its samples are checked before publication.
    {
        Runtime sealed(1024,4);
        auto invalid=clip(5.f);
        auto rejected=Runtime::ValidatedClip::seal(invalid);
        assert(!rejected&&invalid.left.size()==128);
        auto original=clip(.75f);
        auto prepared=Runtime::ValidatedClip::seal(original);
        assert(prepared);
        Runtime::ValidatedClip empty;
        assert(sealed.assign(0,empty,sealed.epoch()).result==Result::invalid);
        assert(sealed.assign(0,prepared,sealed.epoch()+1).result==Result::stale&&prepared);
        auto assigned=sealed.assign(0,prepared,sealed.epoch());
        assert(assigned.result==Result::accepted&&!prepared);
        assert(sealed.trigger(0,assigned.sequence,1.f).result==Result::accepted);
        assert(sealed.render(l.data(),rr.data(),64)&&l[10]==.75f&&rr[10]==-.75f);
        auto other=clip();
        auto nextPrepared=Runtime::ValidatedClip::seal(other);
        assert(sealed.assign(0,nextPrepared,sealed.epoch()).result==Result::budget&&nextPrepared);
        assert(sealed.clear(0).result==Result::accepted);
        assert(sealed.render(l.data(),rr.data(),64));
        sealed.collect();
        assert(sealed.assign(0,nextPrepared,sealed.epoch()).result==Result::accepted&&!nextPrepared);
    }
    // Retired leases can outlive the first epoch ACK if pending old
    // commands exceed the callback's bounded drain.
    {
        Runtime banked(2048,4);
        auto x=clip();auto old=banked.assign(0,x);
        assert(old.result==Result::accepted);
        assert(banked.render(l.data(),rr.data(),64));
        for(std::size_t i=0;i<Runtime::maxPerBlock+1;++i)
            assert(banked.trigger(0,old.sequence,1.f).result==Result::accepted);
        auto y=clip();assert(banked.assign(0,y).result==Result::accepted);
        banked.invalidate();
        std::size_t bytes=0;
        assert(!banked.preparationBudget(banked.epoch(),bytes));
        assert(banked.render(l.data(),rr.data(),64));
        assert(!banked.preparationBudget(banked.epoch(),bytes));
        assert(banked.render(l.data(),rr.data(),64));
        assert(banked.preparationBudget(banked.epoch(),bytes)&&bytes==2048);
        banked.invalidate();
        assert(banked.preparationBudget(banked.epoch(),bytes)&&bytes==2048);
    }
    {
        Runtime looping(8192,4);auto sample=clip();auto assigned=looping.assign(0,sample);
        auto first=looping.trigger(0,assigned.sequence,1.f,true);
        assert(first.result==Result::accepted);
        for(int i=0;i<9;++i)assert(looping.render(l.data(),rr.data(),64)&&l[63]==.25f);
        assert(looping.status(s)&&s.active==1&&s.lastTrigger[0]==first.sequence);
        auto off=looping.trigger(0,assigned.sequence,1.f,true);
        assert(off.result==Result::accepted&&looping.render(l.data(),rr.data(),64));
        assert(looping.status(s)&&!s.active&&s.lastTrigger[0]==off.sequence);
        // Two queued hits before readback must cancel, not duplicate voices.
        assert(looping.trigger(0,assigned.sequence,1.f,true).result==Result::accepted);
        assert(looping.trigger(0,assigned.sequence,1.f,true).result==Result::accepted);
        assert(looping.render(l.data(),rr.data(),64)&&looping.status(s)&&!s.active);
        assert(looping.trigger(0,assigned.sequence,1.f,true).result==Result::accepted);
        looping.stopAll();assert(looping.render(l.data(),rr.data(),64)&&looping.status(s)&&!s.active);
        assert(looping.trigger(0,assigned.sequence,1.f,true).result==Result::accepted);
        assert(looping.render(l.data(),rr.data(),64)&&looping.status(s)&&s.active==1);
        looping.invalidate();assert(looping.render(l.data(),rr.data(),64)&&looping.status(s)&&!s.active);
        looping.collect();assert(looping.ownedBytes()==0);
    }
    // Loop mode edits use STOP before changing metadata. Empty/stale pads
    // must remain editable indefinitely, including without an AUDIO callback.
    {
        Runtime offline(8192,4);
        for(std::size_t i=0;i<Runtime::capacity*4;++i){
            auto stopped=offline.stop(i%Runtime::padCount);
            assert(stopped.result==Result::accepted&&stopped.sequence==0);
        }
        assert(!offline.hasWork());
        auto a=clip(.25f);auto b=clip(.5f);
        auto first=offline.assign(0,a),second=offline.assign(1,b);
        assert(first.result==Result::accepted&&second.result==Result::accepted);
        assert(offline.trigger(0,first.sequence,1.f,true).result==Result::accepted);
        assert(offline.trigger(1,second.sequence,1.f,true).result==Result::accepted);
        assert(offline.render(l.data(),rr.data(),64)&&l[63]==.75f);
        assert(offline.status(s)&&s.active==3);
        // Explicit stop on one pad is ordered and leaves the other looping.
        auto stopped=offline.stop(0);
        assert(stopped.result==Result::accepted&&stopped.sequence>0);
        assert(offline.render(l.data(),rr.data(),64)&&l[63]==.5f);
        assert(offline.status(s)&&s.active==2);
        auto replacement=clip(.125f);
        auto assigned=offline.assign(1,replacement);
        assert(assigned.result==Result::accepted);
        // Replacement stops the old looping voice, never auto-starts.
        assert(offline.render(l.data(),rr.data(),64)&&l[63]==0.f);
        assert(offline.status(s)&&s.active==0);
        offline.collect();
        assert(offline.trigger(1,assigned.sequence,1.f,true).result==Result::accepted);
        assert(offline.render(l.data(),rr.data(),64)&&l[63]==.125f);
        assert(offline.clear(1).result==Result::accepted);
        // The clear already carries its ordered stop.
        for(std::size_t i=0;i<Runtime::capacity*2;++i)
            assert(offline.stop(1).result==Result::accepted);
        assert(offline.render(l.data(),rr.data(),64)&&l[63]==0.f);
        assert(offline.status(s)&&s.active==0);
        offline.invalidate();
        for(std::size_t i=0;i<Runtime::capacity*2;++i)
            assert(offline.stop(0).result==Result::accepted);
        assert(offline.render(l.data(),rr.data(),64)&&l[63]==0.f);
        offline.collect();assert(offline.ownedBytes()==0);
        auto fresh=clip();auto next=offline.assign(0,fresh);
        assert(next.result==Result::accepted);
        assert(offline.render(l.data(),rr.data(),64));
        // An actual queued voice still needs ordered admission; an empty pad
        // does not compete with it for the final slot.
        for(std::size_t i=0;i<Runtime::capacity;++i)
            assert(offline.trigger(0,next.sequence,1.f,true).result==Result::accepted);
        assert(offline.stop(1).result==Result::accepted);
        assert(offline.stop(0).result==Result::full);
        offline.stopAll();
        for(std::size_t i=0;i<Runtime::capacity/Runtime::maxPerBlock;++i)
            assert(offline.render(l.data(),rr.data(),64)&&l[63]==0.f);
        assert(offline.status(s)&&s.active==0);
    }
    // Streamed device-rate PCM: bounded prefix + paged read-ahead, exact
    // sample-period loop, immediate retrigger and isolation on a stalled disk.
    {
        using Stream=armix::soundpad::StreamCache;
        constexpr auto frames=Stream::pageFrames*7+19;
        auto cache=std::make_shared<Stream>(frames);
        const auto sample=[](std::size_t pos){return Stream::Frame{float(pos%127)/128.f,-float(pos%127)/128.f};};
        auto fill=[&](std::size_t start,std::size_t count,Stream::Frame* dst){
            for(std::size_t i=0;i<count;++i)dst[i]=sample(start+i);
            return true;
        };
        std::vector<Stream::Frame> prefix(Stream::prefixFrames);
        assert(fill(0,prefix.size(),prefix.data())&&cache->appendPrefix(prefix.data(),prefix.size()));
        Runtime streamed(sizeof(Stream)+8192,4);
        Runtime::Clip longClip;longClip.stream=cache;
        auto a=streamed.assign(0,longClip);assert(a.result==Result::accepted&&streamed.ownedBytes()==sizeof(Stream));
        Runtime::Clip duplicate;duplicate.stream=cache;
        assert(streamed.assign(1,duplicate).result==Result::invalid);
        assert(streamed.trigger(0,a.sequence,1.f,true).result==Result::accepted);
        for(std::size_t offset=0;offset<frames*2;offset+=64){
            assert(streamed.render(l.data(),rr.data(),64));
            while(cache->serviceOne(fill)){}
            for(std::size_t i=0;i<64;++i){
                const auto pos=(offset+i)%frames;
                if(pos>=4){assert(l[i]==sample(pos).l&&rr[i]==sample(pos).r);}
            }
        }
        assert(streamed.status(s)&&s.active==1&&!s.streamFaults);
        assert(streamed.trigger(0,a.sequence,1.f,true).result==Result::accepted);
        assert(streamed.render(l.data(),rr.data(),64)&&streamed.status(s)&&!s.active);
        // A fresh long stream with no worker service faults locally after
        // prefix exhaustion while a resident loop continues normally.
        auto stalled=std::make_shared<Stream>(frames);
        assert(stalled->appendPrefix(prefix.data(),prefix.size()));
        assert(streamed.clear(0).result==Result::accepted);
        assert(streamed.render(l.data(),rr.data(),64));streamed.collect();
        Runtime::Clip disk;disk.stream=stalled;
        auto b=streamed.assign(0,disk);assert(b.result==Result::accepted);
        auto resident=clip(.25f);auto c=streamed.assign(1,resident);assert(c.result==Result::accepted);
        assert(streamed.trigger(0,b.sequence,1.f,true).result==Result::accepted);
        assert(streamed.trigger(1,c.sequence,1.f,true).result==Result::accepted);
        for(std::size_t i=0;i<Stream::prefixFrames/64+2;++i)assert(streamed.render(l.data(),rr.data(),64));
        assert(streamed.status(s)&&s.active==2&&s.streamFaults==1&&l[63]==.25f);
        streamed.invalidate();assert(streamed.render(l.data(),rr.data(),64));
        streamed.collect();assert(streamed.ownedBytes()==0&&streamed.status(s)&&!s.active&&!s.streamFaults);
    }
    // Real temporary-file IO on a separate worker. Deliberately seek and
    // jump over pages while the render owner holds a page lease; verify
    // every delivered frame, bounded misses, cleanup and no cross-thread
    // writes to a leased page. The waits below are TEST ONLY, never AUDIO.
    {
        using Cache=armix::soundpad::StreamCache;
        constexpr std::size_t length=Cache::pageFrames*9+33;
        auto cache=std::make_unique<Cache>(length);
        auto* file=std::tmpfile();assert(file);
        auto sample=[](std::size_t i){return Cache::Frame{float(i%251)/256.f,-float(i%251)/256.f};};
        std::vector<Cache::Frame> page(Cache::pageFrames);
        for(std::size_t start=0;start<length;start+=Cache::pageFrames){
            const auto n=std::min(Cache::pageFrames,length-start);
            for(std::size_t i=0;i<n;++i)page[i]=sample(start+i);
            if(start<Cache::prefixFrames)assert(cache->appendPrefix(page.data(),n));
            else assert(std::fwrite(page.data(),sizeof(Cache::Frame),n,file)==n);
        }
        assert(std::fflush(file)==0);
        std::atomic<bool> finish{false};
        std::thread worker([&]{
            while(!finish.load(std::memory_order_acquire)){
                if(!cache->serviceOne([&](std::size_t start,std::size_t n,Cache::Frame* dst){
                    return std::fseek(file,static_cast<long>((start-Cache::prefixFrames)*sizeof(Cache::Frame)),SEEK_SET)==0&&
                        std::fread(dst,sizeof(Cache::Frame),n,file)==n;
                }))std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
        });
        {
            Cache::Cursor cursor;
            for(std::size_t n=0;n<256;++n){
                const auto position=n%7==0?0:Cache::prefixFrames+((n*12289)%(length-Cache::prefixFrames));
                cache->request(position);
                Cache::Frame actual;
                bool received=false;
                for(int retry=0;retry<4000&&!received;++retry){
                    received=cursor.read(*cache,position,actual);
                    if(!received)std::this_thread::sleep_for(std::chrono::microseconds(50));
                }
                const auto expected=sample(position);
                assert(received&&actual.l==expected.l&&actual.r==expected.r);
                // Consecutive data must remain exact while worker fills.
                for(std::size_t i=1;i<16&&position+i<length;++i){
                    if(!cursor.read(*cache,position+i,actual))break;
                    const auto e=sample(position+i);assert(actual.l==e.l&&actual.r==e.r);
                }
            }
        }
        cache->deactivate();finish.store(true,std::memory_order_release);worker.join();
        assert(!cache->failed());assert(std::fclose(file)==0);
    }
    Runtime concurrent(128*1024,4);std::atomic<bool> done{false};
    std::thread audio([&]{std::array<float,64> x{},y{};while(!done.load())concurrent.render(x.data(),y.data(),64);for(int i=0;i<8;++i)concurrent.render(x.data(),y.data(),64);});
    for(int i=0;i<10000;++i){auto x=clip();auto p=concurrent.assign(i%Runtime::padCount,x);if(p.result==Result::accepted)concurrent.trigger(i%Runtime::padCount,p.sequence,.5f);else assert(p.result==Result::full||p.result==Result::budget);if(i%17==0)concurrent.stopAll();if(i%29==0)concurrent.invalidate();concurrent.collect();}
    done.store(true);audio.join();concurrent.collect();concurrent.resetQuiescent();assert(concurrent.ownedBytes()==0);
}
