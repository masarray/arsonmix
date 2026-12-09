"""Win32 proof: put the dock behind a foreground surface owning shell + popup regions.
Synthetic HWNDs exercise z-order and pointer hit testing; not a WebView2/CEF product test.
"""
import ctypes as c
from ctypes import wintypes as w
import json

u = c.WinDLL("user32", use_last_error=True)
g = c.WinDLL("gdi32", use_last_error=True)
k = c.WinDLL("kernel32", use_last_error=True)

def api(dll, name, result, *args):
    fn = getattr(dll, name)
    fn.restype = result
    fn.argtypes = args
    return fn

proc_type = c.WINFUNCTYPE(c.c_ssize_t, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
defproc = api(u, "DefWindowProcW", c.c_ssize_t, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
@proc_type
def window_proc(hwnd, message, wp, lp):
    return defproc(hwnd, message, wp, lp)

class WindowClass(c.Structure):
    _fields_ = [("style", w.UINT), ("proc", proc_type), ("cls_extra", c.c_int),
                ("wnd_extra", c.c_int), ("instance", w.HINSTANCE), ("icon", w.HICON),
                ("cursor", w.HANDLE), ("brush", w.HBRUSH), ("menu", w.LPCWSTR), ("name", w.LPCWSTR)]

instance = api(k, "GetModuleHandleW", w.HMODULE, w.LPCWSTR)(None)
register = api(u, "RegisterClassW", w.WORD, c.POINTER(WindowClass))
create = api(u, "CreateWindowExW", w.HWND, w.DWORD, w.LPCWSTR, w.LPCWSTR, w.DWORD,
             c.c_int, c.c_int, c.c_int, c.c_int, w.HWND, w.HMENU, w.HINSTANCE, c.c_void_p)
destroy = api(u, "DestroyWindow", w.BOOL, w.HWND)
brush = api(g, "CreateSolidBrush", w.HBRUSH, w.DWORD)
make_region = api(g, "CreateRectRgn", w.HRGN, c.c_int, c.c_int, c.c_int, c.c_int)
combine = api(g, "CombineRgn", c.c_int, w.HRGN, w.HRGN, w.HRGN, c.c_int)
set_region = api(u, "SetWindowRgn", c.c_int, w.HWND, w.HRGN, w.BOOL)
delete = api(g, "DeleteObject", w.BOOL, w.HANDLE)
set_pos = api(u, "SetWindowPos", w.BOOL, w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT)
window_at = api(u, "WindowFromPoint", w.HWND, w.POINT)
client_to_screen = api(u, "ClientToScreen", w.BOOL, w.HWND, c.POINTER(w.POINT))
is_enabled = api(u, "IsWindowEnabled", w.BOOL, w.HWND)
enable = api(u, "EnableWindow", w.BOOL, w.HWND, w.BOOL)
parent_of = api(u, "GetParent", w.HWND, w.HWND)
get_window = api(u, "GetWindow", w.HWND, w.HWND, w.UINT)
cs = []
for name, color in (("ArsonLayerHost", 0x111111), ("ArsonBackDock", 0x784020), ("ArsonMixerLayer", 0x285070)):
    cdef = WindowClass(0, window_proc, 0, 0, instance, None, None, brush(color), None, name)
    assert register(c.byref(cdef)), c.get_last_error()
    cs.append(cdef)
WS_POPUP, WS_VISIBLE, WS_CHILD, WS_CLIPCHILDREN, WS_CLIPSIBLINGS = 0x80000000, 0x10000000, 0x40000000, 0x02000000, 0x04000000
flags = WS_VISIBLE | WS_CHILD | WS_CLIPSIBLINGS
# Own a test-only desktop rectangle. No screens or external apps are captured.
host = create(8, "ArsonLayerHost", "Layer test", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, 40, 40, 640, 440, None, None, instance, None)
assert host, c.get_last_error()
try:
    dock = create(0, "ArsonBackDock", "Browser background", flags, 320, 76, 320, 364, host, None, instance, None)
    mixer = create(0, "ArsonMixerLayer", "Mixer and popup foreground", flags, 0, 0, 640, 440, host, None, instance, None)
    assert dock and mixer
    # Explicitly keep the dock behind Mixer, not at HWND_TOP.
    assert set_pos(dock, mixer, 0, 0, 0, 0, 0x0001 | 0x0002 | 0x0010)
    assert parent_of(dock) == host and parent_of(mixer) == host
    def present(side, *foregrounds):
        left = side == "left"
        x = 0 if left else 320
        assert set_pos(dock, mixer, x, 76, 320, 364, 0x0010)
        region = make_region(0, 0, 640, 440)
        hole = make_region(x, 76, x + 320, 440)
        assert region and hole and combine(region, region, hole, 4)
        delete(hole)
        for rect in foregrounds:
            key = make_region(*rect)
            assert key and combine(region, region, key, 2)
            delete(key)
        assert set_region(mixer, region, True)
        # After success, system owns region; never delete it here.
        assert get_window(mixer, 2) == dock
    def target(x, y):
        pt = w.POINT(x, y)
        assert client_to_screen(host, c.byref(pt))
        return window_at(pt)
    results = []
    for side in ("right", "left"):
        browser_x, mixer_x = (550, 100) if side == "right" else (100, 550)
        present(side)
        assert target(browser_x, 150) == dock and target(mixer_x, 150) == mixer
        assert target(browser_x, 24) == mixer
        # Modeless plugin crosses split without hiding underlying Browser.
        present(side, (70, 130, 580, 300))
        assert target(browser_x, 150) == mixer and target(browser_x, 340) == dock
        present(side, (70, 130, 580, 300), (76, 310, 592, 390))
        assert target(browser_x, 340) == mixer
        # Modal can block Browser input without stopping its presentation process.
        enable(dock, False)
        assert not is_enabled(dock) and target(browser_x, 410) != dock
        enable(dock, True)
        present(side, (170, 170, 470, 320))  # plugin moved back across the boundary
        assert target(browser_x, 240) == dock
        present(side)
        assert target(browser_x, 150) == dock
        results.append(side)
    print(json.dumps({"status": "PASS_NATIVE_HWND_Z_ORDER_AND_INPUT", "docks": results,
                      "scope": "synthetic Win32 only; no product renderer or audio evidence"}))
finally:
    destroy(host)
