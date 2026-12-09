// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <cstdint>
#include <functional>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <audioclient.h>
#if __has_include(<audioclientactivationparams.h>)
#include <audioclientactivationparams.h>
#endif
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>
#include <utility>
#endif

namespace armix::device {

// Capture-only adapter. This API never owns a render endpoint or changes the
// selected app's Windows playback route. PacketSink is called from the sole
// capture worker with stereo planar float PCM; pointers are only valid within
// the call. Control owns start/stop/reap; snapshot can be read independently.
// Reference: Microsoft ApplicationLoopback sample / ActivateAudioInterfaceAsync.
class WindowsApplicationAudioCapture final {
public:
    static constexpr int sampleRate=48000;
    using PacketSink=std::function<void(const float*,const float*,int)>;
    enum class State : std::uint8_t { idle,starting,active,stopped,targetExited,failed };
    struct Snapshot { State state{State::idle}; long hresult{}; };

#if defined(_WIN32)
    WindowsApplicationAudioCapture()=default;
    WindowsApplicationAudioCapture(const WindowsApplicationAudioCapture&)=delete;
    WindowsApplicationAudioCapture& operator=(const WindowsApplicationAudioCapture&)=delete;
    ~WindowsApplicationAudioCapture() {
        requestStop();
        // Only program teardown may wait. Normal mixer/UI stop is asynchronous.
        if(worker_.joinable())worker_.join();
    }

    static std::uint64_t processCreationTime(std::uint32_t pid) noexcept {
        ScopedHandle target(::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid));
        if(!target.get()||::WaitForSingleObject(target.get(),0)!=WAIT_TIMEOUT)return 0;
        return creationTime(target.get());
    }

    static bool supported() noexcept {
        // Windows 10 retail builds below 20348 cannot process-loopback, even
        // though the general activation export already exists. RtlGetVersion
        // reports the actual build independent of the app manifest.
        static const bool available=[] {
            const auto nt=::GetModuleHandleW(L"ntdll.dll");
            const auto version=nt?reinterpret_cast<LONG (WINAPI*)(OSVERSIONINFOW*)>(
                ::GetProcAddress(nt,"RtlGetVersion")):nullptr;
            OSVERSIONINFOW os{};
            os.dwOSVersionInfoSize=sizeof(os);
            return version&&version(&os)>=0&&os.dwMajorVersion>=10&&os.dwBuildNumber>=20348&&activation()!=nullptr;
        }();
        return available;
    }

    bool start(std::uint32_t pid,std::uint64_t expectedCreationTime,PacketSink sink) {
        if(!tryReap())return false;
        // Keep COM/Win32 activation, including process validation, on worker.
        if(pid==0||pid==::GetCurrentProcessId()||expectedCreationTime==0||!sink){
            publish(State::failed,E_INVALIDARG);
            return false;
        }
        ScopedHandle stop(::CreateEventW(nullptr,TRUE,FALSE,nullptr));
        if(!stop.get()){
            publish(State::failed,lastError());
            return false;
        }
        stop_=std::move(stop);
        finished_.store(false,std::memory_order_relaxed);
        publish(State::starting,S_OK);
        try {
            worker_=std::thread([this,pid,expectedCreationTime,sink=std::move(sink)] {
                const Result result=run(stop_.get(),pid,expectedCreationTime,sink);
                publish(result.state,result.error);
                finished_.store(true,std::memory_order_release);
            });
        } catch(...) {
            publish(State::failed,E_OUTOFMEMORY);
            finished_.store(true,std::memory_order_release);
            stop_=ScopedHandle{};
            return false;
        }
        return true;
    }
    void requestStop() noexcept {
        if(stop_.get())::SetEvent(stop_.get());
    }
    bool tryReap() noexcept {
        if(worker_.joinable()){
            if(!finished_.load(std::memory_order_acquire))return false;
            worker_.join();
        }
        stop_=ScopedHandle{};
        return true;
    }
    Snapshot snapshot() const noexcept {
        const auto value=status_.load(std::memory_order_acquire);
        return {static_cast<State>(value>>32),static_cast<long>(static_cast<std::int32_t>(value))};
    }

private:
    using ActivateFn=decltype(&::ActivateAudioInterfaceAsync);
    struct Result { State state; HRESULT error; };
    // The SDK hides the process-loopback declaration when this app targets
    // older Windows releases. Its public activation payload is exactly
    // three DWORDs: activation tag, target PID, and INCLUDE/exclude enum.
    // Keep the app's existing minimum platform; only this feature requires
    // the Windows build detected by supported().
    struct ProcessActivationBlob {
        DWORD type=1;
        DWORD pid=0;
        DWORD mode=0; // PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE
    };
    static_assert(sizeof(ProcessActivationBlob)==3*sizeof(DWORD));
#if defined(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK)
    static_assert(sizeof(ProcessActivationBlob)==sizeof(AUDIOCLIENT_ACTIVATION_PARAMS));
    static_assert(alignof(ProcessActivationBlob)==alignof(AUDIOCLIENT_ACTIVATION_PARAMS));
    static_assert(AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK==1&&
                  PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE==0);
    static constexpr auto loopbackDevice=VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK;
#else
    static constexpr auto loopbackDevice=L"VAD\\Process_Loopback";
#endif

