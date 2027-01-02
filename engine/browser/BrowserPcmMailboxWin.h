// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <cstddef>
#include "BrowserPcmTimeline.h"
#include <type_traits>
#include "BrowserPcmSource.h"

namespace armix::browser {
// Windows-only, same-machine SPSC shared memory. No pointers, handles,
// std::atomic object lifetime or process-local allocator in the wire ABI.
// Exactly one writer and one reader. Parent creates a fresh session mapping
// and owns its lifetime; child maps it once before audio starts. Win32
// interlocked operations provide cross-process publication and alignment.
// No lock, wait or allocation on push/pump. Producer signals only after publication.
struct BrowserPcmMailbox final {
    static constexpr LONG64 signature=0x41524d495850434dLL;
    static constexpr LONG64 continuitySignature=0x41524d43544c4d31LL;
    static constexpr LONG64 notificationHostSignature=0x41524d50434d4831LL;
    static constexpr LONG64 notificationSignature=0x41524d50434d4e31LL;
    static constexpr unsigned slots=32, packetFrames=480;
    struct Packet {
        LONG64 generation{};
        std::uint32_t frames{};
        float left[packetFrames]{},right[packetFrames]{};
        // Existing tail padding; legacy readers ignore it.
        std::uint32_t gapBeforeFrames{};
    };
    alignas(64) volatile LONG64 magic{};
    alignas(64) volatile LONG64 stream{};
    alignas(64) volatile LONG64 write{};
    alignas(64) volatile LONG64 read{};
    alignas(64) volatile LONG64 dropped{};
    // Existing alignment padding. Preserve the v1 mapping dimensions and all
    // preceding offsets so legacy runtime/host pairings remain functional.
    volatile LONG64 continuityMagic{};
    BrowserPcmTimeline timeline{}; // producer-owned, initialized by mapping creator
    // Remaining existing header padding; no wire size/offset change.
    alignas(8) volatile LONG64 notificationMagic{};
    volatile LONG64 capturePriority{}; // 0 legacy/unavailable, 1 elevated, -1 failed
    volatile LONG64 pressureAtMs{};
    alignas(64) Packet packets[slots]{};

