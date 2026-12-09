# ArSonMix Native SVG Windows FIELD

This is a portable test build, not the public WebView installer. Extract the ZIP and start `ArSonMix-GUI10CH-P012-Windows-x64.exe` from the extracted folder. Close any other running ArSonMix first.

**The native mixer does not require Microsoft Edge WebView2.** The optional internet Browser uses a separate Chromium Embedded Framework (CEF) runtime, not Microsoft Edge WebView2. To test Browser in this FIELD build, copy a compatible, verified `BrowserRuntime` folder beside the EXE and use the ArSonMix menu. The mixer can run without that folder.

Use Audio I/O Setup to select a real device. A CI startup receipt does not certify an audio interface, the physical MON pair, or the optional Browser's audio. See `BUILD_PROVENANCE.json` for the exact source and binary identity.
