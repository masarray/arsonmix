// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
namespace armix::browser {
// Call only at the beginning of CEF's own dedicated audio capture thread.
// No whole-process priority change and no MMCSS handle crossing threads.
// Chromium 156 loopback capture uses kDefault, not kRealtimeAudio.
inline LONG64 raiseBrowserCaptureThreadPriority() noexcept {
    const auto thread=GetCurrentThread();
    const auto old=GetThreadPriority(thread);
    if(old==THREAD_PRIORITY_ERROR_RETURN)return -1;
    if(old>=THREAD_PRIORITY_ABOVE_NORMAL)return 1;
    if(!SetThreadPriority(thread,THREAD_PRIORITY_ABOVE_NORMAL))return -1;
    const auto actual=GetThreadPriority(thread);
    return actual!=THREAD_PRIORITY_ERROR_RETURN&&actual>=THREAD_PRIORITY_ABOVE_NORMAL?1:-1;
}
}
#endif
