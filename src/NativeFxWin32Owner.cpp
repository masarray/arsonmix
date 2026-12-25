// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeFxWin32Owner.h"
#include "NativePopupPlacement.h"
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <commctrl.h>
#include <windowsx.h>
#include <new>
#include <memory>
#include <limits>
#if defined(_MSC_VER)
#pragma comment(lib,"Comctl32.lib")
#endif

// Keep every Win32 declaration and SDK macro in this implementation TU.
// Never undefine near/far: later SDK multimedia headers require them.
namespace armix::ui::win32 {
// Native Windows caption colour is OS-owned. Prefer its supported dark
// presentation to match the mixer; unsupported Windows versions are benign.
// The plugin remains an ordinary non-topmost document window.
void preferDarkTitleBar(void* nativeWindow) noexcept {
    const auto hwnd=static_cast<HWND>(nativeWindow);
    if(!hwnd || !::IsWindow(hwnd))return;
    const BOOL dark=TRUE;
    constexpr DWORD modernAttribute=20; // DWMWA_USE_IMMERSIVE_DARK_MODE
    const auto hr=::DwmSetWindowAttribute(hwnd,modernAttribute,&dark,sizeof(dark));
    if(FAILED(hr)) {
        constexpr DWORD olderAttribute=19; // Earlier Windows 10 preview API
        (void)::DwmSetWindowAttribute(hwnd,olderAttribute,&dark,sizeof(dark));
    }
}
// Apply only to the explicitly opted-in FLUX host. The region is calculated
// in HWND pixels after JUCE has applied size/DPI changes. Compare the existing
// region to avoid repeated compositor invalidation during moves/reopen.
static HRGN makeHardwareWindowRegion(HWND hwnd,int logicalWidth,int logicalRadius) noexcept {
    if(!hwnd||!::IsWindow(hwnd)||logicalWidth<=0||logicalRadius<=0)return nullptr;
    RECT wr{},cr{};POINT origin{};
    if(!::GetWindowRect(hwnd,&wr)||!::GetClientRect(hwnd,&cr)||!::ClientToScreen(hwnd,&origin))return nullptr;
    const int w=cr.right-cr.left,h=cr.bottom-cr.top;
    if(w<=0||h<=0)return nullptr;
    const int x=origin.x-wr.left,y=origin.y-wr.top;
    const int diameter=::MulDiv(logicalRadius*2,w,logicalWidth);
    if(diameter<=0||diameter>=w||diameter>=h)return nullptr;
    return ::CreateRoundRectRgn(x,y,x+w,y+h,diameter,diameter);
}
bool hardwareWindowRegionMatches(void* nativeWindow,int logicalWidth,int logicalRadius) noexcept {
    const auto hwnd=static_cast<HWND>(nativeWindow);
    HRGN expected=makeHardwareWindowRegion(hwnd,logicalWidth,logicalRadius);
    if(!expected)return false;
    HRGN actual=::CreateRectRgn(0,0,0,0);
    RECT b{};
    const bool ok=actual&&::GetWindowRgn(hwnd,actual)!=ERROR&&::EqualRgn(actual,expected)
        &&::GetRgnBox(actual,&b)!=ERROR
        &&!::PtInRegion(actual,b.left,b.top)&&!::PtInRegion(actual,b.right-1,b.top)
        &&!::PtInRegion(actual,b.left,b.bottom-1)&&!::PtInRegion(actual,b.right-1,b.bottom-1)
        &&::PtInRegion(actual,(b.left+b.right)/2,(b.top+b.bottom)/2);
    if(actual)::DeleteObject(actual);
    ::DeleteObject(expected);return ok;
}
static bool applyHardwareWindowRegion(HWND hwnd,HRGN region) noexcept {
    if(!region)return false;
    HRGN previous=::CreateRectRgn(0,0,0,0);
    const bool same=previous&&::GetWindowRgn(hwnd,previous)!=ERROR&&::EqualRgn(previous,region);
    if(previous)::DeleteObject(previous);
    if(same){::DeleteObject(region);return true;}
    if(!::SetWindowRgn(hwnd,region,TRUE)){::DeleteObject(region);return false;}
    // The successful SetWindowRgn transfers ownership of region to Windows.
    constexpr DWORD borderColorAttribute=34;
    const DWORD noBorder=0xfffffffeu;
    (void)::DwmSetWindowAttribute(hwnd,borderColorAttribute,&noBorder,sizeof(noBorder));
    return true;
}
bool clipHardwareWindow(void* nativeWindow,int logicalWidth,int logicalRadius) noexcept {
    const auto hwnd=static_cast<HWND>(nativeWindow);
    return applyHardwareWindowRegion(hwnd,makeHardwareWindowRegion(hwnd,logicalWidth,logicalRadius));
}
HardwareClientPixels hardwareWindowClientPixels(void* nativeWindow) noexcept {
    const auto hwnd=static_cast<HWND>(nativeWindow);
    RECT wr{},cr{};POINT origin{};
    if(!hwnd||!::IsWindow(hwnd)||!::GetWindowRect(hwnd,&wr)||
       !::GetClientRect(hwnd,&cr)||!::ClientToScreen(hwnd,&origin))return {};
    return {int(origin.x-wr.left),int(origin.y-wr.top),
            int(cr.right-cr.left),int(cr.bottom-cr.top)};
}
static HRGN makeHardwareArtworkRegion(HWND hwnd,HardwareClientPixels pixels,
                                      const ArtworkRegionRect* rects,unsigned count) noexcept {
    if(!rects||!count||pixels.width<=0||pixels.height<=0||
       pixels!=hardwareWindowClientPixels(hwnd)||
       count>(std::numeric_limits<DWORD>::max()-sizeof(RGNDATAHEADER))/sizeof(RECT))return nullptr;
    const auto payload=std::size_t(count)*sizeof(RECT);
    const auto total=sizeof(RGNDATAHEADER)+payload;
    const std::unique_ptr<BYTE[]> memory(new(std::nothrow) BYTE[total]);
    if(!memory)return nullptr;
    auto* data=reinterpret_cast<RGNDATA*>(memory.get());
    data->rdh={sizeof(RGNDATAHEADER),RDH_RECTANGLES,count,DWORD(payload),
        {pixels.x,pixels.y,pixels.x+pixels.width,pixels.y+pixels.height}};
    auto* native=reinterpret_cast<RECT*>(data->Buffer);
    RECT bounds={pixels.x+pixels.width,pixels.y+pixels.height,pixels.x,pixels.y};
    for(unsigned i=0;i<count;++i){
        const auto& r=rects[i];
        if(r.left<0||r.top<0||r.right>pixels.width||r.bottom>pixels.height||
           r.left>=r.right||r.top>=r.bottom)return nullptr;
        native[i]={pixels.x+r.left,pixels.y+r.top,pixels.x+r.right,pixels.y+r.bottom};
        if(native[i].left<bounds.left)bounds.left=native[i].left;
        if(native[i].top<bounds.top)bounds.top=native[i].top;
        if(native[i].right>bounds.right)bounds.right=native[i].right;
        if(native[i].bottom>bounds.bottom)bounds.bottom=native[i].bottom;
    }
    data->rdh.rcBound=bounds;
    return ::ExtCreateRegion(nullptr,DWORD(total),data);
}
bool clipHardwareArtworkWindow(void* nativeWindow,HardwareClientPixels pixels,
                               const ArtworkRegionRect* rects,unsigned count) noexcept {
    const auto hwnd=static_cast<HWND>(nativeWindow);
    return applyHardwareWindowRegion(hwnd,makeHardwareArtworkRegion(hwnd,pixels,rects,count));
}
bool hardwareArtworkRegionMatches(void* nativeWindow,HardwareClientPixels pixels,
                                  const ArtworkRegionRect* rects,unsigned count) noexcept {
    const auto hwnd=static_cast<HWND>(nativeWindow);
    auto expected=makeHardwareArtworkRegion(hwnd,pixels,rects,count);
    if(!expected)return false;
    const auto actual=::CreateRectRgn(0,0,0,0);
    const bool same=actual&&::GetWindowRgn(hwnd,actual)!=ERROR&&::EqualRgn(actual,expected);
    if(actual)::DeleteObject(actual);
    ::DeleteObject(expected);
    return same;
}
// UI thread only. GWLP_HWNDPARENT means owner for top-level WS_POPUP/
// WS_OVERLAPPED windows. Do NOT SetParent(), create WS_CHILD, or set TOPMOST.
bool attachOwnedPopup(void* nativePopup, void* nativeOwner) noexcept {
    const auto popup=static_cast<HWND>(nativePopup);
    const auto owner=static_cast<HWND>(nativeOwner);
    if (popup == nullptr || owner == nullptr || popup == owner ||
        !::IsWindow(popup) || !::IsWindow(owner) ||
        (::GetWindowLongPtrW(popup,GWL_STYLE) & WS_CHILD) != 0)
        return false;
    if (::GetWindow(popup,GW_OWNER)==owner) return true;
    ::SetLastError(0);
    const auto previous=::SetWindowLongPtrW(
        popup,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(owner));
    if (previous==0 && ::GetLastError()!=0) return false;
    return ::GetWindow(popup,GW_OWNER)==owner;
}
namespace {
struct PopupInput { void* context; PopupHit hit; };
LRESULT CALLBACK passivePopupProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,
                                 UINT_PTR id,DWORD_PTR ref) {
    auto* input=reinterpret_cast<PopupInput*>(ref);
    if(msg==WM_NCHITTEST) {
        POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        RECT r{};
        if(::ScreenToClient(hwnd,&pt)&&::GetClientRect(hwnd,&r)&&r.right>0&&r.bottom>0)
            return input->hit(input->context,double(pt.x)/double(r.right),
                              double(pt.y)/double(r.bottom))?HTCLIENT:HTTRANSPARENT;
    }
    if(msg==WM_MOUSEACTIVATE)return MA_NOACTIVATE; // still deliver the button click
    if(msg==WM_NCDESTROY){
        ::RemoveWindowSubclass(hwnd,passivePopupProc,id);
        delete input;
    }
    return ::DefSubclassProc(hwnd,msg,wp,lp);
}
}
bool installPassivePopupInput(void* nativePopup,void* context,PopupHit hit) noexcept {
    const auto hwnd=static_cast<HWND>(nativePopup);
    if(!hwnd||!context||!hit)return false;
    constexpr UINT_PTR id=0xA51;
    DWORD_PTR existing=0;
    if(::GetWindowSubclass(hwnd,passivePopupProc,id,&existing)) {
        auto* input=reinterpret_cast<PopupInput*>(existing);
        return input->context==context&&input->hit==hit;
    }
    auto* input=new (std::nothrow) PopupInput{context,hit};
    if(!input)return false;
    if(::SetWindowSubclass(hwnd,passivePopupProc,id,reinterpret_cast<DWORD_PTR>(input)))
        return true;
    delete input;
    return false;
}
namespace {
constexpr UINT_PTR ownerMoveSubclassId=0xA52;
struct OwnerMoveInput { void* context; PopupOwnerMove callback; };
LRESULT CALLBACK popupOwnerMoveProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,
                                   UINT_PTR id,DWORD_PTR ref){
    auto* input=reinterpret_cast<OwnerMoveInput*>(ref);
    if(msg==WM_ENTERSIZEMOVE)input->callback(input->context,true);
    if(msg==WM_EXITSIZEMOVE)input->callback(input->context,false);
    if(msg==WM_NCDESTROY){
        ::RemoveWindowSubclass(hwnd,popupOwnerMoveProc,id);
        delete input;
    }
    return ::DefSubclassProc(hwnd,msg,wp,lp);
}
}
bool installPopupOwnerMoveObserver(void* nativeOwner,void* context,PopupOwnerMove callback) noexcept{
    const auto hwnd=static_cast<HWND>(nativeOwner);
    if(!hwnd||!context||!callback)return false;
    DWORD_PTR existing=0;
    if(::GetWindowSubclass(hwnd,popupOwnerMoveProc,ownerMoveSubclassId,&existing)){
        auto* input=reinterpret_cast<OwnerMoveInput*>(existing);
        return input->context==context&&input->callback==callback;
    }
    auto* input=new (std::nothrow) OwnerMoveInput{context,callback};
    if(!input)return false;
    if(::SetWindowSubclass(hwnd,popupOwnerMoveProc,ownerMoveSubclassId,reinterpret_cast<DWORD_PTR>(input)))
        return true;
    delete input;
    return false;
}
void removePopupOwnerMoveObserver(void* nativeOwner,void* context) noexcept{
    const auto hwnd=static_cast<HWND>(nativeOwner);
    DWORD_PTR existing=0;
    if(hwnd&&::GetWindowSubclass(hwnd,popupOwnerMoveProc,ownerMoveSubclassId,&existing)){
        auto* input=reinterpret_cast<OwnerMoveInput*>(existing);
        if(input->context==context&&::RemoveWindowSubclass(hwnd,popupOwnerMoveProc,ownerMoveSubclassId))delete input;
    }
}
bool getPopupWindowPosition(void* nativePopup, PopupDragPoint& point) noexcept{
    RECT r{};
    if(!nativePopup||!::GetWindowRect(static_cast<HWND>(nativePopup),&r))return false;
    point={static_cast<int>(r.left),static_cast<int>(r.top)};
    return true;
}
bool getPopupCursorPosition(PopupDragPoint& point) noexcept{
    POINT p{};
    if(!::GetCursorPos(&p))return false;
    point={static_cast<int>(p.x),static_cast<int>(p.y)};
    return true;
}
bool isPopupPrimaryButtonDown() noexcept{
    const auto key=::GetSystemMetrics(SM_SWAPBUTTON)?VK_RBUTTON:VK_LBUTTON;
    return ::GetAsyncKeyState(key)<0;
}
bool postPopupCaptionMove(void* nativePopup) noexcept{
    const auto hwnd=static_cast<HWND>(nativePopup);
    if(!hwnd||!::IsWindow(hwnd)||!::IsWindowVisible(hwnd)||
       ::GetAncestor(hwnd,GA_ROOT)!=hwnd||
       ::GetWindowThreadProcessId(hwnd,nullptr)!=::GetCurrentThreadId())return false;
    POINT cursor{};
    if(!::GetCursorPos(&cursor))return false;
    // JUCE 8 defers WM_NCLBUTTONDOWN/HTCAPTION until the top-level peer
    // receives WM_NCMOUSEMOVE. An embedded native child covers the whole
    // face, so that event never reaches the caption. Enter the OS move
    // loop directly, asynchronously after the child's click handler returns.
    if(auto capture=::GetCapture();capture&&::GetAncestor(capture,GA_ROOT)==hwnd)
        ::ReleaseCapture();
    return ::PostMessageW(hwnd,WM_SYSCOMMAND,SC_MOVE|HTCAPTION,
                          MAKELPARAM(cursor.x,cursor.y))!=FALSE;
}
bool beginPopupDrag(void* nativePopup,PopupDragPoint cursor,PopupDragAnchor& anchor) noexcept{
    RECT r{};
    if(!nativePopup||!::GetWindowRect(static_cast<HWND>(nativePopup),&r))return false;
    const auto grip=popup::grabAt({int(r.left),int(r.top),int(r.right-r.left),int(r.bottom-r.top)},
                                  {cursor.x,cursor.y});
    anchor={grip.x,grip.y};
    return true;
}
bool movePopupDuringDrag(void* nativePopup,PopupDragPoint cursor,PopupDragAnchor anchor) noexcept{
    // GetCursorPos, GetWindowRect and rcWork use one Win32 desktop coordinate
    // space. The pointer, not the partially overlapping window, chooses the
    // monitor. This also handles negative and vertically offset displays.
    const auto window=static_cast<HWND>(nativePopup);
    const auto monitor=::MonitorFromPoint({cursor.x,cursor.y},MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};info.cbSize=sizeof(info);
    RECT current{};
    if(!window||!monitor||!::GetMonitorInfoW(monitor,&info)||!::GetWindowRect(window,&current))return false;
    const auto& r=info.rcWork;
    const popup::Box work{int(r.left),int(r.top),int(r.right-r.left),int(r.bottom-r.top)};
    if(work.w<=0||work.h<=0)return false;
    const auto place=[&](const RECT& actual) noexcept {
        const popup::Size oldSize{int(actual.right-actual.left),int(actual.bottom-actual.top)};
        const auto next=popup::underCursor(work,oldSize,{anchor.x,anchor.y},{cursor.x,cursor.y});
        const bool sameSize=next.w==oldSize.w&&next.h==oldSize.h;
        if(sameSize&&next.x==actual.left&&next.y==actual.top)return true;
        return ::SetWindowPos(window,nullptr,next.x,next.y,next.w,next.h,
            SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOOWNERZORDER|(sameSize?SWP_NOSIZE:0))!=FALSE;
    };
    if(!place(current))return false;
    RECT moved{};
    // Per-monitor DPI may synchronously resize the owned HWND on crossing.
    // Correct that native receipt once with the same cursor and work area.
    if(::GetWindowRect(window,&moved)&&
       (moved.left<r.left||moved.top<r.top||moved.right>r.right||moved.bottom>r.bottom||
        moved.right-moved.left!=current.right-current.left||
        moved.bottom-moved.top!=current.bottom-current.top))
        return place(moved);
    return true;
}
// A JUCE visible flag alone is not a Windows presentation receipt.
// Recover an OS-hidden owned popup only while its mixer is actually visible.
// No foreground stealing, TOPMOST, owner change or audio work.
bool ensureOwnedPopupVisible(void* nativePopup, void* nativeMixer) noexcept {
    const auto popup=static_cast<HWND>(nativePopup);
    const auto mixer=static_cast<HWND>(nativeMixer);
    if(!popup||!mixer||!::IsWindow(popup)||!::IsWindow(mixer)||
       !::IsWindowVisible(mixer)||::IsIconic(mixer)||
       !attachOwnedPopup(popup,mixer))return false;
    if(::IsIconic(popup))::ShowWindow(popup,SW_RESTORE);
    if(!::IsWindowVisible(popup))::ShowWindow(popup,SW_SHOWNOACTIVATE);
    return ::IsWindowVisible(popup)&&!::IsIconic(popup)&&
           ::GetWindow(popup,GW_OWNER)==mixer;
}
// Trusted UI activation only. Refuse stale requests after app switch or
// while the native owner is disabled by a modal. HWND_TOP is non-topmost;
// NOACTIVATE keeps keyboard input in the original vendor/WebView control.
bool raiseOwnedPopup(void* nativePopup, void* nativeMixer) noexcept {
    const auto popup=static_cast<HWND>(nativePopup);
    const auto mixer=static_cast<HWND>(nativeMixer);
    if(!popup||!mixer||!::IsWindow(popup)||!::IsWindow(mixer)||
       ::GetWindow(popup,GW_OWNER)!=mixer||!::IsWindowVisible(popup)||
       !::IsWindowVisible(mixer)||::IsIconic(mixer)||::IsIconic(popup)||
       !::IsWindowEnabled(mixer)||!::IsWindowEnabled(popup))return false;
    const auto foreground=::GetForegroundWindow();
    if(foreground&&::GetAncestor(foreground,GA_ROOTOWNER)!=mixer)return false;
    return ::SetWindowPos(popup,HWND_TOP,0,0,0,0,
        SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER)!=FALSE;
}
} // namespace armix::ui::win32
#endif