    class ScopedHandle final {
    public:
        explicit ScopedHandle(HANDLE handle=nullptr) noexcept : handle_(handle) {}
        ~ScopedHandle(){if(handle_&&handle_!=INVALID_HANDLE_VALUE)::CloseHandle(handle_);}
        ScopedHandle(const ScopedHandle&)=delete;
        ScopedHandle& operator=(const ScopedHandle&)=delete;
        ScopedHandle(ScopedHandle&& other) noexcept : handle_(std::exchange(other.handle_,nullptr)) {}
        ScopedHandle& operator=(ScopedHandle&& other) noexcept {
            ScopedHandle old(std::exchange(handle_,std::exchange(other.handle_,nullptr)));
            return *this;
        }
        HANDLE get() const noexcept{return handle_;}
    private:
        HANDLE handle_{};
    };

    // Heap-owned handler includes all activation input storage and the event.
    // COM retains the handler after the worker times out or is cancelled. It
    // must never call the adapter/sink or depend on a caller-owned event.
    // Bound outstanding uncancellable activation requests process-wide; if
    // Windows fails to return one, later requests cannot leak workers/events.
    inline static std::atomic<unsigned> outstandingActivations_{};
    using HandlerBase=Microsoft::WRL::RuntimeClass<
        Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
        Microsoft::WRL::FtmBase,IActivateAudioInterfaceCompletionHandler>;
    class Activation final : public HandlerBase {
    public:
        HRESULT RuntimeClassInitialize(DWORD pid) noexcept {
            if(outstandingActivations_.fetch_add(1,std::memory_order_relaxed)>=4){
                outstandingActivations_.fetch_sub(1,std::memory_order_relaxed);
                return HRESULT_FROM_WIN32(ERROR_BUSY);
            }
            ownsSlot_=true;
            done_=ScopedHandle(::CreateEventW(nullptr,TRUE,FALSE,nullptr));
            if(!done_.get())return lastError();
            parameters_.pid=pid;
            property_.vt=VT_BLOB;
            property_.blob.cbSize=sizeof(parameters_);
            property_.blob.pBlobData=reinterpret_cast<BYTE*>(&parameters_);
            return S_OK;
        }

