// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32)
#include "../engine/device/WindowsApplicationAudioCapture.h"
#include <juce_core/juce_core.h>
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>
#include <vector>

namespace armix::ui {
struct ApplicationInputChoice {
    std::uint32_t pid{};
    std::uint64_t creationTime{};
    juce::String executable, label;
};

// UI pick list from visible top-level applications only. No raw process
// image paths leave this class. The menu returns a short-lived list index,
// never a PID provided by the WebView.
inline std::vector<ApplicationInputChoice> listApplicationInputChoices() {
    struct State { std::vector<ApplicationInputChoice> rows; bool failed{}; } data;
    data.rows.reserve(64);
    EnumWindows([](HWND hwnd, LPARAM arg) -> BOOL {
        auto& state=*reinterpret_cast<State*>(arg);
        if(state.rows.size()>=64)return FALSE;
        try {
            if(!IsWindowVisible(hwnd)||GetWindow(hwnd,GW_OWNER)||
               (GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOOLWINDOW)||
               GetWindowTextLengthW(hwnd)<=0)return TRUE;
            DWORD pid{};
            if(!GetWindowThreadProcessId(hwnd,&pid)||!pid||pid==GetCurrentProcessId()||
               std::any_of(state.rows.begin(),state.rows.end(),[pid](const auto& row){return row.pid==pid;}))return TRUE;
            const auto proc=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
            if(!proc)return TRUE;
            wchar_t path[32768];
            DWORD size=static_cast<DWORD>(std::size(path));
            FILETIME created{},exited{},kernel{},user{};
            const bool found=QueryFullProcessImageNameW(proc,0,path,&size)&&
                GetProcessTimes(proc,&created,&exited,&kernel,&user);
            CloseHandle(proc);
            if(!found||!size)return TRUE;
            juce::String executable(path,size);
            auto name=juce::File(executable).getFileNameWithoutExtension();
            if(name.isEmpty()||name.equalsIgnoreCase("explorer")||
               name.equalsIgnoreCase("msedgewebview2")||name.startsWithIgnoreCase("ArSonMix")||
               name.startsWithIgnoreCase("ArSonBrowser"))return TRUE;
            if(name.equalsIgnoreCase("brave"))name="Brave";
            else if(name.equalsIgnoreCase("msedge"))name="Microsoft Edge";
            else if(name.equalsIgnoreCase("chrome"))name="Google Chrome";
            else if(name.equalsIgnoreCase("firefox"))name="Firefox";
            else if(name.equalsIgnoreCase("spotify"))name="Spotify";
            wchar_t title[112]{};
            const auto count=GetWindowTextW(hwnd,title,static_cast<int>(std::size(title)));
            const auto label=count>0?name+" · "+juce::String(title,static_cast<std::size_t>(count)).trim():name;
            const auto identity=(std::uint64_t(created.dwHighDateTime)<<32)|created.dwLowDateTime;
            if(identity)state.rows.push_back({pid,identity,std::move(executable),label});
        } catch(...) {state.failed=true;return FALSE;}
        return TRUE;
    },reinterpret_cast<LPARAM>(&data));
    if(data.failed)return {};
    std::sort(data.rows.begin(),data.rows.end(),[](const auto& a,const auto& b){
        const auto comparison=a.label.compareIgnoreCase(b.label);
        return comparison==0?a.pid<b.pid:comparison<0;
    });
    return std::move(data.rows);
}
// A preference identifies the executable selected by the operator, not
// yesterday's PID or a display/window title. Do not guess when ambiguous.
inline std::optional<ApplicationInputChoice> findRememberedApplication(
    const std::vector<ApplicationInputChoice>& rows,const juce::String& image) {
    const ApplicationInputChoice* result=nullptr;
    for(const auto& row:rows){
        if(row.executable.compareIgnoreCase(image)!=0)continue;
        if(result)return {};
        result=&row;
    }
    return result?std::optional<ApplicationInputChoice>(*result):std::nullopt;
}
} // namespace armix::ui
#endif
