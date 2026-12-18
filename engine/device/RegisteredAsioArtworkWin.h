// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32)
#include "AsioRegistryIdentityProbe.h"
#include <juce_graphics/juce_graphics.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdint>
#if defined(_MSC_VER)
#pragma comment(lib,"Shell32.lib")
#endif

namespace armix::device {
// Presentation-only local vendor artwork. Resolve the same exact registered
// name as JUCE. Never instantiate the COM class, open a device, execute a
// vendor DLL, fetch internet artwork, or report a file path to the WebView.
// DefaultIcon is optional. Use the registered driver's own icon resource
// if available; absence is ordinary, not a device compatibility failure.
class RegisteredAsioArtworkWin final {
    static juce::String registryValue(const std::wstring& key) {
        wchar_t value[1024]{};
        DWORD bytes=sizeof(value);
        if(RegGetValueW(HKEY_CLASSES_ROOT,key.c_str(),nullptr,
            RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,nullptr,value,&bytes)!=ERROR_SUCCESS||
           bytes<sizeof(wchar_t)||bytes>sizeof(value))return {};
        return juce::String(value).trim();
    }
    static HICON extract(juce::String value,bool explicitIndex) {
        int index=0;
        if(explicitIndex){
            const auto comma=value.lastIndexOfChar(',');
            if(comma>=0){
                const auto suffix=value.substring(comma+1).trim();
                if(suffix.isEmpty()||!suffix.containsOnly("-0123456789")||suffix.length()>7)return nullptr;
                index=suffix.getIntValue();value=value.substring(0,comma).trim();
            }
        }
        value=value.unquoted();
        if(value.length()<4||value[1]!=':'||value[2]!='\\'||
           !juce::CharacterFunctions::isLetter(value[0]))return nullptr;
        const auto root=value.substring(0,3);
        if(GetDriveTypeW(root.toWideCharPointer())!=DRIVE_FIXED)return nullptr;
        const auto extension=value.fromLastOccurrenceOf(".",true,false).toLowerCase();
        if(extension!=".ico"&&extension!=".dll"&&extension!=".exe")return nullptr;
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if(!GetFileAttributesExW(value.toWideCharPointer(),GetFileExInfoStandard,&info)||
           (info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||
           info.nFileSizeHigh!=0||info.nFileSizeLow>128u*1024u*1024u)return nullptr;
        HICON icon=nullptr;
        if(ExtractIconExW(value.toWideCharPointer(),index,&icon,nullptr,1)!=1){
            if(icon)DestroyIcon(icon);
            return nullptr;
        }
        return icon;
    }
public:
    static juce::Image image(const juce::String& selected) {
        const auto match=AsioRegistryIdentityProbe::resolve(selected.toWideCharPointer());
        if(!match.registration.ok())return {};
        const auto key=L"CLSID\\"+match.registration.identity.canonicalClsid;
        HICON icon=extract(registryValue(key+L"\\DefaultIcon"),true);
        if(!icon)icon=extract(registryValue(key+L"\\InprocServer32"),false);
        if(!icon)return {};
        struct IconGuard {HICON h;~IconGuard(){DestroyIcon(h);}} owned{icon};
        constexpr int size=32;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=size;info.bmiHeader.biHeight=-size;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
        info.bmiHeader.biCompression=BI_RGB;
        auto dc=CreateCompatibleDC(nullptr);
        if(!dc)return {};
        struct DcGuard {HDC h;~DcGuard(){DeleteDC(h);}} dcGuard{dc};
        void* data=nullptr;
        auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&data,nullptr,0);
        if(!bitmap||!data){if(bitmap)DeleteObject(bitmap);return {};}
        struct BitmapGuard {HBITMAP h;~BitmapGuard(){DeleteObject(h);}} bitmapGuard{bitmap};
        const auto previous=SelectObject(dc,bitmap);
        if(!previous||previous==HGDI_ERROR)return {};
        struct SelectionGuard {HDC dc;HGDIOBJ old;~SelectionGuard(){SelectObject(dc,old);}} selectedBitmap{dc,previous};
        auto* pixels=static_cast<std::uint32_t*>(data);
        std::fill_n(pixels,size*size,0xff152128u);
        if(!DrawIconEx(dc,0,0,icon,size,size,0,nullptr,DI_NORMAL))return {};
        GdiFlush();
        juce::Image image(juce::Image::RGB,size,size,false);
        for(int y=0;y<size;++y)for(int x=0;x<size;++x)
            image.setPixelAt(x,y,juce::Colour(pixels[y*size+x]|0xff000000u));
        return image;
    }
    static juce::String pngDataUri(const juce::String& selected) {
        const auto artwork=image(selected);
        if(!artwork.isValid())return {};
        juce::MemoryOutputStream out;
        juce::PNGImageFormat png;
        if(!png.writeImageToStream(artwork,out)||out.getDataSize()>16384)return {};
        return "data:image/png;base64,"+juce::Base64::toBase64(out.getData(),out.getDataSize());
    }
};
} // namespace armix::device
#endif