    static LONG64 load(volatile LONG64& v) noexcept {
        return InterlockedCompareExchange64(&v,0,0);
    }
    void initialize() noexcept {
        // Only before the child opens this brand-new mapping.
        InterlockedExchange64(&magic,signature);
    }
    bool valid() noexcept {return load(magic)==signature;}
    void transition(bool active) noexcept {
        // Lifecycle notifications may originate on a different CEF thread.
        auto old=load(stream);
        for(;;) {
            const auto next=static_cast<LONG64>(
                ((static_cast<std::uint64_t>(old)+2u)&~std::uint64_t{1})|
                std::uint64_t(active));
            const auto actual=InterlockedCompareExchange64(&stream,next,old);
            if(actual==old)return;
            old=actual;
        }
    }
    unsigned push(const float* const* pcm,int frames,std::int64_t ptsMs=-1) noexcept {
        const auto state=load(stream);
        if(!(state&1)||!pcm||!pcm[0]||!pcm[1]||frames<=0||frames>4800)return 0;
        timeline.capture(static_cast<std::uint64_t>(state),frames,ptsMs);
        const bool reportedGap=timeline.pendingFrames!=0;
        if(load(continuityMagic)!=continuitySignature)InterlockedExchange64(&continuityMagic,continuitySignature);
        unsigned offset=0;
        const auto count=static_cast<unsigned>(frames);
        while(offset<count) {
            const auto w=load(write),r=load(read);
            if(w<r||w-r>=slots||load(stream)!=state)break;
            auto& p=packets[static_cast<unsigned>(w)%slots];
            const auto n=std::min(packetFrames,count-offset);
            p.generation=state;p.frames=n;p.gapBeforeFrames=timeline.pendingFrames;
            std::memcpy(p.left,pcm[0]+offset,n*sizeof(float));
            std::memcpy(p.right,pcm[1]+offset,n*sizeof(float));
            InterlockedExchange64(&write,w+1);
            timeline.published();offset+=n;
        }
        if(offset<count){timeline.lost(count-offset);InterlockedExchangeAdd64(&dropped,count-offset);}
        // 60 ms of queued transport or a concrete loss is a pressure hint,
        // not a driver-xrun claim. Only the CEF visual owner acts on this.
        const auto w=load(write),r=load(read);
        if(reportedGap||offset<count||(w>=r&&w-r>=6))markPressure(GetTickCount64());
        return offset;
    }
    void markPressure(std::uint64_t now)noexcept {InterlockedExchange64(&pressureAtMs,static_cast<LONG64>(now));}
    // Consumer only, at device epoch changes while producer may continue.
    void discardQueued() noexcept {InterlockedExchange64(&read,load(write));}
    // Only one consumer owns observed and the source producer interface.
    // Bounded even if producer is faster. A generation change immediately
    // invalidates previously queued PCM. A dead process is handled by the
    // owner calling stop(), not by guessing from silence.
    unsigned pump(BrowserPcmSource& source,LONG64& observed) noexcept {
        const auto state=load(stream);
        if(state!=observed){
            source.stop();
            if(state&1)source.start(2,48000);
            observed=state;
        }
        unsigned copied=0;
        for(unsigned i=0;i<slots;++i){
            const auto r=load(read),w=load(write);
            if(r>=w||r<0||w-r>slots||load(stream)!=state)break;
            const auto& p=packets[static_cast<unsigned>(r)%slots];
            if((state&1)&&p.generation==state&&p.frames>0&&p.frames<=packetFrames){
                const float* pcm[]={p.left,p.right};
                // Do not retire a packet unless its complete stereo payload
                // fits. The next bounded worker pump retries; stale/inactive
                // generations still retire below, so stop/restart cannot hang.
                const auto gap=load(continuityMagic)==continuitySignature?p.gapBeforeFrames:0u;
                const auto result=source.admitPacket(pcm,static_cast<int>(p.frames),gap);
                if(result==BrowserPcmSource::PacketAdmission::Backpressure)break;
                if(result==BrowserPcmSource::PacketAdmission::Accepted)copied+=p.frames;
            }
            InterlockedExchange64(&read,r+1);
        }
        if(load(stream)!=state)source.stop();
        return copied;
    }
};
static_assert(std::is_standard_layout_v<BrowserPcmMailbox>);
static_assert(alignof(BrowserPcmMailbox)>=64);
static_assert(sizeof(BrowserPcmMailbox::Packet)==3856);
static_assert(offsetof(BrowserPcmMailbox::Packet,left)==12);
static_assert(offsetof(BrowserPcmMailbox::Packet,right)==1932);
static_assert(offsetof(BrowserPcmMailbox::Packet,gapBeforeFrames)==3852);
static_assert(offsetof(BrowserPcmMailbox,stream)==64);
static_assert(offsetof(BrowserPcmMailbox,write)==128);
static_assert(offsetof(BrowserPcmMailbox,read)==192);
static_assert(offsetof(BrowserPcmMailbox,dropped)==256);
static_assert(offsetof(BrowserPcmMailbox,continuityMagic)==264);
static_assert(offsetof(BrowserPcmMailbox,notificationMagic)==296);
static_assert(offsetof(BrowserPcmMailbox,capturePriority)==304);
static_assert(offsetof(BrowserPcmMailbox,pressureAtMs)==312);
static_assert(offsetof(BrowserPcmMailbox,packets)==320);
static_assert(sizeof(BrowserPcmMailbox)==123712);

class BrowserPcmMapping final {
public:
    BrowserPcmMapping()=default;
    BrowserPcmMapping(const BrowserPcmMapping&)=delete;
    BrowserPcmMapping& operator=(const BrowserPcmMapping&)=delete;
    ~BrowserPcmMapping(){close();}
    bool create(const wchar_t* name) noexcept {
        close();
        handle_=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,
                                  0,sizeof(BrowserPcmMailbox),name);
        if(!handle_||GetLastError()==ERROR_ALREADY_EXISTS){close();return false;}
        if(!map())return false;
        // Pagefile-backed new mappings start zeroed.
        new(view_) BrowserPcmMailbox{};
        view_->initialize();
        // Optional notification; old runtimes and denied event access use the
        // existing bounded timer fallback. Failure never prevents audio.
        wchar_t eventName[MAX_PATH]{};
        if(makeEventName(name,eventName)){
            event_=CreateEventW(nullptr,FALSE,FALSE,eventName);
            if(event_&&GetLastError()==ERROR_ALREADY_EXISTS){CloseHandle(event_);event_=nullptr;}
            if(event_)InterlockedExchange64(&view_->notificationMagic,BrowserPcmMailbox::notificationHostSignature);
        }
        return true;
    }
    bool open(const wchar_t* name) noexcept {
        close();
        handle_=OpenFileMappingW(FILE_MAP_WRITE|FILE_MAP_READ,FALSE,name);
        if(!handle_||!map()||!view_->valid()){close();return false;}
        wchar_t eventName[MAX_PATH]{};
        const auto notice=BrowserPcmMailbox::load(view_->notificationMagic);
        if((notice==BrowserPcmMailbox::notificationHostSignature||notice==BrowserPcmMailbox::notificationSignature)&&
           makeEventName(name,eventName))event_=OpenEventW(EVENT_MODIFY_STATE|SYNCHRONIZE,FALSE,eventName);
        return true;
    }
    BrowserPcmMailbox* get()const noexcept{return view_;}
    HANDLE readyEvent()const noexcept{return event_;}
    void close()noexcept {
        if(event_)CloseHandle(event_);
        event_=nullptr;
        if(view_)UnmapViewOfFile(view_);
        if(handle_)CloseHandle(handle_);
        view_=nullptr;handle_=nullptr;
    }
private:
    static bool makeEventName(const wchar_t* name,wchar_t (&out)[MAX_PATH]) noexcept {
        if(!name)return false;
        constexpr wchar_t suffix[]=L".ready";
        std::size_t n=0;while(n<MAX_PATH&&name[n])++n;
        if(n+sizeof(suffix)/sizeof(wchar_t)>MAX_PATH)return false;
        std::copy_n(name,n,out);std::copy_n(suffix,sizeof(suffix)/sizeof(wchar_t),out+n);
        return true;
    }
    bool map() noexcept {
        view_=static_cast<BrowserPcmMailbox*>(MapViewOfFile(handle_,
            FILE_MAP_WRITE|FILE_MAP_READ,0,0,sizeof(BrowserPcmMailbox)));
        if(!view_){close();return false;}return true;
    }
    HANDLE handle_=nullptr,event_=nullptr;
    BrowserPcmMailbox* view_=nullptr;
};
} // namespace armix::browser
#endif

