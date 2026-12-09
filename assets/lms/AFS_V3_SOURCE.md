# AFS V3 original source assets

Owner-approved file fI4OYD8s0Tj91TmIZKQpcW; page 620:15229. No full UI screenshot is a runtime asset.

- Reuse `dlms-v71-brushed.png`: original Figma image hash dea0a9ba1603bbdb180f5666886d28f9d87cd266, existing blob e797347bb34825a33226fc257ac65e4e92893bce.
- `afs-v3-steel-cap.png`: original image fill 6a8de42e7d7b871b9d188de68fbe2d550f51457f; 96 x 96; 5,206 bytes; blob 7bae3ba396c9c952d7e549e7236bf4ece257d147; used at 29 x 29 logical pixels.
- `afs-v3-close.png`: exact PNG export of original optical glass artwork node 470:10517 at 2x; 4,658 bytes; blob d0fa5ea257dbafa8bd3943b463dc7395174a4d91; logical slot 30 x 28. Reuse shared native close behavior and hit target.
- Typography Inter Medium/Regular, exact colors and geometry from the approved editable layers. Dynamic spectrum/response and captured slots must come from real native state; do not bake the illustrative traces into runtime assets.
- Standalone close and layout are separate view geometry only; no duplicated DSP instance. Below 480 x 340 logical panel size, host focus/expand is required rather than microscopic controls; native implementation still pending.

Local C++ test: `g++ -std=c++20 -O2 -Wall -Wextra -Werror -pedantic tests/afs_v3_core_test.cpp -o /tmp/afs-v3-test && /tmp/afs-v3-test`.
Evidence: 486 cases, max relative width error 3.81802e-10, max depth error 4.79201e-10 dB; actual 1kHz PCM attenuation -18.0014 dB, independent stereo, identity empty bank, coalesced removal, seven panel geometry references, 6,897 size combinations. This is a tested core and layout, not an integrated GUI, complete detector, or Windows build.

Eight original key PNGs exported from the owner-approved individual Figma face rectangles at 2x (19/21/22/25 logical height, active/idle). Horizontal six-pixel slice retains original corners and shadow; no screenshot is used as an app asset. CMake exact allowlist includes all ten new PNGs. NativeAfsPanel uses the existing embedded Inter-Regular resource. Medium font weight, panel surfaces, hover/pressed states, and native screenshot parity remain unverified. The actual panel source is not yet attached to the DLMS host. RTA presentation local C++ test passes cadence independence, malformed/stale frame rejection, generation and PRE/POST/OFF. It does not provide an audio analyzer or prove automatic detection.
