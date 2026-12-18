// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32)
#include <windows.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdint>
#include <new>

namespace armix::device {
// Windows may reactivate a paired Bluetooth endpoint without adding a new
// PnP interface. The COM callback publishes atomics only; existing CONTROL
// recovery proves the pinned identity and owns every driver operation.
class WindowsEndpointArrival final {
    class Notice final : public IMMNotificationClient {
    public:
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
            if (!out) return E_POINTER;
            *out=nullptr;
            if (!IsEqualIID(id,__uuidof(IUnknown))&&!IsEqualIID(id,__uuidof(IMMNotificationClient))) return E_NOINTERFACE;
            *out=static_cast<IMMNotificationClient*>(this);AddRef();return S_OK;
        }
        ULONG STDMETHODCALLTYPE AddRef() override {return ++refs_;}
        ULONG STDMETHODCALLTYPE Release() override {
            const auto pending=--refs_;
            if (!pending) delete this;
            return pending;
        }
        HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD state) override {
            topologyChanged();
            if (state==DEVICE_STATE_ACTIVE) arrived_.store(true,std::memory_order_release);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override {
            topologyChanged();
            arrived_.store(true,std::memory_order_release);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override {
            topologyChanged();
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override {return S_OK;}
        HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override {return S_OK;}
        bool take() noexcept {return arrived_.exchange(false,std::memory_order_acq_rel);}
        std::uint64_t topologyRevision() const noexcept {return revision_.load(std::memory_order_acquire);}
    private:
        void topologyChanged() noexcept {revision_.fetch_add(1,std::memory_order_release);}
        std::atomic<std::uint64_t> revision_{0};
        std::atomic<ULONG> refs_{1};
        std::atomic<bool> arrived_{false};
    };
public:
    WindowsEndpointArrival()=default;
    WindowsEndpointArrival(const WindowsEndpointArrival&)=delete;
    WindowsEndpointArrival& operator=(const WindowsEndpointArrival&)=delete;
    ~WindowsEndpointArrival(){detach();}
    void attach() noexcept {
        if (notice_) return;
        const auto started=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        if (FAILED(started)&&started!=RPC_E_CHANGED_MODE) return;
        comOwned_=SUCCEEDED(started);
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(devices_.GetAddressOf())))) {detach();return;}
        notice_.Attach(new(std::nothrow) Notice);
        if(!notice_||FAILED(devices_->RegisterEndpointNotificationCallback(notice_.Get()))){
            detach();return;
        }
        registered_=true;
    }
    void detach() noexcept {
        if(registered_&&devices_&&notice_)devices_->UnregisterEndpointNotificationCallback(notice_.Get());
        registered_=false;
        notice_.Reset();devices_.Reset();
        if(comOwned_)CoUninitialize();
        comOwned_=false;
    }
    bool take() noexcept {return notice_&&notice_->take();}
    std::uint64_t topologyRevision() const noexcept {return notice_?notice_->topologyRevision():0;}
private:
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> devices_;
    Microsoft::WRL::ComPtr<Notice> notice_;
    bool registered_=false,comOwned_=false;
};
}
#endif
