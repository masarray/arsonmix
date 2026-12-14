// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "AsioRegistryIdentityProbe.h"
#include <string_view>
#if defined(_WIN32)
#include <cfgmgr32.h>
#include <cfg.h>
#include <devpkey.h>
#include <setupapi.h>
#endif

namespace armix::device {
// Exact, canonical local paths from opened files. Matching a path prefix
// without the separator would mistake a neighboring driver package for ours.
inline bool asioServerInDevicePackage(std::wstring_view inf,std::wstring_view server) noexcept
{
    const auto end=inf.find_last_of(L'\\');
    return end!=std::wstring_view::npos && end!=0 && server.size()>end+1 &&
        server.substr(0,end+1)==inf.substr(0,end+1);
}

// A bus-supplied model string, not an ASIO registry name or INF label.
inline bool isMaonoPs22BusModel(std::wstring_view model) noexcept
{
    constexpr std::wstring_view ws=L" \t\r\n";
    const auto first=model.find_first_not_of(ws), last=model.find_last_not_of(ws);
    if(first==std::wstring_view::npos)return false;
    model=model.substr(first,last-first+1);
    const auto exact=[&](std::wstring_view expected) {
        if(model.size()!=expected.size())return false;
        for(std::size_t i=0;i<model.size();++i){
            auto ch=model[i];
            if(ch>=L'a'&&ch<=L'z')ch=static_cast<wchar_t>(ch-L'a'+L'A');
            if(ch!=expected[i])return false;
        }
        return true;
    };
    return exact(L"MAONO PS22")||exact(L"MAONOCASTER PS22");
}

class WindowsVendorAsioFirstRun final {
public:
    // A suggestion, not output permission. Read-only bounded CONTROL operation:
    // no COM activation, driver open, device restart, or writes. Packages using
    // an external ASIO DLL or unsupported bus remain selectable manually.
    struct Evidence {std::wstring driver;bool maonoPs22=false;};
    static std::wstring suggest(const std::vector<std::wstring>& duplex) {
        return inspect(duplex).driver;
    }
    static Evidence inspect(const std::vector<std::wstring>& duplex) {
#if defined(_WIN32)
        if(duplex.empty()||duplex.size()>32)return {};
        // GUID_DEVCLASS_MEDIA (audio adapters, not software audio endpoints).
        static constexpr GUID media{0x4d36e96c,0xe325,0x11ce,{0xbf,0xc1,0x08,0x00,0x2b,0xe1,0x03,0x18}};
        struct DeviceList {
            HDEVINFO value;
            ~DeviceList(){if(value!=INVALID_HANDLE_VALUE)SetupDiDestroyDeviceInfoList(value);}
        };
        const DeviceList devices{SetupDiGetClassDevsW(&media,nullptr,nullptr,DIGCF_PRESENT)};
        if(devices.value==INVALID_HANDLE_VALUE)return {};
        struct Package {std::wstring inf;GUID container;bool maonoPs22=false;};
        std::vector<Package> packages;
        for(DWORD index=0;;++index){
            SP_DEVINFO_DATA dev{};
            dev.cbSize=sizeof(dev);
            if(!SetupDiEnumDeviceInfo(devices.value,index,&dev)){
                if(GetLastError()!=ERROR_NO_MORE_ITEMS)return {};
                break;
            }
            if(index>=128)return {}; // truncated inventory must not look unique
            wchar_t instance[512]{};
            if(!SetupDiGetDeviceInstanceIdW(devices.value,&dev,instance,512,nullptr))continue;
            const std::wstring_view id(instance);
            // Positive enumerator evidence only; do not infer a VID/PID,
            // promote ROOT/SWD wrappers or match by a friendly vendor name.
            if(!id.starts_with(L"USB\\VID_")&&!id.starts_with(L"PCI\\VEN_")&&
               !id.starts_with(L"1394\\")&&!id.starts_with(L"HDAUDIO\\FUNC_"))continue;
            ULONG status=0,problem=0;
            if(CM_Get_DevNode_Status(&status,&problem,dev.DevInst,0)!=CR_SUCCESS||
               !(status&DN_STARTED)||(status&DN_HAS_PROBLEM))continue;
            GUID container{};
            DEVPROPTYPE type=0;
            DWORD size=0;
            constexpr GUID empty{};
            if(!SetupDiGetDevicePropertyW(devices.value,&dev,&DEVPKEY_Device_ContainerId,&type,
                    reinterpret_cast<PBYTE>(&container),sizeof(container),&size,0)||
                type!=DEVPROP_TYPE_GUID||size!=sizeof(container)||IsEqualGUID(container,empty))continue;
            wchar_t publishedInf[MAX_PATH]{};
            if(!SetupDiGetDevicePropertyW(devices.value,&dev,&DEVPKEY_Device_DriverInfPath,&type,
                    reinterpret_cast<PBYTE>(publishedInf),sizeof(publishedInf),&size,0)||
                type!=DEVPROP_TYPE_STRING||size<sizeof(wchar_t)||size>sizeof(publishedInf)||
                size%sizeof(wchar_t)!=0||publishedInf[size/sizeof(wchar_t)-1]!=0)continue;
            wchar_t storeInf[1024]{};
            if(!SetupGetInfDriverStoreLocationW(publishedInf,nullptr,nullptr,storeInf,1024,nullptr))continue;
            auto path=canonicalLocalFile(storeInf);
            if(path.empty())continue;
            wchar_t model[256]{};
            const bool hasModel=SetupDiGetDevicePropertyW(devices.value,&dev,
                &DEVPKEY_Device_BusReportedDeviceDesc,&type,reinterpret_cast<PBYTE>(model),
                sizeof(model),&size,0)&&type==DEVPROP_TYPE_STRING&&
                size>=sizeof(wchar_t)&&size<=sizeof(model)&&size%sizeof(wchar_t)==0&&
                model[size/sizeof(wchar_t)-1]==0;
            const std::wstring_view descriptor(model,hasModel?size/sizeof(wchar_t)-1:0);
            packages.push_back({std::move(path),container,isMaonoPs22BusModel(descriptor)});
        }
        Evidence selected;
        for(const auto& name:duplex){
            const auto identity=AsioRegistryIdentityProbe::resolve(name).registration;
            if(!identity.ok())continue;
            const auto path=canonicalLocalFile(AsioRegistryIdentityProbe::inProcessServer(identity.identity));
            if(path.empty())continue;
            const Package* found=nullptr;
            bool ps22=false;
            for(const auto& package:packages){
                if(!asioServerInDevicePackage(package.inf,path))continue;
                if(found&&!IsEqualGUID(found->container,package.container))return {};
                found=&package;
                ps22=ps22||package.maonoPs22;
            }
            if(found){
                if(!selected.driver.empty())return {}; // more than one proved duplex choice
                selected={name,ps22};
            }
        }
        return selected;
#else
        (void)duplex;
        return {};
#endif
    }
private:
#if defined(_WIN32)
    static std::wstring canonicalLocalFile(std::wstring_view raw) {
        if(raw.empty()||raw.size()>1000)return {};
        // No remote paths, command lines or implicit DLL searches. The COM
        // server is inspected as a file path, never loaded or executed.
        wchar_t expanded[1024]{};
        const auto count=ExpandEnvironmentStringsW(std::wstring(raw).c_str(),expanded,1024);
        if(count<4||count>1024)return {};
        const std::wstring_view path(expanded);
        if(path.size()<3||!((path[0]>=L'A'&&path[0]<=L'Z')||(path[0]>=L'a'&&path[0]<=L'z'))||
           path[1]!=L':'||path[2]!=L'\\')return {};
        const wchar_t drive[]{path[0],L':',L'\\',L'\0'};
        if(GetDriveTypeW(drive)!=DRIVE_FIXED)return {};
        const auto file=CreateFileW(expanded,FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
        if(file==INVALID_HANDLE_VALUE)return {};
        wchar_t result[1024]{};
        const auto length=GetFinalPathNameByHandleW(file,result,1024,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
        CloseHandle(file);
        return length>0&&length<1024?std::wstring(result,length):std::wstring{};
    }
#endif
};
} // namespace armix::device
