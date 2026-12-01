// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_core/juce_core.h>
#include "../../engine/midi/MidiEndpointPump.h"
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <mmddk.h>
#if defined(_MSC_VER)
#pragma comment(lib, "winmm.lib")
#endif
#endif

namespace armix::midi {
struct DeviceIdentity {
    juce::String name,identifier;
    // Only a Windows device interface path can authorize automatic reopen.
    // Fallback human-readable names require explicit Enable, never guessing.
    bool stable()const noexcept{return identifier.startsWith("winmm-interface:");}
};
inline bool sameDevice(const DeviceIdentity& a,const DeviceIdentity& b){
    return a.identifier==b.identifier&&a.name==b.name;
}
// JUCE 8.0.15's MidiDeviceListConnectionBroadcaster explicitly asserts
// message-thread access in getAvailableDevices()/openDevice(). Those calls
// cannot safely move to a worker. On the Windows product use WinMM directly,
// on the dedicated I/O owner; JUCE remains the mixer/UI host. No MIDI API
// is called by the realtime audio callback or the WinMM callback.
class PlatformMidiInputEndpoint final {
#if defined(_WIN32)
    struct ScanRow {UINT index=0;DeviceIdentity info;};
    struct CallbackLease {std::shared_ptr<EndpointInbox> inbox;};
    HMIDIIN input_=nullptr;
    std::unique_ptr<CallbackLease> lease_;
    explicit PlatformMidiInputEndpoint(std::shared_ptr<EndpointInbox> q)
        :lease_(std::make_unique<CallbackLease>(CallbackLease{std::move(q)})){}
    static void CALLBACK incoming(HMIDIIN,UINT message,DWORD_PTR instance,DWORD_PTR data,DWORD_PTR)noexcept{
        auto* lease=reinterpret_cast<CallbackLease*>(instance);
        if(!lease)return;
        if(message==MIM_DATA){
            const uint8_t bytes[]{static_cast<uint8_t>(data&0xff),
                static_cast<uint8_t>((data>>8)&0xff),static_cast<uint8_t>((data>>16)&0xff)};
            (void)lease->inbox->capture(bytes,3);
        }else if(message==MIM_MOREDATA||message==MIM_ERROR){
            // Do not guess missing discrete edges. Fence only this endpoint.
            lease->inbox->poison();
        }
    }
    static std::optional<ScanRow> inspect(UINT index){
        MIDIINCAPSW caps{};
        if(midiInGetDevCapsW(static_cast<UINT_PTR>(index),&caps,sizeof(caps))!=MMSYSERR_NOERROR)return {};
        juce::String name(caps.szPname);
        if(name.isEmpty())return {};
        const auto id=reinterpret_cast<HMIDIIN>(static_cast<UINT_PTR>(index));
        DWORD bytes=0;juce::String identifier;
        // Microsoft WDM device-interface identity; the index is transient.
        if(midiInMessage(id,DRV_QUERYDEVICEINTERFACESIZE,reinterpret_cast<DWORD_PTR>(&bytes),0)==MMSYSERR_NOERROR&&
           bytes>=sizeof(wchar_t)&&bytes<=4096&&bytes%sizeof(wchar_t)==0){
            std::vector<wchar_t> buffer(bytes/sizeof(wchar_t)+1,L'\0');
            if(midiInMessage(id,DRV_QUERYDEVICEINTERFACE,reinterpret_cast<DWORD_PTR>(buffer.data()),bytes)==MMSYSERR_NOERROR&&buffer[0]!=L'\0')
                identifier="winmm-interface:"+juce::String(buffer.data());
        }
        if(identifier.isEmpty())identifier="winmm-name:"+name;
        return ScanRow{index,DeviceIdentity{name,identifier}};
    }
    static std::vector<ScanRow> scan(){
        std::vector<ScanRow> rows;
        const auto count=std::min<UINT>(midiInGetNumDevs(),256);
        rows.reserve(count);
        for(UINT i=0;i<count;++i)if(auto row=inspect(i))rows.push_back(std::move(*row));
        return rows;
    }
#else
    PlatformMidiInputEndpoint()=default;
#endif
public:
#if defined(_WIN32)
    static constexpr bool supported=true;
#else
    static constexpr bool supported=false;
#endif
    PlatformMidiInputEndpoint(const PlatformMidiInputEndpoint&)=delete;
    PlatformMidiInputEndpoint& operator=(const PlatformMidiInputEndpoint&)=delete;
    ~PlatformMidiInputEndpoint(){(void)close();}
    static std::vector<DeviceIdentity> enumerate(){
        std::vector<DeviceIdentity> result;
#if defined(_WIN32)
        for(auto& row:scan())result.push_back(std::move(row.info));
#endif
        return result;
    }
    // Explicit admission re-enumerates exact identity immediately before
    // open and verifies the index again before starting the stream.
    static std::unique_ptr<PlatformMidiInputEndpoint> openExplicit(
        const DeviceIdentity& chosen,std::shared_ptr<EndpointInbox> inbox,bool& quarantined){
        quarantined=false;
#if defined(_WIN32)
        if(!inbox||!inbox->ready()||chosen.identifier.isEmpty()||chosen.name.isEmpty())return {};
        const auto rows=scan();const ScanRow* selected=nullptr;
        for(const auto& row:rows)if(sameDevice(row.info,chosen)){
            if(selected)return {}; // ambiguous identical fallback port names
            selected=&row;
        }
        if(!selected)return {};
        auto port=std::unique_ptr<PlatformMidiInputEndpoint>(new PlatformMidiInputEndpoint(std::move(inbox)));
        if(midiInOpen(&port->input_,selected->index,reinterpret_cast<DWORD_PTR>(&incoming),
                      reinterpret_cast<DWORD_PTR>(port->lease_.get()),CALLBACK_FUNCTION|MIDI_IO_STATUS)!=MMSYSERR_NOERROR){
            port->input_=nullptr;return {};
        }
        UINT actual=0;
        const bool idOk=midiInGetID(port->input_,&actual)==MMSYSERR_NOERROR;
        const auto current=idOk?inspect(actual):std::nullopt;
        if(!current||!sameDevice(current->info,chosen)||midiInStart(port->input_)!=MMSYSERR_NOERROR){
            quarantined=!port->close();return {};
        }
        return port;
#else
        (void)chosen;(void)inbox;return {};
#endif
    }
    bool close()noexcept{
#if defined(_WIN32)
        if(lease_)lease_->inbox->closeAdmission();
        if(!input_)return true;
        (void)midiInStop(input_);(void)midiInReset(input_);
        const auto result=midiInClose(input_);input_=nullptr;
        if(result!=MMSYSERR_NOERROR){
            // A driver that refused close may still own the callback pointer.
            // Deliberate bounded process-lifetime quarantine, not a freed
            // callback or infinite reopen loop. DeviceIo caps these at 16.
            (void)lease_.release();return false;
        }
        lease_.reset();
#endif
        return true;
    }
};
} // namespace armix::midi
