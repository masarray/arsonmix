#!/usr/bin/env python3
"""Expose scoped WebView2 zoom using the JUCE 8.0.15 controller already owned by JUCE."""
import argparse
from pathlib import Path


HEADER = Path("modules/juce_gui_extra/misc/juce_WebBrowserComponent.h")
WIN = Path("modules/juce_gui_extra/native/juce_WebBrowserComponent_windows.cpp")
PATCHES = {
    HEADER: [
        ("            File getDLLLocation() const", """            // Optional per-view accelerator, not a global keyboard hook. A
            // positive return requests a zoom; negative consumes without zoom.
            using ZoomAccelerator = std::function<double (unsigned, unsigned)>;
            [[nodiscard]] WinWebView2 withArSonMixZoom (double initial, ZoomAccelerator accelerator, std::function<double()> fit) const
            {
                auto result = *this;
                result.initialZoomFactor = initial;
                result.zoomAccelerator = std::move (accelerator);
                result.viewportFit = std::move (fit);
                return result;
            }

            double getArSonMixInitialZoom() const noexcept { return initialZoomFactor; }
            const ZoomAccelerator& getArSonMixZoomAccelerator() const noexcept { return zoomAccelerator; }

            const std::function<double()>& getArSonMixViewportFit() const noexcept { return viewportFit; }

            File getDLLLocation() const"""),
        ("            Colour backgroundColour;", """            Colour backgroundColour;
            double initialZoomFactor = 1.0;
            ZoomAccelerator zoomAccelerator;
            std::function<double()> viewportFit;"""),
    ],
    WIN: [
        ("            webViewController->put_Bounds ({ newBounds.getX(), newBounds.getY(),", """            const auto zoomOptions = preferences.getWinWebView2BackendOptions();
            const auto& viewportFit = zoomOptions.getArSonMixViewportFit();
            if (viewportFit)
            {
                const auto wanted = viewportFit();
                double current = 0;
                if (SUCCEEDED (webViewController->get_ZoomFactor (&current)) && std::abs (wanted - current) > 0.001)
                    webViewController->put_ZoomFactor (wanted);
            }
            webViewController->put_Bounds ({ newBounds.getX(), newBounds.getY(),"""),
        ("            settings->put_IsStatusBarEnabled", """            // With app-owned zoom, browser built-in accelerators must not
            // double-apply a chord or change zoom outside the saved policy.
            if (preferences.getWinWebView2BackendOptions().getArSonMixZoomAccelerator())
                settings->put_IsZoomControlEnabled (FALSE);

            settings->put_IsStatusBarEnabled"""),
        ("                                controller->get_CoreWebView2 (weakThis->webView.resetAndGetPointerAddress());", """                                controller->get_CoreWebView2 (weakThis->webView.resetAndGetPointerAddress());
                                const auto zoomOptions = weakThis->preferences.getWinWebView2BackendOptions();
                                if (zoomOptions.getArSonMixZoomAccelerator())
                                {
                                    controller->put_ZoomFactor (zoomOptions.getArSonMixInitialZoom());
                                    EventRegistrationToken zoomToken {};
                                    controller->add_AcceleratorKeyPressed (
                                        Callback<ICoreWebView2AcceleratorKeyPressedEventHandler> (
                                            [weakThis, accelerator = zoomOptions.getArSonMixZoomAccelerator()] (ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* args) -> HRESULT
                                            {
                                                if (weakThis == nullptr)
                                                    return S_OK;
                                                COREWEBVIEW2_KEY_EVENT_KIND kind {};
                                                UINT vk = 0;
                                                if (FAILED (args->get_KeyEventKind (&kind)) || kind != COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN
                                                    || FAILED (args->get_VirtualKey (&vk)))
                                                    return S_OK;
                                                const auto held = [] (int key) { return (::GetKeyState (key) & 0x8000) != 0; };
                                                if (! held (VK_CONTROL))
                                                    return S_OK;
                                                const unsigned mods = (held (VK_MENU) ? 1u : 0u) | 2u | (held (VK_SHIFT) ? 4u : 0u)
                                                    | (held (VK_LWIN) || held (VK_RWIN) ? 8u : 0u);
                                                const auto factor = accelerator (vk, mods);
                                                if (factor != 0.0)
                                                    args->put_Handled (TRUE);
                                                if (factor > 0.0)
                                                {
                                                    // Windowed WebView2 accelerator callbacks are synchronous.
                                                    // Do not call an outgoing COM API while the browser waits.
                                                    MessageManager::callAsync ([weakThis, factor]
                                                    {
                                                        if (weakThis != nullptr && weakThis->webViewController != nullptr)
                                                        {
                                                            const auto options = weakThis->preferences.getWinWebView2BackendOptions();
                                                            const auto& fit = options.getArSonMixViewportFit();
                                                            const auto wanted = fit ? fit() : factor;
                                                            double current = 0;
                                                            if (SUCCEEDED (weakThis->webViewController->get_ZoomFactor (&current)) && std::abs (wanted - current) > 0.001)
                                                                weakThis->webViewController->put_ZoomFactor (wanted);
                                                        }
                                                    });
                                                }
                                                return S_OK;
                                            }).Get(), &zoomToken);
                                }""")
    ],
}


def patched(source, pairs):
    if all(source.count(new) == 1 for _, new in pairs):
        return source
    if any(source.count(old) != 1 or new in source for old, new in pairs):
        raise ValueError("unsupported/partial JUCE WebView2 source")
    for old, new in pairs:
        source = source.replace(old, new, 1)
    return source


def patch(root):
    updates = []
    for rel, pairs in PATCHES.items():
        file = root / rel
        source = file.read_text(encoding="utf-8")
        result = patched(source, pairs)
        if result != source:
            updates.append((file, result))
    for file, result in updates:
        file.write_text(result, encoding="utf-8")
    return bool(updates)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--juce-root", type=Path, required=True)
    args = parser.parse_args()
    try:
        changed = patch(args.juce_root)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print("JUCE_WEBVIEW_MIXER_ZOOM=" + ("PATCHED" if changed else "VERIFIED"))