        ~Activation(){if(ownsSlot_)outstandingActivations_.fetch_sub(1,std::memory_order_relaxed);}
        HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* operation) override {
            HRESULT result=E_FAIL;
            Microsoft::WRL::ComPtr<IUnknown> unknown;
            const HRESULT returned=operation->GetActivateResult(&result,unknown.GetAddressOf());
            if(FAILED(returned)) result=returned;
            if(SUCCEEDED(result))result=unknown?unknown.As(&client_):E_NOINTERFACE;
            result_.store(result,std::memory_order_release);
            ::SetEvent(done_.get());
            return S_OK;
        }
        PROPVARIANT* parameters() noexcept{return &property_;}
        HANDLE done() const noexcept{return done_.get();}
        HRESULT take(Microsoft::WRL::ComPtr<IAudioClient>& client) noexcept {
            const auto result=result_.load(std::memory_order_acquire);
            if(SUCCEEDED(result))client=std::move(client_);
            return result;
        }
    private:
        bool ownsSlot_=false;
        ScopedHandle done_;
        ProcessActivationBlob parameters_{};
        PROPVARIANT property_{};
        Microsoft::WRL::ComPtr<IAudioClient> client_;
        std::atomic<HRESULT> result_{E_PENDING};
    };

    static HRESULT lastError() noexcept {
        const auto error=::GetLastError();
        return error?HRESULT_FROM_WIN32(error):E_FAIL;
    }
    static std::uint64_t creationTime(HANDLE process) noexcept {
        FILETIME created{},exited{},kernel{},user{};
        if(!::GetProcessTimes(process,&created,&exited,&kernel,&user))return 0;
        return (std::uint64_t(created.dwHighDateTime)<<32)|created.dwLowDateTime;
    }
    static HRESULT verifyExternalTarget(DWORD pid,std::uint64_t expectedCreationTime) noexcept {
        // Capture of a launcher that owns ArSonMix would feed the mixer
        // output back to its input. Follow the verified creation order to
        // avoid treating a later reuse of an ancestor PID as a parent.
        ScopedHandle processes(::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
        if(processes.get()==INVALID_HANDLE_VALUE)return lastError();
        try {
            std::vector<std::pair<DWORD,DWORD>> links;
            links.reserve(256);
            PROCESSENTRY32W entry{};
            entry.dwSize=sizeof(entry);
            if(!::Process32FirstW(processes.get(),&entry))return lastError();
            do {
                if(links.size()>=16384)return HRESULT_FROM_WIN32(ERROR_TOO_MANY_OPEN_FILES);
                links.emplace_back(entry.th32ProcessID,entry.th32ParentProcessID);
            } while(::Process32NextW(processes.get(),&entry));
            const auto error=::GetLastError();
            if(error!=ERROR_NO_MORE_FILES)return HRESULT_FROM_WIN32(error);
            auto current=::GetCurrentProcessId();
            auto childCreated=creationTime(::GetCurrentProcess());
            for(unsigned depth=0;depth<64;++depth){
                const auto link=std::find_if(links.cbegin(),links.cend(),
                    [&](const auto& row){return row.first==current;});
                if(link==links.cend()||link->second==0||link->second==current)return S_OK;
                if(link->second==pid)
                    return !childCreated||expectedCreationTime<=childCreated?E_ACCESSDENIED:S_OK;
                ScopedHandle parent(::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,link->second));
                if(!parent.get())return S_OK;
                const auto parentCreated=creationTime(parent.get());
                if(!parentCreated||(childCreated&&parentCreated>childCreated))return S_OK;
                childCreated=parentCreated;
                current=link->second;
            }
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        } catch(...) {return E_OUTOFMEMORY;}
    }
    static ActivateFn activation() noexcept {
        // Keep the system module valid for delayed completions through process
        // teardown. This is not the endpoint-wide WASAPI loopback path.
        static const auto api=[]() -> ActivateFn {
            HMODULE system=::LoadLibraryExW(L"Mmdevapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            return system?reinterpret_cast<ActivateFn>(::GetProcAddress(system,"ActivateAudioInterfaceAsync")):nullptr;
        }();
        return api;
    }
    static Result failure(HRESULT error) noexcept {return {State::failed,error};}
    void publish(State state,HRESULT hr) noexcept {
        status_.store((std::uint64_t(state)<<32)|static_cast<std::uint32_t>(hr),std::memory_order_release);
    }
    Result run(HANDLE stop,DWORD pid,std::uint64_t expectedCreationTime,const PacketSink& sink) noexcept {
        constexpr Result stopped{State::stopped,S_OK},exited{State::targetExited,S_OK};
        if(!supported())return failure(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
        ScopedHandle process(::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid));
        if(!process.get()){
            const auto error=::GetLastError();
            return error==ERROR_INVALID_PARAMETER?exited:failure(HRESULT_FROM_WIN32(error));
        }
        const auto observedTime=creationTime(process.get());
        if(observedTime==0)return failure(lastError());
        if(observedTime!=expectedCreationTime)return exited; // PID reused
        const auto targetState=::WaitForSingleObject(process.get(),0);
        if(targetState==WAIT_OBJECT_0)return exited;
        if(targetState!=WAIT_TIMEOUT)return failure(lastError());
        if(::WaitForSingleObject(stop,0)==WAIT_OBJECT_0)return stopped;
        const auto ancestry=verifyExternalTarget(pid,expectedCreationTime);
        if(FAILED(ancestry))return failure(ancestry);
        if(::WaitForSingleObject(stop,0)==WAIT_OBJECT_0)return stopped;

        const auto init=::CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        if(FAILED(init))return failure(init);
        struct Apartment {~Apartment(){::CoUninitialize();}} apartment;

        Microsoft::WRL::ComPtr<Activation> completion;
        auto result=Microsoft::WRL::MakeAndInitialize<Activation>(completion.GetAddressOf(),pid);
        if(FAILED(result))return failure(result);
        Microsoft::WRL::ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
        result=activation()(loopbackDevice,__uuidof(IAudioClient),
            completion->parameters(),completion.Get(),operation.GetAddressOf());
        if(FAILED(result))return failure(result);

        const HANDLE starting[]={stop,process.get(),completion->done()};
        const auto activationWait=::WaitForMultipleObjects(3,starting,FALSE,5000);
        if(activationWait==WAIT_OBJECT_0)return stopped;
        if(activationWait==WAIT_OBJECT_0+1)return exited;
        if(activationWait==WAIT_TIMEOUT)return failure(HRESULT_FROM_WIN32(ERROR_TIMEOUT));
        if(activationWait!=WAIT_OBJECT_0+2)return failure(lastError());
        Microsoft::WRL::ComPtr<IAudioClient> client;
        if(FAILED(result=completion->take(client)))return failure(result);
        operation.Reset();completion.Reset();
        if(!client)return failure(E_NOINTERFACE);

        ScopedHandle available(::CreateEventW(nullptr,FALSE,FALSE,nullptr));
        if(!available.get())return failure(lastError());
        // The process-loopback virtual audio interface does not reliably
        // implement GetMixFormat. Ask shared-mode WASAPI to convert to the
        // published fixed stereo format, following Microsoft's PCM example.
        constexpr WORD stereo=2;
        WAVEFORMATEX format{};
        format.wFormatTag=WAVE_FORMAT_PCM;
        format.nChannels=stereo;
        format.nSamplesPerSec=sampleRate;
        format.wBitsPerSample=16;
        format.nBlockAlign=stereo*sizeof(std::int16_t);
        format.nAvgBytesPerSec=sampleRate*format.nBlockAlign;
        constexpr DWORD flags=AUDCLNT_STREAMFLAGS_LOOPBACK|AUDCLNT_STREAMFLAGS_EVENTCALLBACK|
                              AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM;
        result=client->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,0,0,&format,nullptr);
        if(FAILED(result))return failure(result);
        if(FAILED(result=client->SetEventHandle(available.get())))return failure(result);
        Microsoft::WRL::ComPtr<IAudioCaptureClient> capture;
        if(FAILED(result=client->GetService(IID_PPV_ARGS(capture.GetAddressOf()))))return failure(result);
        if(::WaitForSingleObject(stop,0)==WAIT_OBJECT_0)return stopped;
        if(::WaitForSingleObject(process.get(),0)==WAIT_OBJECT_0)return exited;
        if(FAILED(result=client->Start()))return failure(result);
        struct Stream {IAudioClient* client;~Stream(){client->Stop();}} stream{client.Get()};
        publish(State::active,S_OK); // opened, not proof of audible packets

        // Bound processing per turn. Only the Windows capture worker reads
        // these buffers; downstream receives pre-converted planar stereo.
        constexpr UINT32 slice=512,maxPacketFrames=sampleRate;
        std::array<float,slice> left{},right{};
        const HANDLE active[]={stop,process.get(),available.get()};
        bool packetBacklog=false;
        for(;;){
            // Loopback on some drivers has incomplete event delivery. Poll
            // the already-open capture client on timeout, not the receiver.
            // If a burst reached the packet cap, drain another bounded turn
            // without parking until the next event. Stop/process win first.
            const auto wait=::WaitForMultipleObjects(3,active,FALSE,packetBacklog?0:30);
            if(wait==WAIT_OBJECT_0)return stopped;
            if(wait==WAIT_OBJECT_0+1)return exited;
            if(wait!=WAIT_OBJECT_0+2&&wait!=WAIT_TIMEOUT)return failure(lastError());
            packetBacklog=true;
            for(unsigned packet=0;packet<32;++packet){
                if(::WaitForSingleObject(stop,0)==WAIT_OBJECT_0)return stopped;
                if(::WaitForSingleObject(process.get(),0)==WAIT_OBJECT_0)return exited;
                UINT32 count{};
                if(FAILED(result=capture->GetNextPacketSize(&count)))return failure(result);
                if(count==0){packetBacklog=false;break;}
                BYTE* data=nullptr;DWORD packetFlags{};
                result=capture->GetBuffer(&data,&count,&packetFlags,nullptr,nullptr);
                if(result==AUDCLNT_S_BUFFER_EMPTY){packetBacklog=false;break;}
                if(FAILED(result))return failure(result);
                auto packetResult=S_OK;
                if(count>maxPacketFrames)packetResult=E_UNEXPECTED;
                else {
                    const bool silent=(packetFlags&AUDCLNT_BUFFERFLAGS_SILENT)!=0;
                    if(!silent&&!data)packetResult=E_UNEXPECTED;
                    const auto* pcm=reinterpret_cast<const std::int16_t*>(data);
                    for(UINT32 offset=0;SUCCEEDED(packetResult)&&offset<count;offset+=slice){
                        if(::WaitForSingleObject(stop,0)==WAIT_OBJECT_0||
                           ::WaitForSingleObject(process.get(),0)==WAIT_OBJECT_0)break;
                        const auto length=(std::min)(slice,count-offset);
                        if(silent){
                            std::fill_n(left.data(),length,0.f);
                            std::fill_n(right.data(),length,0.f);
                        } else for(UINT32 i=0;i<length;++i){
                            left[i]=static_cast<float>(pcm[(offset+i)*2])/32768.f;
                            right[i]=static_cast<float>(pcm[(offset+i)*2+1])/32768.f;
                        }
                        try {sink(left.data(),right.data(),static_cast<int>(length));}
                        catch(...){packetResult=E_ABORT;}
                    }
                }
                result=capture->ReleaseBuffer(count);
                if(FAILED(packetResult))return failure(packetResult);
                if(FAILED(result))return failure(result);
            }
        }
    }

    ScopedHandle stop_;
    std::thread worker_;
    std::atomic<bool> finished_{true};
    std::atomic<std::uint64_t> status_{};
#else
    static bool supported() noexcept{return false;}
    static std::uint64_t processCreationTime(std::uint32_t) noexcept{return 0;}
    bool start(std::uint32_t,std::uint64_t,PacketSink){return false;}
    void requestStop() noexcept{}
    bool tryReap() noexcept{return true;}
    Snapshot snapshot() const noexcept{return {};}
#endif
};

}
