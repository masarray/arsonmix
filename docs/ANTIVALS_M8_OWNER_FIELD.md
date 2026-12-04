# AntiVals M8 — owner-local Windows FIELD build

This is opt-in development integration, not a public release or licence grant. The independent AntiVals DSP and original GUI are used at exact commit `91fc3db70b5ba1d628a1979965f3864937f241d0`. No VST3 installation or SDK is needed for the built-in. Use a clean ArSonMix checkout that documents this source pin; the historical M8 revision used its own original checkout. For M9 use the options in ANTIVALS_M9_RELEASE_READINESS.md. Build on Windows x64 with Visual Studio 2022 C++ desktop tools, Git, CMake, Python, Node/npm and NuGet.

Run from the repository root in PowerShell (stop if any command fails):

```powershell
git clone https://github.com/masarray/antivals.git av-source
git -C av-source checkout --detach 91fc3db70b5ba1d628a1979965f3864937f241d0
git clone https://github.com/juce-framework/JUCE.git third_party/JUCE
git -C third_party/JUCE checkout --detach 91ad83ae34a81e0833b1a2b0866f54846370ae53
npm install --prefix av-assets --no-save --ignore-scripts @resvg/resvg-js@2.6.2
python av-source/tools/build_ui_assets.py av-source/assets/ui/AntiVals-ui.svg av-ui
node av-source/tools/rasterize_ui.cjs av-ui av-assets
nuget install Microsoft.Web.WebView2 -Version 1.0.3485.44 -OutputDirectory .deps -NonInteractive
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 "-DJUCE_ROOT=$PWD/third_party/JUCE" "-DJUCE_WEBVIEW2_PACKAGE_LOCATION=$PWD/.deps" -DBUILD_TESTING=OFF -DARMIX_IMMERSIB_RELEASE_CANDIDATE=ON -DARMIX_SONKU_APPROVED_P99_MAIN=ON -DARMIX_NATIVE_ANTIVALS_CANDIDATE=ON "-DANTIVALS_ROOT=$PWD/av-source" "-DANTIVALS_UI_DIR=$PWD/av-ui"
cmake --build build --config Release --parallel 2 --target ARMixConsole
./scripts/package_antivals_m8_owner.ps1
```

The package is local in `dist/`, with the existing portable-mode marker and SHA-attested build provenance. Do not upload the combined binary until distribution rights are explicitly resolved. CI publishes verification evidence only.

On the audio machine: use a disposable session, choose ASIO, insert AntiVals from the Utility picker, open the original editor, sing against reference tone or backing music, choose a different music channel for Follow mode, check manual fallback after source removal, compare bypass and active latency, exercise A/B, save/reopen the session, and test two independent inserts and explicit instance linking. Repeat at 44.1/48/96 kHz where supported. Record actual dropout, latency and subjective vocal quality. The isolated software probe and package checks do not certify the physical driver or professional listening.
