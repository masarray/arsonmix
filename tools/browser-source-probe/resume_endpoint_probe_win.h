// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "resume_tone_detector.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <objbase.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <wrl/client.h>

namespace armix::browser::probe {
// Diagnostic only: the harness never renders MAIN to this endpoint. No audio
// is saved, only counts of windows containing the generated fixture tone.
class ResumeEndpointProbe {
public:
    HRESULT start() {
        const auto init=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        if(FAILED(init))return init;
        initialized_=true;
        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
        auto hr=CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,
                                IID_PPV_ARGS(enumerator.GetAddressOf()));
        if(FAILED(hr))return hr;
        Microsoft::WRL::ComPtr<IMMDevice> endpoint;
        hr=enumerator->GetDefaultAudioEndpoint(eRender,eMultimedia,endpoint.GetAddressOf());
        if(FAILED(hr))return hr;
        hr=endpoint->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,
                              reinterpret_cast<void**>(client_.GetAddressOf()));
        if(FAILED(hr))return hr;
        WAVEFORMATEX* format=nullptr;
        hr=client_->GetMixFormat(&format);
        if(FAILED(hr))return hr;
        // KSDATAFORMAT_SUBTYPE_IEEE_FLOAT has the standard WAVE subtype GUID.
        const GUID floatSubtype={WAVE_FORMAT_IEEE_FLOAT,0,0x0010,{0x80,0,0,0xaa,0,0x38,0x9b,0x71}};
        const bool floatPcm=format->wFormatTag==WAVE_FORMAT_IEEE_FLOAT||
            (format->wFormatTag==WAVE_FORMAT_EXTENSIBLE&&format->cbSize>=22&&
             IsEqualGUID(reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format)->SubFormat,floatSubtype));
        const bool supported=floatPcm&&format->wBitsPerSample==32&&format->nChannels>0&&
            format->nSamplesPerSec>=8000&&format->nBlockAlign==format->nChannels*sizeof(float);
        channels_=format->nChannels; rate_=format->nSamplesPerSec;
        hr=supported?client_->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_LOOPBACK,
                                         2'000'000,0,format,nullptr):AUDCLNT_E_UNSUPPORTED_FORMAT;
        CoTaskMemFree(format);
        if(FAILED(hr))return hr;
        hr=client_->GetService(IID_PPV_ARGS(capture_.GetAddressOf()));
        if(FAILED(hr))return hr;
        for(auto& detector:detectors_)detector.emplace(rate_);
        hr=client_->Start();started_=SUCCEEDED(hr);return hr;
    }

    void resetWindow() noexcept { for(auto& detector:detectors_)if(detector)detector->reset(); }

    HRESULT poll(bool observe) noexcept {
        if(!started_)return E_UNEXPECTED;
        // Bound work in the harness, even when a device produces faster than
        // expected. The harness polls this alongside, not in, graph.process.
        for(int i=0;i<32;++i){
            UINT32 frames=0;
            auto hr=capture_->GetNextPacketSize(&frames);
            if(FAILED(hr)||!frames)return hr;
            BYTE* data=nullptr;DWORD flags=0;
            hr=capture_->GetBuffer(&data,&frames,&flags,nullptr,nullptr);
            if(hr==AUDCLNT_S_BUFFER_EMPTY)return S_OK;
            if(FAILED(hr))return hr;
            if(flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)resetWindow();
            if(observe){
                for(UINT32 frame=0;frame<frames;++frame){
                    bool matched=false;
                    for(unsigned ch=0;ch<std::min(2u,channels_);++ch){
                        float x=0;
                        if(data&&!(flags&AUDCLNT_BUFFERFLAGS_SILENT))
                            std::memcpy(&x,data+(std::size_t(frame)*channels_+ch)*sizeof(float),sizeof(x));
                        matched=detectors_[ch]->push(x)||matched;
                    }
                    if(matched)++toneWindows;
                }
            }
            hr=capture_->ReleaseBuffer(frames);
            if(FAILED(hr))return hr;
        }
        return S_OK;
    }

    ~ResumeEndpointProbe(){
        if(started_)client_->Stop();
        capture_.Reset();client_.Reset();
        if(initialized_)CoUninitialize();
    }
    std::uint64_t toneWindows=0;
private:
    bool initialized_=false,started_=false;
    unsigned channels_=0,rate_=0;
    std::array<std::optional<ResumeToneDetector>,2> detectors_;
    Microsoft::WRL::ComPtr<IAudioClient> client_;
    Microsoft::WRL::ComPtr<IAudioCaptureClient> capture_;
};
}
