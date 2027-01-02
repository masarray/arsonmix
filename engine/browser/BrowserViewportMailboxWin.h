// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32)
#include "BrowserPcmMailboxWin.h"
#include <new>
#include <cstddef>
namespace armix::browser {
// Message-thread-only viewport transport. Separate from the realtime PCM
// mailbox. Fixed-size shared ABI, no pointers, no cross-process window parent.
struct BrowserViewportMailbox final {
    static constexpr LONG64 signature=0x41524d4958565058LL;
    static constexpr int maxWidth=4096,maxHeight=2160,capacity=128,textSize=2048;
    // Existing stage mailbox field, append-only values (1..5 remain startup).
    static constexpr LONG64 rendererUnresponsiveStage=6,rendererTerminatedStage=7;
    static constexpr bool rendererFailed(LONG64 stage)noexcept{
        return stage==rendererUnresponsiveStage||stage==rendererTerminatedStage;
    }
    enum class Op:std::uint32_t {navigate,back,forward,reload,mouseMove,mouseDown,mouseUp,mouseLeave,wheel,key,focus,zoom,pauseMedia,setAdFilter,toggleMedia,probeAdPage,scriptPolicy,cookiePolicy,phishingPolicy,siteMasterPolicy};
    // Extend the key event in place. Older hosts still send phase=0, and
    // new hosts only send Win32 phases after the broker advertises support.
    enum class KeyPhase:int {legacy,down,text,up};
    static constexpr LONG64 nativeKeyProtocol=2;
    static constexpr LONG64 pauseMediaProtocol=4; // appended event; mailbox layout is unchanged
    static constexpr LONG64 adFilterProtocol=8,adFilterEnabled=16,adFilterPending=32,adFilterFailed=64;
    // Append-only capability and outcome bits; no shared ABI layout change.
    static constexpr LONG64 mediaToggleProtocol=128, mediaStateMask=7LL<<8;
    static constexpr LONG64 adPageScriptRegistered=1LL<<12; // in reserved ready flag space, no mailbox layout change
    static constexpr int mediaTokenShift=16;
    static constexpr LONG64 mediaTokenMask=0x7fffffffLL<<mediaTokenShift;
    // Network cancellation receipts are optional and use unused ready bits.
    // Old hosts ignore them; old brokers never advertise the capability.
    static constexpr LONG64 adNetworkReceiptProtocol=1LL<<13;
    static constexpr int adNetworkCountShift=47;
    static constexpr LONG64 adNetworkCountMax=0xffff;
    static constexpr LONG64 adNetworkCountMask=adNetworkCountMax<<adNetworkCountShift;
    // Bounded, on-demand receipt for the current document. Not an ad count.
    static constexpr LONG64 adPageReceiptProtocol=1LL<<11;
    static constexpr LONG64 adPageExecuted=1LL<<14,adPageDescriptorsRemoved=1LL<<15;
    static constexpr LONG64 adPageResultMask=adPageExecuted|adPageDescriptorsRemoved;
    static_assert((adNetworkCountMask&mediaTokenMask)==0);
    static_assert(((adPageReceiptProtocol|adPageResultMask)&
        (nativeKeyProtocol|pauseMediaProtocol|adFilterProtocol|adFilterEnabled|
         adFilterPending|adFilterFailed|mediaToggleProtocol|mediaStateMask|
         adPageScriptRegistered|adNetworkReceiptProtocol|mediaTokenMask|adNetworkCountMask))==0);
    // Optional broker capability; never part of the network count or media token.
    // No ABI layout change. Older hosts treat ready as a bitset/nonzero.
    static constexpr LONG64 adSitePolicyProtocol = (-9223372036854775807LL - 1LL);
    static_assert((adSitePolicyProtocol & (adNetworkCountMask|mediaTokenMask|adPageResultMask)) == 0);
    enum class MediaState : int { idle,pending,playing,paused,unavailable,blocked };
    static constexpr LONG64 mediaStateBits(MediaState state) noexcept {
        return static_cast<LONG64>(state)<<8;
    }
    struct Event {Op op{};int a{},b{},c{},d{},modifiers{};char text[textSize]{};};
    alignas(64) volatile LONG64 magic{},geometry{},visible{},closing{},ready{},frameSerial{},read{},write{},startupStage{},heartbeat{},zoomPercent{};
    // Occupies existing alignment padding (legacy frameBusy offset verified below).
    // Broker-only receipt: low byte state, high bits opaque positive request token.
    enum class ScriptPolicy : std::uint8_t { unsupported=0, available=1, allowed=2, blocked=3, rejected=4 };
    static constexpr LONG64 scriptPolicyReceipt(int token,ScriptPolicy value) noexcept {
        return (LONG64(token)<<8)|static_cast<LONG64>(value);
    }
    volatile LONG64 scriptPolicyAck{};
    // Global Chromium profile preference (not an effective per-site cookie verdict).
    enum class CookiePolicy : std::uint8_t { unsupported=0, available=1, normal=2, blocked=3,
                                             lockedNormal=4, lockedBlocked=5, rejected=6 };
    static constexpr LONG64 cookiePolicyReceipt(int token,CookiePolicy value) noexcept {
        return (LONG64(token)<<8)|static_cast<LONG64>(value);
    }
    volatile LONG64 cookiePolicyAck{};
    enum class PhishingPolicy : std::uint8_t { unsupported=0,available=1,enabled=2,disabled=3,rejected=4 };
    static constexpr LONG64 phishingPolicyReceipt(int token,PhishingPolicy value) noexcept {return (LONG64(token)<<8)|static_cast<LONG64>(value);}
    volatile LONG64 phishingPolicyAck{};
    // Browser-generation scriptlet outcome, independent of the legacy JS shim receipt.
    enum class EarlyScriptlet : LONG64 { unsupported=0,launchOff=1,waiting=2,noRules=3,executed=4,failed=5 };
    volatile LONG64 earlyScriptletAck{};
    // Optional token-bound current-site ad protection receipt, occupies the final
    // eight bytes of the legacy prefix padding. Never a claim about cookies or fingerprinting.
    enum class SiteMaster : std::uint8_t { unsupported=0,available=1,inheritedOff=2,inheritedOn=3,explicitOff=4,explicitOn=5,pending=6,failed=7,rejected=8 };
    static constexpr LONG64 siteMasterReceipt(int token,SiteMaster value) noexcept {return (LONG64(token)<<8)|static_cast<LONG64>(value);}
    volatile LONG64 siteMasterAck{};
    alignas(64) volatile LONG frameBusy{};
    int frameWidth{},frameHeight{};
    char url[textSize]{};
    Event events[capacity]{};
    alignas(64) std::uint32_t pixels[maxWidth*maxHeight]{};
    static LONG64 load(volatile LONG64& n)noexcept{return InterlockedCompareExchange64(&n,0,0);}
    static void store(volatile LONG64& n,LONG64 v)noexcept{InterlockedExchange64(&n,v);}
    bool tryFrame()noexcept{return InterlockedCompareExchange(&frameBusy,1,0)==0;}
    void releaseFrame()noexcept{InterlockedExchange(&frameBusy,0);}
    void resize(int w,int h,int scale1000)noexcept{
        w=std::clamp(w,1,maxWidth);h=std::clamp(h,1,maxHeight);
        scale1000=std::clamp(scale1000,500,3000);
        scale1000=std::min({scale1000,maxWidth*1000/w,maxHeight*1000/h});
        const auto next=(LONG64(scale1000)<<32)|(LONG64(h)<<16)|w;
        if(load(geometry)!=next)store(geometry,next);
    }
    bool push(const Event& e)noexcept{
        const auto w=load(write),r=load(read);
        // Reserve room for ordered clicks, focus, keyboard and navigation.
        if(w<r||w-r>=capacity||(e.op==Op::mouseMove&&w-r>=capacity-16))return false;
        events[static_cast<unsigned>(w)%capacity]=e;
        store(write,w+1);return true;
    }
    bool pop(Event& e)noexcept{
        const auto r=load(read),w=load(write);
        if(r>=w||r<0||w-r>capacity)return false;
        e=events[static_cast<unsigned>(r)%capacity];
        store(read,r+1);return true;
    }
};
// The old ABI's aligned prefix, compile-only; check on the actual compiler
// rather than assuming how MSVC applies alignas to multiple declarators.
struct BrowserViewportLegacyPrefix {
    alignas(64) volatile LONG64 magic{},geometry{},visible{},closing{},ready{},frameSerial{},read{},write{},startupStage{},heartbeat{},zoomPercent{};
    alignas(64) volatile LONG frameBusy{};
};
static_assert(offsetof(BrowserViewportMailbox,frameBusy)==offsetof(BrowserViewportLegacyPrefix,frameBusy));
class BrowserViewportMapping final {
public:
    BrowserViewportMapping()=default;
    BrowserViewportMapping(const BrowserViewportMapping&)=delete;
    BrowserViewportMapping& operator=(const BrowserViewportMapping&)=delete;
    ~BrowserViewportMapping(){close();}
    bool create(const wchar_t* name)noexcept{
        close();handle_=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(BrowserViewportMailbox),name);
        if(!handle_||GetLastError()==ERROR_ALREADY_EXISTS){close();return false;}
        if(!map())return false;
        new(view_) BrowserViewportMailbox{};
        view_->resize(800,600,1000);
        BrowserViewportMailbox::store(view_->magic,BrowserViewportMailbox::signature);
        return true;
    }
    bool open(const wchar_t* name)noexcept{
        close();handle_=OpenFileMappingW(FILE_MAP_READ|FILE_MAP_WRITE,FALSE,name);
        if(!handle_||!map()||BrowserViewportMailbox::load(view_->magic)!=BrowserViewportMailbox::signature){close();return false;}
        return true;
    }
    BrowserViewportMailbox* get()const noexcept{return view_;}
    void close()noexcept{if(view_)UnmapViewOfFile(view_);if(handle_)CloseHandle(handle_);view_=nullptr;handle_=nullptr;}
private:
    bool map()noexcept{
        view_=static_cast<BrowserViewportMailbox*>(MapViewOfFile(handle_,FILE_MAP_READ|FILE_MAP_WRITE,0,0,sizeof(BrowserViewportMailbox)));
        if(!view_){close();return false;}return true;
    }
    HANDLE handle_{};BrowserViewportMailbox* view_{};
};
}
#endif
